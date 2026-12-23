#include "Algex/FirstWords.hpp"

#include "Algex/CharacterOrder.hpp"
#include "Algex/ConditionAnswers.hpp"
#include "Algex/EmptinessAnalysis.hpp"
#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/Overloaded.hpp"
#include "Algex/TurnsWorthCounting.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <utility>
#include <variant>

namespace Algex {

namespace {

// Words of one length, each one once, in order: their characters are given by their places (CharacterOrder.hpp).
using Words = std::vector<std::u32string>;

// The words of one length that an expression matches, by the valuations under which it matches them. An empty box stands
// for every valuation.
using WordsByValuations = std::map<ValuationBox, Words>;

// A length without word is absent.
using WordsByLength = std::map<std::size_t, WordsByValuations>;

const WordsByValuations* wordsWithLength(std::size_t length, const WordsByLength& words)
{
    const auto position = words.find(length);
    return position == words.end() ? nullptr : &position->second;
}

// Fills, by increasing length, the table "the first words of this length that the expression matches": the equations of
// docs/semantics.md, applied to lists of words. The table of one length is the least fixed point of these equations.
class FirstWordsOfARule {
public:
    FirstWordsOfARule(const KernelPattern& kernelPattern, std::size_t wordCountAsked, std::size_t mostStepsAllowed)
        : pattern(kernelPattern)
        , wordCount(wordCountAsked)
        , mostSteps(mostStepsAllowed)
        , ranks(wordRanksOf(kernelPattern))
        , turnCounter(kernelPattern)
        , answers(kernelPattern, maximumStepsOfOneEmptinessQuestion)
        , wordsOfRule(kernelPattern.rules.size())
        , isReadInThisRound(kernelPattern.rules.size())
    {
        giveEachExpressionItsSlots();
    }

    std::vector<std::u32string> list(RuleIndex startRule)
    {
        if (ranks.ofRule[startRule] == WordRanks::withoutWord) {
            return {};
        }
        findTheExpressionsThatMakeTheWordsOf(startRule);
        for (length = 0; found.size() < wordCount && someWordMayHaveTheLength(); ++length) {
            findTheWordsOfTheLength();
            for (std::u32string& word : wordsOfRule[startRule] | std::views::take(wordCount - found.size())) {
                std::ranges::transform(word, word.begin(), characterAtPlace);
                found.push_back(std::move(word));
            }
        }
        return std::move(found);
    }

private:
    struct RuleToFollow {
        RuleIndex rule = 0;
        std::vector<ExpressionIndex> expressions;
    };

    // The slot of an expression holds its words. A concatenation has one slot per part: the slot of a part holds the
    // words of the parts from that one on.
    void giveEachExpressionItsSlots()
    {
        std::size_t slotCount = 0;
        for (const KernelExpression& expression : pattern.expressions) {
            slotOf.push_back(slotCount);
            const Concatenation* concatenation = std::get_if<Concatenation>(&expression);
            slotCount += concatenation == nullptr ? 1 : std::max<std::size_t>(1, concatenation->parts.size());
        }
        wordsOfSlot.resize(slotCount);
    }

    [[nodiscard]] const WordsByLength& wordsOf(ExpressionIndex expression) const { return wordsOfSlot[slotOf[expression]]; }

    // ─── What makes the words ────────────────────────────────────────────────

    // Each rule with its expressions in increasing order: an expression comes after its parts. What no word goes through
    // is left out, so that a table that stops growing is a language that has no other word.
    void findTheExpressionsThatMakeTheWordsOf(RuleIndex startRule)
    {
        ruleIsFollowed.assign(pattern.rules.size(), false);
        lastHolderOf.assign(pattern.expressions.size(), std::nullopt);
        followRule(startRule);
        for (std::size_t next = 0; next < rulesToFollow.size(); ++next) {
            followExpression(pattern.rules[rulesToFollow[next].rule].body, next);
            std::ranges::sort(rulesToFollow[next].expressions);
        }
    }

    void followRule(RuleIndex rule)
    {
        if (!ruleIsFollowed[rule]) {
            ruleIsFollowed[rule] = true;
            rulesToFollow.push_back({rule, {}});
        }
    }

    // An expression that several rules hold is followed for each of them, and once for each.
    void followExpression(ExpressionIndex expression, std::size_t holder)
    {
        if (ranks.ofExpression[expression] == WordRanks::withoutWord || lastHolderOf[expression] == holder) {
            return;
        }
        lastHolderOf[expression] = holder;
        rulesToFollow[holder].expressions.push_back(expression);
        if (const RuleCall* call = std::get_if<RuleCall>(&pattern.expressions[expression])) {
            followRule(call->rule);
        }
        const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
        if (repetition != nullptr && !turnsMayReach(1, *repetition, rulesToFollow[holder].rule)) {
            return;
        }
        for (const ExpressionIndex part : partsOf(pattern.expressions[expression])) {
            followExpression(part, holder);
        }
    }

    // ─── What the condition of a rule allows ─────────────────────────────────

    // Every valuation of the rule, as the solver wants it.
    [[nodiscard]] ValuationBox everyValuationOf(RuleIndex rule) const { return ValuationBox(pattern.rules[rule].variableNames.size()); }

    // Whether the condition of the rule holds for some of these valuations, as far as the solver tells: when it gives up,
    // it may. A rule that is followed has a word, so its condition holds somewhere.
    bool mayBeAllowed(const ValuationBox& valuations, RuleIndex rule) { return valuations.empty() || answers.answerWithinReach(valuations, rule).value_or(true); }

    bool turnsMayReach(Integer turns, const BoundRepetition& repetition, RuleIndex rule)
    {
        if (turns == 0 || isConditionWithoutRequirement(pattern, pattern.rules[rule].condition)) {
            return true;
        }
        ValuationBox valuations = everyValuationOf(rule);
        valuations[repetition.countVariable] = AllowedValues::atLeast(turns);
        return mayBeAllowed(valuations, rule);
    }

    // The same without doubt: the solver takes the time it needs, and throws when that is too much.
    bool areAllowed(const ValuationBox& valuations, RuleIndex rule)
    {
        const ValuationBox box = valuations.empty() ? everyValuationOf(rule) : valuations;
        const std::optional<bool> answer = answers.answerWithinReach(box, rule);
        return answer ? *answer : conditionHasSolution(pattern, pattern.rules[rule].condition, box);
    }

    // ─── One length after the other ──────────────────────────────────────────

    // A word of more than one character is made of two shorter ones that are in the table too. So once the table has
    // nothing between some length and its double, it has nothing beyond.
    [[nodiscard]] bool someWordMayHaveTheLength() const { return length <= std::max<std::size_t>(1, 2 * longestLengthFound); }

    void findTheWordsOfTheLength()
    {
        for (const RuleToFollow& followed : rulesToFollow) {
            wordsOfRule[followed.rule].clear();
        }
        bool someWordsWereReadTooEarly = true;
        while (someWordsWereReadTooEarly) {
            someWordsWereReadTooEarly = applyTheEquationsOnce();
        }
    }

    // Whether a rule gained a word that another rule had looked for already: the equations are then to be applied again.
    // The rules that were reached last come first: the others call them, and find their words.
    bool applyTheEquationsOnce()
    {
        isReadInThisRound.assign(pattern.rules.size(), false);
        bool someWordsWereReadTooEarly = false;
        for (const RuleToFollow& followed : rulesToFollow | std::views::reverse) {
            for (const ExpressionIndex expression : followed.expressions) {
                findTheWordsOf(expression, followed.rule);
            }
            Words words = wordsAllowedBy(followed.rule);
            if (words != wordsOfRule[followed.rule]) {
                wordsOfRule[followed.rule] = std::move(words);
                someWordsWereReadTooEarly = someWordsWereReadTooEarly || isReadInThisRound[followed.rule];
            }
        }
        return someWordsWereReadTooEarly;
    }

    // L(A) = the union of ⟦body⟧ν over the valuations ν that satisfy the condition of A.
    Words wordsAllowedBy(RuleIndex rule)
    {
        Words words;
        if (const WordsByValuations* wordsOfTheBody = wordsWithLength(length, wordsOf(pattern.rules[rule].body))) {
            for (const auto& [valuations, wordsUnderThem] : *wordsOfTheBody) {
                if (areAllowed(valuations, rule)) {
                    gather(wordsUnderThem, words);
                }
            }
        }
        putInOrder(words);
        return words;
    }

    // ─── The words of an expression ──────────────────────────────────────────

    void findTheWordsOf(ExpressionIndex expression, RuleIndex rule)
    {
        std::visit(
            Overloaded{
                [&](const OneCharacter& oneCharacter) { keep(wordsOfOneCharacter(oneCharacter), slotOf[expression]); },
                [&](const RuleCall& call) { keep(wordsOfCall(call), slotOf[expression]); },
                [&](const Alternative& alternative) { keep(wordsOfAlternative(alternative), slotOf[expression]); },
                [&](const BoundRepetition& repetition) { keep(wordsOfRepetition(repetition, expression, rule), slotOf[expression]); },
                [&](const Concatenation& concatenation) { findTheWordsOfConcatenation(concatenation, slotOf[expression], rule); },
            },
            pattern.expressions[expression]);
    }

    void keep(WordsByValuations words, std::size_t slot)
    {
        countSteps(1);
        if (!words.empty()) {
            wordsOfSlot[slot][length] = std::move(words);
            longestLengthFound = std::max(longestLengthFound, length);
        }
    }

    static WordsByValuations underEveryValuation(Words words)
    {
        return words.empty() ? WordsByValuations() : WordsByValuations{{ValuationBox(), std::move(words)}};
    }

    WordsByValuations wordsOfOneCharacter(const OneCharacter& oneCharacter)
    {
        Words words;
        if (length == 1) {
            for (const char32_t place : firstPlacesOf(oneCharacter.allowedCharacters, wordCount)) {
                countSteps(stepsToMakeAWord());
                words.emplace_back(1, place);
            }
        }
        return underEveryValuation(std::move(words));
    }

    WordsByValuations wordsOfCall(const RuleCall& call)
    {
        isReadInThisRound[call.rule] = true;
        Words words;
        gather(wordsOfRule[call.rule], words);
        return underEveryValuation(std::move(words));
    }

    // ⟦e1 | e2⟧ν = ⟦e1⟧ν ∪ ⟦e2⟧ν
    WordsByValuations wordsOfAlternative(const Alternative& alternative)
    {
        WordsByValuations words;
        for (const ExpressionIndex branch : alternative.branches) {
            if (const WordsByValuations* wordsOfTheBranch = wordsWithLength(length, wordsOf(branch))) {
                for (const auto& [valuations, wordsUnderThem] : *wordsOfTheBranch) {
                    gather(wordsUnderThem, words[valuations]);
                }
            }
        }
        std::ranges::for_each(words | std::views::values, [&](Words& gathered) { putInOrder(gathered); });
        return words;
    }

    // ⟦e1 e2⟧ν = ⟦e1⟧ν · ⟦e2⟧ν: each part followed by what comes after it, from the last part to the first.
    void findTheWordsOfConcatenation(const Concatenation& concatenation, std::size_t firstSlot, RuleIndex rule)
    {
        if (concatenation.parts.empty()) {
            keep(wordsOfAPartAndWhatFollows(theEmptyWord, theEmptyWord, rule), firstSlot);
        }
        for (std::size_t part = concatenation.parts.size(); part-- > 0;) {
            const bool isTheLastPart = part + 1 == concatenation.parts.size();
            const WordsByLength& wordsThatFollow = isTheLastPart ? theEmptyWord : wordsOfSlot[firstSlot + part + 1];
            keep(wordsOfAPartAndWhatFollows(wordsOf(concatenation.parts[part]), wordsThatFollow, rule), firstSlot + part);
        }
    }

    // The two share the length in every way that both have words for: the one that has fewer lengths tells them all.
    WordsByValuations wordsOfAPartAndWhatFollows(const WordsByLength& wordsOfThePart, const WordsByLength& wordsThatFollow, RuleIndex rule)
    {
        WordsByValuations joined;
        const bool thePartHasFewerLengths = wordsOfThePart.size() < wordsThatFollow.size();
        for (const std::size_t lengthOfOne : (thePartHasFewerLengths ? wordsOfThePart : wordsThatFollow) | std::views::keys) {
            if (lengthOfOne > length) {
                break;
            }
            countSteps(1);
            const std::size_t lengthOfThePart = thePartHasFewerLengths ? lengthOfOne : length - lengthOfOne;
            const WordsByValuations* beginnings = wordsWithLength(lengthOfThePart, wordsOfThePart);
            const WordsByValuations* ends = wordsWithLength(length - lengthOfThePart, wordsThatFollow);
            if (beginnings != nullptr && ends != nullptr) {
                joinUnderCommonValuations(*beginnings, *ends, rule, joined);
            }
        }
        return joined;
    }

    // Valuations that the condition refuses are left out as soon as they are found: no part that comes before can make
    // up for them.
    void joinUnderCommonValuations(const WordsByValuations& beginnings, const WordsByValuations& ends, RuleIndex rule, WordsByValuations& joined)
    {
        for (const auto& [valuationsOfTheBeginnings, wordsThatBegin] : beginnings) {
            if (!mayBeAllowed(valuationsOfTheBeginnings, rule)) {
                continue;
            }
            for (const auto& [valuationsOfTheEnds, wordsThatEnd] : ends) {
                countSteps(stepsToCompareTwoBoxes);
                const std::optional<ValuationBox> common = valuationsInBoth(valuationsOfTheBeginnings, valuationsOfTheEnds);
                if (common && mayBeAllowed(*common, rule)) {
                    countSteps(stepsToKeep(*common));
                    join(wordsThatBegin, wordsThatEnd, joined[*common]);
                }
            }
        }
    }

    static std::optional<ValuationBox> valuationsInBoth(const ValuationBox& first, const ValuationBox& second)
    {
        if (first.empty() || second.empty()) {
            return first.empty() ? second : first;
        }
        return intersectionOf(first, second);
    }

    // ⟦body{x}⟧ν = (⟦body⟧)^ν(x): the words of some turns, followed by those of one turn more. No variable changes what
    // the body matches, and a turn that takes no character changes no word.
    WordsByValuations wordsOfRepetition(const BoundRepetition& repetition, ExpressionIndex expression, RuleIndex rule)
    {
        WordsByValuations words;
        if (length == 0) {
            addTurns(turnCounter.turnsOfTheEmptyWord(expression, wordsOf(repetition.body).contains(0)), {std::u32string()}, {std::u32string()}, repetition, rule, words);
            return words;
        }
        for (const auto& [lengthOfTheLastTurn, wordsOfTheLastTurn] : wordsOf(repetition.body)) {
            if (lengthOfTheLastTurn > length) {
                break;
            }
            countSteps(1);
            const WordsByValuations* turnsBefore = lengthOfTheLastTurn == 0 ? nullptr : wordsWithLength(length - lengthOfTheLastTurn, wordsOf(expression));
            if (turnsBefore == nullptr) {
                continue;
            }
            for (const auto& [valuations, wordsOfTheTurnsBefore] : *turnsBefore) {
                const AllowedValues turns = valuations.empty() ? AllowedValues() : valuations[repetition.countVariable];
                addTurns(turnCounter.oneTurnMoreThan(turns, expression), wordsOfTheTurnsBefore, wordsOfTheLastTurn.begin()->second, repetition, rule, words);
            }
        }
        return words;
    }

    // Turns that the condition refuses are kept as long as it allows more of them: more turns are made from them.
    void addTurns(AllowedValues turns, const Words& turnsBefore, const Words& lastTurn, const BoundRepetition& repetition, RuleIndex rule, WordsByValuations& words)
    {
        if (!turnsMayReach(turns.least, repetition, rule)) {
            return;
        }
        ValuationBox valuations;
        if (!turns.isEveryValue()) {
            valuations = everyValuationOf(rule);
            valuations[repetition.countVariable] = turns;
        }
        countSteps(stepsToKeep(valuations));
        join(turnsBefore, lastTurn, words[valuations]);
    }

    // ─── Lists of words ──────────────────────────────────────────────────────

    // Each word once, and no more words than asked.
    void keepTheFirstOnes(Words& wordsInOrder) const
    {
        const auto repeated = std::ranges::unique(wordsInOrder);
        wordsInOrder.erase(repeated.begin(), repeated.end());
        wordsInOrder.resize(std::min(wordsInOrder.size(), wordCount));
    }

    void putInOrder(Words& words) const
    {
        std::ranges::sort(words);
        keepTheFirstOnes(words);
    }

    // Copies the words into a list that is put in order later: before it holds far more than it will keep.
    void gather(const Words& added, Words& words)
    {
        countSteps(added.size() * stepsToMakeAWord());
        words.insert(words.end(), added.begin(), added.end());
        constexpr std::size_t fewWords = 1000;
        if (words.size() > fewWords && words.size() / 2 > wordCount) {
            putInOrder(words);
        }
    }

    // Adds the words made of a beginning and an end to a list that is in order, and stays so.
    void join(const Words& beginnings, const Words& ends, Words& words)
    {
        Words joined = firstJoinedWords(beginnings, ends, words);
        const auto middle = words.insert(words.end(), std::make_move_iterator(joined.begin()), std::make_move_iterator(joined.end()));
        std::ranges::inplace_merge(words, middle);
        keepTheFirstOnes(words);
    }

    // The beginnings have one length, so taking the ends one after the other for each of them gives the words in order.
    Words firstJoinedWords(const Words& beginnings, const Words& ends, const Words& wordsAlreadyThere)
    {
        Words joined;
        for (const std::u32string& beginning : beginnings) {
            for (const std::u32string& end : ends) {
                std::u32string word = beginning + end;
                const bool comesTooLate = wordsAlreadyThere.size() == wordCount && word >= wordsAlreadyThere.back();
                if (joined.size() == wordCount || comesTooLate) {
                    return joined;
                }
                countSteps(stepsToMakeAWord());
                joined.push_back(std::move(word));
            }
        }
        return joined;
    }

    // ─── What it takes ───────────────────────────────────────────────────────

    static constexpr std::size_t stepsInOneOfTheSolver = 5;
    static constexpr std::size_t stepsToCompareTwoBoxes = 10;
    [[nodiscard]] static std::size_t stepsToKeep(const ValuationBox& valuations) { return 40 + 4 * valuations.size(); }
    [[nodiscard]] std::size_t stepsToMakeAWord() const { return 10 + length; }

    void countSteps(std::size_t count)
    {
        stepCount += count;
        if (stepCount + stepsInOneOfTheSolver * static_cast<std::size_t>(answers.stepsOfTheSolver()) > mostSteps) {
            throw WordsOutOfReach(std::format("Algex: finding the next word takes too many steps; the words of less than {} characters were found, {} in all", length, found.size()));
        }
    }

    const KernelPattern& pattern;
    std::size_t wordCount;
    std::size_t mostSteps;
    std::size_t stepCount = 0;
    WordRanks ranks;
    TurnCounter turnCounter;
    ConditionAnswers answers;
    std::vector<bool> ruleIsFollowed;
    std::vector<RuleToFollow> rulesToFollow;
    // For each expression, the last of these rules that was found to hold it.
    std::vector<std::optional<std::size_t>> lastHolderOf;
    std::vector<std::size_t> slotOf;
    std::vector<WordsByLength> wordsOfSlot;
    const WordsByLength theEmptyWord{{0, underEveryValuation({std::u32string()})}};
    // The words of each rule that have the length being filled.
    std::vector<Words> wordsOfRule;
    std::vector<bool> isReadInThisRound;
    std::size_t length = 0;
    std::size_t longestLengthFound = 0;
    std::vector<std::u32string> found;
};

}

std::vector<std::u32string> firstWordsOfRule(const KernelPattern& pattern, RuleIndex rule, std::size_t wordCount, std::size_t mostSteps)
{
    return FirstWordsOfARule(pattern, wordCount, mostSteps).list(rule);
}

}
