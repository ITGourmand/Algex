#pragma once

#include "Algex/Algex.hpp"
#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace ReferenceRecognizer {

// The valuations of a rule under which one of its expressions matches a span of the word:
// every valuation, or the union of some boxes.
struct ValuationSet {
    bool holdsEveryValuation = false;
    std::vector<Algex::ValuationBox> sortedBoxes;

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

    void insert(Algex::ValuationBox box)
    {
        if (holdsEveryValuation) {
            return;
        }
        if (std::ranges::all_of(box, &Algex::AllowedValues::isEveryValue)) {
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
        }
        for (const Algex::ValuationBox& box : other.sortedBoxes) {
            insert(box);
        }
    }
};

inline ValuationSet valuationsInBoth(const ValuationSet& first, const ValuationSet& second)
{
    if (first.holdsEveryValuation || second.holdsEveryValuation) {
        return first.holdsEveryValuation ? second : first;
    }
    ValuationSet inBoth;
    for (const Algex::ValuationBox& firstBox : first.sortedBoxes) {
        for (const Algex::ValuationBox& secondBox : second.sortedBoxes) {
            if (std::optional<Algex::ValuationBox> common = Algex::intersectionOf(firstBox, secondBox)) {
                inBoth.insert(std::move(*common));
            }
        }
    }
    return inBoth;
}

// Fills, by increasing length of span, the table "the language of rule R holds word[begin, end)": the equations of
// docs/semantics.md read on one word. For one length, the table is the least fixed point of the equations: it is
// refilled until it stops growing. Every turn is counted and nothing is left out because it could be, so that the
// recognizers that do better can be compared with this one. It takes words of a few dozen characters.
class WordAnalysis {
public:
    WordAnalysis(const Algex::KernelPattern& kernelPattern, std::u32string_view analyzedWord)
        : pattern(kernelPattern)
        , word(analyzedWord)
        , wordLength(analyzedWord.size())
        , ruleHoldsSpan(kernelPattern.rules.size())
        , valuationsOfSpansOfLength(analyzedWord.size() + 1)
    {
        giveEachExpressionItsSlots();
    }

    bool ruleHoldsTheWholeWord(Algex::RuleIndex startRule)
    {
        const std::vector<Algex::RuleIndex> rules = Algex::rulesReachableFrom(pattern, startRule);
        for (const Algex::RuleIndex rule : rules) {
            ruleHoldsSpan[rule].assign((wordLength + 1) * (wordLength + 1), false);
        }
        for (std::size_t length = 0; length <= wordLength; ++length) {
            while (someRuleGainsASpanOfLength(length, rules)) {
            }
        }
        return ruleHolds(startRule, 0, wordLength);
    }

private:
    struct RememberedValuations {
        bool isComputed = false;
        ValuationSet valuations;
    };

    // A slot remembers the valuations of one expression on one span. A concatenation has one slot per part: the slot of
    // a part remembers the parts from that one on.
    void giveEachExpressionItsSlots()
    {
        for (const Algex::KernelExpression& expression : pattern.expressions) {
            firstSlotOfExpression.push_back(slotCount);
            const Algex::Concatenation* concatenation = std::get_if<Algex::Concatenation>(&expression);
            slotCount += concatenation == nullptr ? 1 : std::max<std::size_t>(1, concatenation->parts.size());
        }
    }

    // One round of the equations on the spans of one length. What was remembered for that length rested on the table
    // as it stood before the last round, and is forgotten first.
    bool someRuleGainsASpanOfLength(std::size_t length, const std::vector<Algex::RuleIndex>& rules)
    {
        const std::size_t spanCount = wordLength + 1 - length;
        valuationsOfSpansOfLength[length] = std::vector<RememberedValuations>(slotCount * spanCount);
        bool someRuleGainedASpan = false;
        for (const Algex::RuleIndex rule : rules) {
            for (std::size_t begin = 0; begin < spanCount; ++begin) {
                if (!ruleHolds(rule, begin, begin + length) && someValuationSatisfiesTheCondition(rule, begin, begin + length)) {
                    ruleHoldsSpan[rule][spanIndex(begin, begin + length)] = true;
                    someRuleGainedASpan = true;
                }
            }
        }
        return someRuleGainedASpan;
    }

    [[nodiscard]] std::size_t spanIndex(std::size_t begin, std::size_t end) const { return begin * (wordLength + 1) + end; }
    [[nodiscard]] bool ruleHolds(Algex::RuleIndex rule, std::size_t begin, std::size_t end) const { return ruleHoldsSpan[rule][spanIndex(begin, end)]; }

    // L(A) = the union of ⟦body⟧ν over the valuations ν that satisfy the condition of A.
    bool someValuationSatisfiesTheCondition(Algex::RuleIndex ruleIndex, std::size_t begin, std::size_t end)
    {
        const Algex::KernelRule& rule = pattern.rules[ruleIndex];
        const ValuationSet& valuations = valuationsOf(rule, rule.body, 0, begin, end);
        if (valuations.holdsEveryValuation) {
            return conditionHoldsSomewhereIn(ruleIndex, Algex::ValuationBox(rule.variableNames.size()));
        }
        return std::ranges::any_of(valuations.sortedBoxes, [&](const Algex::ValuationBox& box) { return conditionHoldsSomewhereIn(ruleIndex, box); });
    }

    bool conditionHoldsSomewhereIn(Algex::RuleIndex rule, const Algex::ValuationBox& box)
    {
        const auto [remembered, isNew] = answersOfTheSolver.try_emplace({rule, box}, false);
        if (isNew) {
            remembered->second = Algex::conditionHasSolution(pattern, pattern.rules[rule].condition, box);
        }
        return remembered->second;
    }

    // The valuations ν of the rule such that word[begin, end) belongs to ⟦expression⟧ν.
    // For a concatenation, firstPart restricts the expression to its parts from that one on.
    const ValuationSet& valuationsOf(const Algex::KernelRule& rule, Algex::ExpressionIndex expression, std::size_t firstPart, std::size_t begin, std::size_t end)
    {
        const std::size_t length = end - begin;
        RememberedValuations& remembered = valuationsOfSpansOfLength[length][(firstSlotOfExpression[expression] + firstPart) * (wordLength + 1 - length) + begin];
        if (!remembered.isComputed) {
            remembered.valuations = computeValuationsOf(rule, expression, firstPart, begin, end);
            remembered.isComputed = true;
        }
        return remembered.valuations;
    }

    ValuationSet computeValuationsOf(const Algex::KernelRule& rule, Algex::ExpressionIndex expression, std::size_t firstPart, std::size_t begin, std::size_t end)
    {
        return std::visit(
            Algex::Overloaded{
                [&](const Algex::OneCharacter& oneCharacter) { return ValuationSet::everyValuationWhen(end == begin + 1 && oneCharacter.allowedCharacters.contains(word[begin])); },
                [&](const Algex::RuleCall& call) { return ValuationSet::everyValuationWhen(ruleHolds(call.rule, begin, end)); },
                [&](const Algex::Concatenation& concatenation) { return valuationsOfConcatenation(rule, expression, concatenation, firstPart, begin, end); },
                [&](const Algex::Alternative& alternative) { return valuationsOfAlternative(rule, alternative, begin, end); },
                [&](const Algex::BoundRepetition& repetition) { return valuationsOfRepetition(rule, expression, repetition, begin, end); },
            },
            pattern.expressions[expression]);
    }

    // ⟦e1 | e2⟧ν = ⟦e1⟧ν ∪ ⟦e2⟧ν
    ValuationSet valuationsOfAlternative(const Algex::KernelRule& rule, const Algex::Alternative& alternative, std::size_t begin, std::size_t end)
    {
        ValuationSet valuations;
        for (const Algex::ExpressionIndex branch : alternative.branches) {
            valuations.insertEveryValuationOf(valuationsOf(rule, branch, 0, begin, end));
        }
        return valuations;
    }

    // ⟦e1 e2⟧ν = ⟦e1⟧ν · ⟦e2⟧ν: the span is cut after the first of the parts that are left, at every place in turn.
    ValuationSet valuationsOfConcatenation(const Algex::KernelRule& rule, Algex::ExpressionIndex expression, const Algex::Concatenation& concatenation, std::size_t firstPart,
        std::size_t begin, std::size_t end)
    {
        if (concatenation.parts.empty()) {
            return ValuationSet::everyValuationWhen(begin == end);
        }
        const Algex::ExpressionIndex part = concatenation.parts[firstPart];
        if (firstPart + 1 == concatenation.parts.size()) {
            return valuationsOf(rule, part, 0, begin, end);
        }
        ValuationSet valuations;
        for (std::size_t middle = begin; middle <= end; ++middle) {
            valuations.insertEveryValuationOf(valuationsInBoth(valuationsOf(rule, part, 0, begin, middle), valuationsOf(rule, expression, firstPart + 1, middle, end)));
        }
        return valuations;
    }

    [[nodiscard]] static ValuationSet valuationsWhereTurnsAre(const Algex::KernelRule& rule, const Algex::BoundRepetition& repetition, Algex::AllowedValues turns)
    {
        Algex::ValuationBox box(rule.variableNames.size());
        box[repetition.countVariable] = turns;
        ValuationSet valuations;
        valuations.insert(std::move(box));
        return valuations;
    }

    // ⟦body{x}⟧ν = (⟦body⟧)^ν(x). No variable changes what the body matches, so the question is in how many turns the
    // body covers the span: in one turn more than it takes to cover a beginning of the span, when the body matches the rest.
    // A turn that takes no character can always be added: the numbers of turns then go from the fewest one up.
    ValuationSet valuationsOfRepetition(const Algex::KernelRule& rule, Algex::ExpressionIndex expression, const Algex::BoundRepetition& repetition, std::size_t begin, std::size_t end)
    {
        const auto bodyMatches = [&](std::size_t from, std::size_t to) { return !valuationsOf(rule, repetition.body, 0, from, to).isEmpty(); };
        const bool aTurnMayTakeNoCharacter = bodyMatches(begin, begin);
        const auto turnsFrom = [&](Algex::Integer fewest) { return aTurnMayTakeNoCharacter ? Algex::AllowedValues::atLeast(fewest) : Algex::AllowedValues::exactly(fewest); };
        if (begin == end) {
            return valuationsWhereTurnsAre(rule, repetition, turnsFrom(0));
        }
        ValuationSet valuations;
        for (std::size_t lastTurnBegin = begin; lastTurnBegin < end; ++lastTurnBegin) {
            const ValuationSet& ofTheBeginning = valuationsOf(rule, expression, 0, begin, lastTurnBegin);
            if (ofTheBeginning.isEmpty() || !bodyMatches(lastTurnBegin, end)) {
                continue;
            }
            if (ofTheBeginning.holdsEveryValuation) {
                valuations.insertEveryValuationOf(valuationsWhereTurnsAre(rule, repetition, turnsFrom(1)));
            }
            for (const Algex::ValuationBox& box : ofTheBeginning.sortedBoxes) {
                valuations.insertEveryValuationOf(valuationsWhereTurnsAre(rule, repetition, turnsFrom(box[repetition.countVariable].least + 1)));
            }
        }
        return valuations;
    }

    const Algex::KernelPattern& pattern;
    std::u32string_view word;
    std::size_t wordLength;
    std::vector<std::vector<bool>> ruleHoldsSpan;
    std::vector<std::size_t> firstSlotOfExpression;
    std::size_t slotCount = 0;
    std::vector<std::vector<RememberedValuations>> valuationsOfSpansOfLength;
    std::map<std::pair<Algex::RuleIndex, Algex::ValuationBox>, bool> answersOfTheSolver;
};

// Whether the word belongs to the language of the rule. The pattern must be well-formed.
inline bool wordBelongsToRule(const Algex::KernelPattern& pattern, Algex::RuleIndex rule, std::u32string_view word)
{
    return WordAnalysis(pattern, word).ruleHoldsTheWholeWord(rule);
}

}
