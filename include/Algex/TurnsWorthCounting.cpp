#include "Algex/TurnsWorthCounting.hpp"

#include <algorithm>
#include <cstddef>
#include <variant>

namespace Algex {

namespace {

// The value from which a variable changes nothing any more, or nothing when there is none.
using SettledFrom = std::optional<Integer>;

SettledFrom fromWhereBothAreSettled(SettledFrom one, SettledFrom other)
{
    return one && other ? SettledFrom(std::max(*one, *other)) : std::nullopt;
}

// coefficient × variable + constant <= 0  has one answer for the small values and the other one for all that follow:
// the value where the second begins. When the two terms pull the same way there is one answer only.
SettledFrom whereTheAnswerIsSettled(Integer coefficient, Integer constant)
{
    const bool everyValueGetsOneAnswer = (coefficient < 0) == (constant <= 0);
    if (everyValueGetsOneAnswer) {
        return 0;
    }
    const std::optional<Integer> valueWhereTheTermsMeet = differenceWithoutOverflow(0, constant / coefficient);
    const bool theSecondAnswerBeginsAfterIt = coefficient > 0 || constant % coefficient != 0;
    return valueWhereTheTermsMeet ? sumWithoutOverflow(*valueWhereTheTermsMeet, theSecondAnswerBeginsAfterIt ? 1 : 0) : std::nullopt;
}

// A comparison of a variable with a number settles from some value on; a comparison of two variables never does.
void readComparison(const LinearExpression& comparison, std::vector<SettledFrom>& settledFromOfVariable)
{
    const bool comparesOneVariableWithANumber = comparison.scaledVariables.size() == 1;
    for (const ScaledVariable& scaled : comparison.scaledVariables) {
        SettledFrom& settledFrom = settledFromOfVariable[scaled.variable];
        settledFrom = comparesOneVariableWithANumber ? fromWhereBothAreSettled(settledFrom, whereTheAnswerIsSettled(scaled.coefficient, comparison.constant)) : std::nullopt;
    }
}

// Where an expression stands in the pattern. A bound repetition belongs to one rule only.
struct PlacesOfExpression {
    RuleIndex rule = 0;
    unsigned int count = 0;

    void add(const PlacesOfExpression& places)
    {
        constexpr unsigned int severalPlaces = 2;
        rule = places.rule;
        count = std::min(count + places.count, severalPlaces);
    }
};

AllowedValues countedNoFurtherThan(std::optional<Integer> worthCounting, AllowedValues turns)
{
    return worthCounting && turns.least >= *worthCounting ? AllowedValues::atLeast(*worthCounting) : turns;
}

// An expression comes after its parts: read from the last one down, each expression is reached once all its places are
// known, and gives them to its parts.
std::vector<PlacesOfExpression> placesOfEachExpression(const KernelPattern& pattern)
{
    std::vector<PlacesOfExpression> placesOf(pattern.expressions.size());
    for (RuleIndex rule = 0; rule < pattern.rules.size(); ++rule) {
        placesOf[pattern.rules[rule].body].add({rule, 1});
    }
    for (std::size_t expression = pattern.expressions.size(); expression-- > 0;) {
        for (const ExpressionIndex part : partsOf(pattern.expressions[expression])) {
            if (placesOf[expression].count > 0) {
                placesOf[part].add(placesOf[expression]);
            }
        }
    }
    return placesOf;
}

}

std::vector<std::optional<Integer>> turnsWorthCounting(const KernelPattern& pattern)
{
    const std::vector<PlacesOfExpression> placesOf = placesOfEachExpression(pattern);
    std::vector<std::vector<SettledFrom>> settledFromOf;
    std::vector<std::vector<unsigned int>> repetitionsCountedBy;
    for (const KernelRule& rule : pattern.rules) {
        settledFromOf.emplace_back(rule.variableNames.size(), 0);
        forEachComparisonIn(pattern, rule.condition, [&](const LinearExpression& comparison) { readComparison(comparison, settledFromOf.back()); });
        repetitionsCountedBy.emplace_back(rule.variableNames.size(), 0);
    }
    const auto forEachBoundRepetition = [&](auto action) {
        for (ExpressionIndex expression = 0; expression < pattern.expressions.size(); ++expression) {
            const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
            if (repetition != nullptr && placesOf[expression].count > 0) {
                action(expression, placesOf[expression], repetition->countVariable);
            }
        }
    };
    forEachBoundRepetition([&](ExpressionIndex, const PlacesOfExpression& places, VariableIndex variable) { repetitionsCountedBy[places.rule][variable] += places.count; });

    std::vector<std::optional<Integer>> turnsOfRepetition(pattern.expressions.size());
    forEachBoundRepetition([&](ExpressionIndex repetition, const PlacesOfExpression& places, VariableIndex variable) {
        if (repetitionsCountedBy[places.rule][variable] == 1) {
            turnsOfRepetition[repetition] = settledFromOf[places.rule][variable];
        }
    });
    return turnsOfRepetition;
}

AllowedValues oneTurnMoreThan(AllowedValues turns, std::optional<Integer> worthCounting)
{
    const Integer most = turns.most == AllowedValues::withoutLimit ? AllowedValues::withoutLimit : turns.most + 1;
    return countedNoFurtherThan(worthCounting, {turns.least + 1, most});
}

TurnCounter::TurnCounter(const KernelPattern& pattern)
    : turnsWorthCountingOf(turnsWorthCounting(pattern))
{
}

AllowedValues TurnCounter::turnsOfTheEmptyWord(ExpressionIndex repetition, bool aTurnMayTakeNoCharacter) const
{
    return countedNoFurtherThan(turnsWorthCountingOf[repetition], aTurnMayTakeNoCharacter ? AllowedValues::atLeast(0) : AllowedValues::exactly(0));
}

AllowedValues TurnCounter::oneTurnMoreThan(AllowedValues turns, ExpressionIndex repetition) const
{
    return Algex::oneTurnMoreThan(turns, turnsWorthCountingOf[repetition]);
}

}
