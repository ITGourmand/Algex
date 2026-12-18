#include "Algex/ReferenceRecognizer.hpp"

#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

namespace {

// The valuations of a rule under which one of its expressions matches a span of the word:
// every valuation, or the union of some boxes.
struct ValuationSet {
    bool holdsEveryValuation = false;
    std::vector<ValuationBox> sortedBoxes;

    [[nodiscard]] static ValuationSet everyValuationWhen(bool condition)
    {
        ValuationSet set;
        set.holdsEveryValuation = condition;
        return set;
    }

    [[nodiscard]] bool isEmpty() const { return !holdsEveryValuation && sortedBoxes.empty(); }

    void becomeEveryValuation()
    {
        holdsEveryValuation = true;
        sortedBoxes.clear();
    }

    void insert(ValuationBox box)
    {
        if (holdsEveryValuation) {
            return;
        }
        if (std::ranges::all_of(box, [](const AllowedValues& allowed) { return !allowed.isExact && allowed.least == 0; })) {
            becomeEveryValuation();
            return;
        }
        const auto position = std::ranges::lower_bound(sortedBoxes, box);
        if (position == sortedBoxes.end() || *position != box) {
            sortedBoxes.insert(position, std::move(box));
        }
    }

    void insertEveryValuationOf(const ValuationSet& other)
    {
        if (other.holdsEveryValuation) {
            becomeEveryValuation();
            return;
        }
        for (const ValuationBox& box : other.sortedBoxes) {
            insert(box);
        }
    }
};

ValuationSet valuationsInBoth(const ValuationSet& first, const ValuationSet& second)
{
    if (first.holdsEveryValuation) {
        return second;
    }
    if (second.holdsEveryValuation) {
        return first;
    }
    ValuationSet inBoth;
    for (const ValuationBox& firstBox : first.sortedBoxes) {
        for (const ValuationBox& secondBox : second.sortedBoxes) {
            if (std::optional<ValuationBox> common = intersectionOf(firstBox, secondBox)) {
                inBoth.insert(std::move(*common));
            }
        }
    }
    return inBoth;
}

bool conditionIsAlwaysTrue(const KernelPattern& pattern, const KernelRule& rule)
{
    const Conjunction* conjunction = std::get_if<Conjunction>(&pattern.conditions[rule.condition]);
    return conjunction != nullptr && conjunction->operands.empty();
}

// Fills, by increasing length of span, the table "the language of rule R holds word[begin, end)".
// For one length, the table is the least fixed point of the equations: it is refilled until it stops growing.
class WordAnalysis {
public:
    WordAnalysis(const KernelPattern& kernelPattern, std::u32string_view analyzedWord)
        : pattern(kernelPattern)
        , word(analyzedWord)
        , wordLength(analyzedWord.size())
    {
        firstSlotOfExpression.reserve(pattern.expressions.size());
        for (const KernelExpression& expression : pattern.expressions) {
            firstSlotOfExpression.push_back(slotCount);
            const Concatenation* concatenation = std::get_if<Concatenation>(&expression);
            const bool isFollowedPartByPart = concatenation != nullptr && concatenation->parts.size() <= longestConcatenationFollowedPartByPart;
            slotCount += isFollowedPartByPart ? std::max<std::size_t>(1, concatenation->parts.size()) : 1;
        }
        refuseAWordThatTakesTooManyAnswers();
        ruleHoldsSpan.assign(pattern.rules.size(), std::vector<bool>((wordLength + 1) * (wordLength + 1), false));
        valuationsOfSpansOfLength.resize(wordLength + 1);
    }

    bool ruleHoldsTheWholeWord(RuleIndex startRule)
    {
        const std::vector<RuleIndex> rules = rulesReachableFrom(startRule);
        for (std::size_t length = 0; length <= wordLength; ++length) {
            const std::size_t spanCount = wordLength + 1 - length;
            bool someRuleGainedASpan = true;
            while (someRuleGainedASpan) {
                someRuleGainedASpan = false;
                valuationsOfSpansOfLength[length].assign(slotCount * spanCount, {});
                for (const RuleIndex rule : rules) {
                    for (std::size_t begin = 0; begin < spanCount; ++begin) {
                        if (!ruleHolds(rule, begin, begin + length) && someValuationSatisfiesTheCondition(rule, begin, begin + length)) {
                            ruleHoldsSpan[rule][spanIndex(begin, begin + length)] = true;
                            someRuleGainedASpan = true;
                        }
                    }
                }
            }
        }
        return ruleHolds(startRule, 0, wordLength);
    }

private:
    struct RememberedValuations {
        bool isComputed = false;
        ValuationSet valuations;
    };

    // Counted in 64 bits whatever the size of std::size_t: where sizes are 32 bits, the number of spans of a long word
    // does not fit in one. A word has more spans than positions, so one with too many positions is refused at once.
    void refuseAWordThatTakesTooManyAnswers() const
    {
        const std::uint64_t positionCount = std::uint64_t{wordLength} + 1;
        const std::uint64_t mostSpans = maximumAnswersRememberedForOneWord / std::max<std::size_t>(1, slotCount);
        if (positionCount > mostSpans || positionCount * (positionCount + 1) / 2 > mostSpans) {
            throw WordTooLongForTheReferenceRecognizer(std::format(
                "Algex: a word of {} characters is too long for the reference recognizer with this pattern: its spans times the {} parts of the pattern are beyond {} answers",
                wordLength, slotCount, maximumAnswersRememberedForOneWord));
        }
    }

    [[nodiscard]] std::size_t spanIndex(std::size_t begin, std::size_t end) const { return begin * (wordLength + 1) + end; }
    [[nodiscard]] bool ruleHolds(RuleIndex rule, std::size_t begin, std::size_t end) const { return ruleHoldsSpan[rule][spanIndex(begin, end)]; }

    std::vector<RuleIndex> rulesReachableFrom(RuleIndex startRule) const
    {
        std::vector<bool> isReached(pattern.rules.size(), false);
        std::vector<RuleIndex> reached;
        std::vector<ExpressionIndex> toVisit;
        const auto reach = [&](RuleIndex rule) {
            if (!isReached[rule]) {
                isReached[rule] = true;
                reached.push_back(rule);
                toVisit.push_back(pattern.rules[rule].body);
            }
        };
        reach(startRule);
        while (!toVisit.empty()) {
            const ExpressionIndex expression = toVisit.back();
            toVisit.pop_back();
            std::visit(
                Overloaded{
                    [](const OneCharacter&) {},
                    [&](const Concatenation& concatenation) { toVisit.insert(toVisit.end(), concatenation.parts.begin(), concatenation.parts.end()); },
                    [&](const Alternative& alternative) { toVisit.insert(toVisit.end(), alternative.branches.begin(), alternative.branches.end()); },
                    [&](const RuleCall& call) { reach(call.rule); },
                    [&](const BoundRepetition& repetition) { toVisit.push_back(repetition.body); },
                },
                pattern.expressions[expression]);
        }
        return reached;
    }

    // L(A) = the union of ⟦body⟧ν over the valuations ν that satisfy the condition of A.
    bool someValuationSatisfiesTheCondition(RuleIndex ruleIndex, std::size_t begin, std::size_t end)
    {
        const KernelRule& rule = pattern.rules[ruleIndex];
        const ValuationSet& valuations = valuationsOf(rule, rule.body, 0, begin, end);
        if (valuations.isEmpty()) {
            return false;
        }
        if (conditionIsAlwaysTrue(pattern, rule)) {
            return true;
        }
        if (valuations.holdsEveryValuation) {
            return conditionHoldsSomewhereIn(ruleIndex, ValuationBox(rule.variableNames.size()));
        }
        return std::ranges::any_of(valuations.sortedBoxes, [&](const ValuationBox& box) { return conditionHoldsSomewhereIn(ruleIndex, box); });
    }

    bool conditionHoldsSomewhereIn(RuleIndex ruleIndex, const ValuationBox& box)
    {
        const auto [remembered, isNew] = answersOfTheSolver.try_emplace({ruleIndex, box}, false);
        if (isNew) {
            remembered->second = conditionHasSolution(pattern, pattern.rules[ruleIndex], box);
        }
        return remembered->second;
    }

    // The valuations ν of the rule such that word[begin, end) belongs to ⟦expression⟧ν.
    // For a concatenation, firstPart restricts the expression to its parts from that one on.
    const ValuationSet& valuationsOf(const KernelRule& rule, ExpressionIndex expression, std::size_t firstPart, std::size_t begin, std::size_t end)
    {
        const std::size_t length = end - begin;
        RememberedValuations& remembered = valuationsOfSpansOfLength[length][(firstSlotOfExpression[expression] + firstPart) * (wordLength + 1 - length) + begin];
        if (!remembered.isComputed) {
            remembered.valuations = computeValuationsOf(rule, expression, firstPart, begin, end);
            remembered.isComputed = true;
        }
        return remembered.valuations;
    }

    ValuationSet computeValuationsOf(const KernelRule& rule, ExpressionIndex expression, std::size_t firstPart, std::size_t begin, std::size_t end)
    {
        return std::visit(
            Overloaded{
                [&](const OneCharacter& oneCharacter) { return ValuationSet::everyValuationWhen(end == begin + 1 && oneCharacter.allowedCharacters.contains(word[begin])); },
                [&](const RuleCall& call) { return ValuationSet::everyValuationWhen(ruleHolds(call.rule, begin, end)); },
                [&](const Concatenation& concatenation) {
                    if (concatenation.parts.empty()) {
                        return ValuationSet::everyValuationWhen(begin == end);
                    }
                    const ExpressionIndex part = concatenation.parts[firstPart];
                    if (firstPart + 1 == concatenation.parts.size()) {
                        return valuationsOf(rule, part, 0, begin, end);
                    }
                    if (concatenation.parts.size() > longestConcatenationFollowedPartByPart) {
                        return valuationsOfLongConcatenation(rule, concatenation, begin, end);
                    }
                    ValuationSet valuations;
                    for (std::size_t middle = begin; middle <= end && !valuations.holdsEveryValuation; ++middle) {
                        const ValuationSet& ofThePart = valuationsOf(rule, part, 0, begin, middle);
                        if (!ofThePart.isEmpty()) {
                            valuations.insertEveryValuationOf(valuationsInBoth(ofThePart, valuationsOf(rule, expression, firstPart + 1, middle, end)));
                        }
                    }
                    return valuations;
                },
                [&](const Alternative& alternative) {
                    ValuationSet valuations;
                    for (const ExpressionIndex branch : alternative.branches) {
                        valuations.insertEveryValuationOf(valuationsOf(rule, branch, 0, begin, end));
                    }
                    return valuations;
                },
                [&](const BoundRepetition& repetition) { return valuationsOfRepetition(rule, expression, repetition, begin, end); },
            },
            pattern.expressions[expression]);
    }

    // The same union over the ways to cut the span, computed without one waiting computation per part: after each part,
    // the positions that the parts so far reach from the beginning of the span, each with the valuations that reach it.
    ValuationSet valuationsOfLongConcatenation(const KernelRule& rule, const Concatenation& concatenation, std::size_t begin, std::size_t end)
    {
        const std::size_t positionCount = end - begin + 1;
        std::vector<ValuationSet> valuationsThatReach(positionCount);
        valuationsThatReach[0].becomeEveryValuation();
        for (const ExpressionIndex part : concatenation.parts) {
            std::vector<ValuationSet> valuationsThatReachAfterThePart(positionCount);
            for (std::size_t from = begin; from <= end; ++from) {
                const ValuationSet& beforeThePart = valuationsThatReach[from - begin];
                if (beforeThePart.isEmpty()) {
                    continue;
                }
                for (std::size_t to = from; to <= end; ++to) {
                    const ValuationSet& ofThePart = valuationsOf(rule, part, 0, from, to);
                    if (!ofThePart.isEmpty()) {
                        valuationsThatReachAfterThePart[to - begin].insertEveryValuationOf(valuationsInBoth(beforeThePart, ofThePart));
                    }
                }
            }
            valuationsThatReach = std::move(valuationsThatReachAfterThePart);
            if (std::ranges::all_of(valuationsThatReach, &ValuationSet::isEmpty)) {
                return {};
            }
        }
        return std::move(valuationsThatReach[positionCount - 1]);
    }

    // ⟦body{x}⟧ν = (⟦body⟧)^ν(x). No variable changes what the body matches, so the question is in how many turns the
    // body covers the span: in one turn more than it takes to cover a beginning of the span, when the body matches the rest.
    ValuationSet valuationsOfRepetition(const KernelRule& rule, ExpressionIndex repetitionExpression, const BoundRepetition& repetition, std::size_t begin, std::size_t end)
    {
        const auto bodyMatches = [&](std::size_t from, std::size_t to) { return !valuationsOf(rule, repetition.body, 0, from, to).isEmpty(); };
        const auto valuationsWhereTurnsAre = [&](AllowedValues turns) {
            ValuationBox box(rule.variableNames.size());
            box[repetition.countVariable] = turns;
            ValuationSet valuations;
            valuations.insert(std::move(box));
            return valuations;
        };
        // A turn that takes no character can always be added: the numbers of turns then go from the fewest one up.
        const bool emptyTurnsAreFree = bodyMatches(begin, begin);
        if (begin == end) {
            return valuationsWhereTurnsAre({0, !emptyTurnsAreFree});
        }

        ValuationSet valuations;
        std::optional<Integer> fewestTurns;
        for (std::size_t lastTurnBegin = begin; lastTurnBegin < end; ++lastTurnBegin) {
            const ValuationSet& ofTheBeginning = valuationsOf(rule, repetitionExpression, 0, begin, lastTurnBegin);
            if (ofTheBeginning.isEmpty() || !bodyMatches(lastTurnBegin, end)) {
                continue;
            }
            if (ofTheBeginning.holdsEveryValuation) {
                fewestTurns = 1;
                continue;
            }
            for (const ValuationBox& box : ofTheBeginning.sortedBoxes) {
                const Integer turns = box[repetition.countVariable].least + 1;
                if (!emptyTurnsAreFree) {
                    valuations.insertEveryValuationOf(valuationsWhereTurnsAre({turns, true}));
                } else if (!fewestTurns || turns < *fewestTurns) {
                    fewestTurns = turns;
                }
            }
        }
        return fewestTurns ? valuationsWhereTurnsAre({*fewestTurns, false}) : valuations;
    }

    static constexpr std::size_t longestConcatenationFollowedPartByPart = 64;

    const KernelPattern& pattern;
    std::u32string_view word;
    std::size_t wordLength;
    std::vector<std::vector<bool>> ruleHoldsSpan;
    std::vector<std::size_t> firstSlotOfExpression;
    std::size_t slotCount = 0;
    std::vector<std::vector<RememberedValuations>> valuationsOfSpansOfLength;
    std::map<std::pair<RuleIndex, ValuationBox>, bool> answersOfTheSolver;
};

}

bool wordBelongsToRule(const KernelPattern& pattern, RuleIndex rule, std::u32string_view word)
{
    return WordAnalysis(pattern, word).ruleHoldsTheWholeWord(rule);
}

}
