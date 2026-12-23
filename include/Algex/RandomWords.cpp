#include "Algex/RandomWords.hpp"

#include "Algex/CharacterOrder.hpp"
#include "Algex/ConditionAnswers.hpp"
#include "Algex/EmptinessAnalysis.hpp"
#include "Algex/FirstNumber.hpp"
#include "Algex/FirstWords.hpp"
#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <iterator>
#include <optional>
#include <random>
#include <ranges>
#include <unordered_set>
#include <variant>

namespace Algex {

namespace {

// Writes words from left to right as the equations of docs/semantics.md make them. When it comes to a rule, it chooses
// a way through it, one branch for each alternative, then the turns of the repetitions on that way, so that the
// condition holds; the way is then written, part after part. Past some number of rules the word has to end: from there
// on a rule takes the fewest turns, and a way that calls rules of a lower rank only.
class RandomWriter {
public:
    RandomWriter(const KernelPattern& kernelPattern, RuleIndex ruleOfTheWords, std::uint64_t seed)
        : pattern(kernelPattern)
        , startRule(ruleOfTheWords)
        , rulesCallThemselves(reachesARuleThatCallsItself(kernelPattern, ruleOfTheWords))
        , ranks(wordRanksOf(kernelPattern))
        , conditions(kernelPattern, maximumStepsOfOneEmptinessQuestion)
        , random(seed)
    {
    }

    // A small word for a size of 1, and otherwise one that may be so many times larger. Nothing when the choices lead to
    // no word, to one that is too long to be an example, or beyond the solver.
    std::optional<std::u32string> anotherWord(Integer size)
    {
        word.clear();
        partsToWrite.clear();
        openedRuleCount = 0;
        writtenPartCount = 0;
        sizeOfTheWord = size;
        rulesBeforeTheWordHasToEnd = drawTheNumberOfRules();
        bool canGoOn = ranks.ofRule[startRule] != WordRanks::withoutWord && openRule(startRule);
        while (canGoOn && !partsToWrite.empty()) {
            canGoOn = ++writtenPartCount <= mostPartsOfOneWord && writeNextPart();
        }
        return canGoOn ? std::optional(word) : std::nullopt;
    }

    // What the last word took, and what the solver took for all of them.
    [[nodiscard]] Integer partsOfTheLastWord() const { return writtenPartCount; }
    [[nodiscard]] Integer stepsOfTheSolver() const { return conditions.stepsOfTheSolver(); }

private:
    // A character, a call or some turns of a repetition, which are still to be written with the words of rules below
    // some rank. The next one stands last.
    struct PartToWrite {
        ExpressionIndex expression = 0;
        Integer turns = 1;
        std::size_t rank = 0;
    };

    // ─── From left to right ──────────────────────────────────────────────────

    // Whether the word can go on.
    bool writeNextPart()
    {
        const PartToWrite part = partsToWrite.back();
        partsToWrite.pop_back();
        return std::visit(
            Overloaded{
                [&](const OneCharacter& oneCharacter) {
                    word.push_back(characterOf(oneCharacter.allowedCharacters));
                    return true;
                },
                [&](const RuleCall& call) { return openRule(call.rule); },
                [&](const BoundRepetition& repetition) {
                    startOneTurn(part, repetition.body);
                    return true;
                },
                // A way goes through these two, and neither is left to write.
                [](const Concatenation&) { return false; },
                [](const Alternative&) { return false; },
            },
            pattern.expressions[part.expression]);
    }

    void startOneTurn(const PartToWrite& repetition, ExpressionIndex body)
    {
        if (repetition.turns > 1) {
            partsToWrite.push_back({repetition.expression, repetition.turns - 1, repetition.rank});
        }
        for (const ExpressionIndex part : wayThrough(body, repetition.rank) | std::views::reverse) {
            partsToWrite.push_back({part, 1, repetition.rank});
        }
    }

    char32_t characterOf(const CharacterSet& characters) { return characterAtPlace(oneOf(placesToDrawFrom(characters))); }

    // The first characters of the set. One that is written by what it leaves out, such as [^a-z], goes on to the last
    // character of Unicode: what it has in ASCII is enough.
    static std::u32string placesToDrawFrom(const CharacterSet& characters)
    {
        std::u32string places = firstPlacesOf(characters, visibleAsciiCharacterCount);
        const bool goesOnToTheLastCharacter = characters.contains(U'\U0010FFFF');
        const bool hasSomeInAscii = places.front() < visibleAsciiCharacterCount;
        if (goesOnToTheLastCharacter && hasSomeInAscii) {
            std::erase_if(places, [](char32_t place) { return place >= visibleAsciiCharacterCount; });
        }
        return places;
    }

    // ─── A way through a rule ────────────────────────────────────────────────

    // Where rules call themselves, a word often goes on until it has to end. The number is then drawn for each word, more
    // often small than large, so that some are simple.
    Integer drawTheNumberOfRules()
    {
        const Integer most = sizeOfTheWord * mostRulesOfASmallWord;
        return rulesCallThemselves ? 1 + upTo(upTo(most - 1)) : most;
    }

    // Not every way suits the condition when it goes through a repetition that can take no turn: then another is tried.
    bool openRule(RuleIndex rule)
    {
        const bool hasToEnd = ++openedRuleCount > rulesBeforeTheWordHasToEnd;
        const std::size_t rank = hasToEnd ? ranks.ofRule[rule] : WordRanks::withoutWord - 1;
        for (int attempt = 0; attempt < mostWaysTriedThroughOneRule; ++attempt) {
            const std::vector<ExpressionIndex> way = wayThrough(pattern.rules[rule].body, rank);
            ValuationBox valuations = valuationsThatLeaveOpen(way, rank, rule);
            if (!isPossible(valuations, rule)) {
                continue;
            }
            const bool canBeWritten = chooseTheTurns(way, hasToEnd, rule, valuations);
            if (canBeWritten) {
                leaveToWrite(way, valuations, rank);
            }
            return canBeWritten;
        }
        return false;
    }

    // The characters, the calls and the repetitions of one way, from left to right.
    std::vector<ExpressionIndex> wayThrough(ExpressionIndex expression, std::size_t rank)
    {
        std::vector<ExpressionIndex> way;
        appendAWayThrough(expression, rank, way);
        return way;
    }

    void appendAWayThrough(ExpressionIndex expression, std::size_t rank, std::vector<ExpressionIndex>& way)
    {
        std::visit(
            Overloaded{
                [&](const Concatenation& concatenation) {
                    for (const ExpressionIndex part : concatenation.parts) {
                        appendAWayThrough(part, rank, way);
                    }
                },
                [&](const Alternative& alternative) { appendAWayThrough(oneBranchWithAWord(alternative, rank), rank, way); },
                [&](const auto&) { way.push_back(expression); },
            },
            pattern.expressions[expression]);
    }

    [[nodiscard]] bool hasAWord(ExpressionIndex expression, std::size_t rank) const { return ranks.ofExpression[expression] <= rank; }

    // Most often any branch will do: they are only listed after a few draws in vain, since there may be thousands.
    ExpressionIndex oneBranchWithAWord(const Alternative& alternative, std::size_t rank)
    {
        constexpr int drawsBeforeTheyAreListed = 4;
        for (int draw = 0; draw < drawsBeforeTheyAreListed; ++draw) {
            const ExpressionIndex branch = oneOf(alternative.branches);
            if (hasAWord(branch, rank)) {
                return branch;
            }
        }
        std::vector<ExpressionIndex> branchesWithAWord;
        std::ranges::copy_if(alternative.branches, std::back_inserter(branchesWithAWord), [&](ExpressionIndex branch) { return hasAWord(branch, rank); });
        return oneOf(branchesWithAWord);
    }

    // A repetition whose body has no word takes no turn.
    [[nodiscard]] ValuationBox valuationsThatLeaveOpen(const std::vector<ExpressionIndex>& way, std::size_t rank, RuleIndex rule) const
    {
        ValuationBox valuations(pattern.rules[rule].variableNames.size());
        for (const ExpressionIndex part : way) {
            const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[part]);
            if (repetition != nullptr && !hasAWord(repetition->body, rank)) {
                valuations[repetition->countVariable] = AllowedValues::exactly(0);
            }
        }
        return valuations;
    }

    void leaveToWrite(const std::vector<ExpressionIndex>& way, const ValuationBox& valuations, std::size_t rank)
    {
        for (const ExpressionIndex part : way | std::views::reverse) {
            const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[part]);
            if (repetition == nullptr) {
                partsToWrite.push_back({part, 1, rank});
            } else if (valuations[repetition->countVariable].least > 0 && !isTheEmptyWord(pattern, repetition->body)) {
                partsToWrite.push_back({part, valuations[repetition->countVariable].least, rank});
            }
        }
    }

    // ─── The turns of the repetitions ────────────────────────────────────────

    // Gives one value to each variable that counts something on the way. Whether that can be written, and the condition
    // holds: it does, unless the solver gave up on a question in between.
    bool chooseTheTurns(const std::vector<ExpressionIndex>& way, bool hasToEnd, RuleIndex rule, ValuationBox& valuations)
    {
        for (const ExpressionIndex part : way) {
            const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[part]);
            if (repetition == nullptr || isTheEmptyWord(pattern, repetition->body) || valuations[repetition->countVariable].isExact()) {
                continue;
            }
            const Integer turns = turnsFor(*repetition, hasToEnd, rule, valuations);
            valuations[repetition->countVariable] = AllowedValues::exactly(turns);
            if (turns > mostPartsOfOneWord || !isPossible(valuations, rule)) {
                return false;
            }
        }
        return true;
    }

    // A number of turns that the condition allows with the values already chosen: the fewest or one of the next few, and,
    // half of the times, any of them when there are not many. What is tried is written in the box, in the place of the
    // variable.
    Integer turnsFor(const BoundRepetition& repetition, bool hasToEnd, RuleIndex rule, ValuationBox& valuations)
    {
        const auto turnsCanBe = [&](AllowedValues turns) {
            valuations[repetition.countVariable] = turns;
            return isPossible(valuations, rule);
        };
        const auto fewestFrom = [&](Integer turns) { return firstNumberWithAYes(turns, [&](Integer most) { return turnsCanBe({turns, most}); }); };

        const Integer fewest = fewestFrom(0);
        if (hasToEnd || fewest > mostPartsOfOneWord) {
            return fewest;
        }
        const auto canBeMoreThan = [&](Integer turns) { return turnsCanBe(AllowedValues::atLeast(turns + 1)); };
        const bool areMany = canBeMoreThan(fewest + mostTurnsToChooseFrom);
        const Integer greatest = areMany ? AllowedValues::withoutLimit : firstNumberWithAYes(fewest, [&](Integer turns) { return !canBeMoreThan(turns); });
        const bool isAnyOfThem = !areMany && below(2) == 0;
        if (isAnyOfThem) {
            return fewestFrom(fewest + upTo(greatest - fewest));
        }
        const Integer aFewMore = sizeOfTheWord * (writesOneCharacter(repetition.body) ? 8 : 3);
        return turnsAfter(fewest, upTo(std::min(greatest - fewest, aFewMore)), fewestFrom);
    }

    // Goes from a number of turns to the next one that the condition allows, so many times, or until the word would be
    // too long. The numbers that the condition leaves out are passed over, however many they are.
    template <typename FewestFrom>
    static Integer turnsAfter(Integer turns, Integer steps, const FewestFrom& fewestFrom)
    {
        for (; steps > 0; --steps) {
            const Integer next = fewestFrom(turns + 1);
            if (next > mostPartsOfOneWord) {
                return turns;
            }
            turns = next;
        }
        return turns;
    }

    [[nodiscard]] bool writesOneCharacter(ExpressionIndex expression) const
    {
        const Alternative* alternative = std::get_if<Alternative>(&pattern.expressions[expression]);
        return std::holds_alternative<OneCharacter>(pattern.expressions[expression])
            || (alternative != nullptr && std::ranges::all_of(alternative->branches, [&](ExpressionIndex branch) { return writesOneCharacter(branch); }));
    }

    // ─── Chance, and the solver ──────────────────────────────────────────────

    // A number below the bound. The distributions of <random> differ from one library to another, its generators do not.
    std::size_t below(std::size_t bound) { return static_cast<std::size_t>(random() % bound); }

    // From 0 on.
    Integer upTo(Integer greatest) { return static_cast<Integer>(below(static_cast<std::size_t>(greatest) + 1)); }

    template <typename Things>
    typename Things::value_type oneOf(const Things& things)
    {
        return things[below(things.size())];
    }

    // A question that is beyond the solver leads nowhere.
    bool isPossible(const ValuationBox& valuations, RuleIndex rule) { return conditions.answerWithinReach(valuations, rule).value_or(false); }

    static constexpr Integer mostRulesOfASmallWord = 25;
    static constexpr int mostWaysTriedThroughOneRule = 20;
    static constexpr Integer mostTurnsToChooseFrom = 100;
    static constexpr Integer mostPartsOfOneWord = 5'000'000;

    const KernelPattern& pattern;
    RuleIndex startRule;
    bool rulesCallThemselves;
    WordRanks ranks;
    ConditionAnswers conditions;
    std::mt19937_64 random;
    std::u32string word;
    std::vector<PartToWrite> partsToWrite;
    Integer sizeOfTheWord = 1;
    Integer rulesBeforeTheWordHasToEnd = 0;
    Integer openedRuleCount = 0;
    Integer writtenPartCount = 0;
};

}

std::vector<std::u32string> randomWordsOfRule(const KernelPattern& pattern, RuleIndex rule, std::size_t wordCount, std::uint64_t seed)
{
    // A draw is in vain when it is given up or gives a word that is known. A long one counts for several. The words are
    // small as long as that gives new ones, and then larger and larger.
    constexpr Integer mostDrawsInVain = 100;
    constexpr Integer mostDrawsInVainOfSmallWords = 10;
    constexpr Integer partsThatCountForOneDraw = 50'000;
    constexpr Integer mostStepsOfTheSolver = 50'000'000;
    std::vector<std::u32string> words;
    std::unordered_set<std::u32string> knownWords;
    const auto addWhenNew = [&](const std::u32string& word) {
        const bool isNew = knownWords.insert(word).second;
        if (isNew) {
            words.push_back(word);
        }
        return isNew;
    };

    RandomWriter writer(pattern, rule, seed);
    for (Integer drawsInVain = 0; words.size() < wordCount && drawsInVain < mostDrawsInVain && writer.stepsOfTheSolver() < mostStepsOfTheSolver;) {
        const Integer size = drawsInVain < mostDrawsInVainOfSmallWords ? 1 : drawsInVain / 2;
        const std::optional<std::u32string> word = writer.anotherWord(size);
        const bool isANewWord = word && addWhenNew(*word);
        drawsInVain = isANewWord ? 0 : drawsInVain + 1 + writer.partsOfTheLastWord() / partsThatCountForOneDraw;
    }
    if (words.size() < wordCount) {
        for (const std::u32string& word : firstWordsOfRule(pattern, rule, wordCount)) {
            if (words.size() < wordCount) {
                addWhenNew(word);
            }
        }
    }
    return words;
}

}
