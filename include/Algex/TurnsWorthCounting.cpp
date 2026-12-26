#include "Algex/TurnsWorthCounting.hpp"

#include "Algex/ConditionParts.hpp"

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <variant>

namespace Algex {

namespace {

// What a condition makes of the values of a variable: from some value on, one is worth the next one, or the one that comes
// a period later. Nothing when all of them are told apart.
using WorthOfValues = std::optional<WorthOfTurns>;

WorthOfValues worthForBoth(WorthOfValues one, WorthOfValues other)
{
    if (!one || !other) {
        return std::nullopt;
    }
    const std::optional<Integer> period = productWithoutOverflow(one->period / std::gcd(one->period, other->period), other->period);
    return period ? WorthOfValues({std::max(one->from, other->from), *period}) : std::nullopt;
}

// coefficient × variable + constant <= 0  has one answer for the small values and the other one for all that follow:
// the value where the second begins. When the two terms pull the same way there is one answer only.
WorthOfValues worthForTheComparison(Integer coefficient, Integer constant)
{
    const bool everyValueGetsOneAnswer = (coefficient < 0) == (constant <= 0);
    if (everyValueGetsOneAnswer) {
        return WorthOfTurns{};
    }
    const std::optional<Integer> valueWhereTheTermsMeet = differenceWithoutOverflow(0, constant / coefficient);
    const bool theSecondAnswerBeginsAfterIt = coefficient > 0 || constant % coefficient != 0;
    const std::optional<Integer> from = valueWhereTheTermsMeet ? sumWithoutOverflow(*valueWhereTheTermsMeet, theSecondAnswerBeginsAfterIt ? 1 : 0) : std::nullopt;
    return from ? WorthOfValues({.from = *from}) : std::nullopt;
}

// A comparison with a number gives one answer from some value on. One with another variable tells every value apart, but
// for the definition of a remainder, which leaves the remainder as it is once the dividend grows by a multiple of the
// divisor. That is of use for a variable alone: when several are asked about at once, a block keeps the number of its
// turns for nothing, and the numbers that are worth each other do not follow each other.
std::vector<WorthOfValues> worthOfTheValuesIn(const KernelPattern& pattern, const KernelRule& rule)
{
    std::vector<WorthOfValues> worthOf(rule.variableNames.size(), WorthOfTurns{});
    const auto definesARemainder = [&](const LinearExpression& comparison) {
        return std::ranges::any_of(rule.remainders, [&](const Remainder& remainder) { return std::ranges::contains(comparison.scaledVariables, remainder.quotient.front(), &ScaledVariable::variable); });
    };
    forEachComparisonIn(pattern, rule.condition, [&](const LinearExpression& comparison) {
        if (definesARemainder(comparison)) {
            return;
        }
        const bool comparesOneVariableWithANumber = comparison.scaledVariables.size() == 1;
        for (const ScaledVariable& scaled : comparison.scaledVariables) {
            worthOf[scaled.variable] = comparesOneVariableWithANumber ? worthForBoth(worthOf[scaled.variable], worthForTheComparison(scaled.coefficient, comparison.constant)) : std::nullopt;
        }
    });
    const std::vector<bool> isAmongSeveral = partsOfTheConditionOf(rule, pattern).isAmongSeveral;
    for (const Remainder& remainder : rule.remainders) {
        for (const ScaledVariable& scaled : remainder.dividend.scaledVariables) {
            const Integer sharedByBoth = std::gcd(remainder.divisor, flooredRemainder(scaled.coefficient, remainder.divisor));
            const WorthOfValues period = isAmongSeveral[scaled.variable] ? std::nullopt : WorthOfValues({.period = remainder.divisor / sharedByBoth});
            worthOf[scaled.variable] = worthForBoth(worthOf[scaled.variable], period);
        }
    }
    return worthOf;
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

std::vector<std::optional<WorthOfTurns>> turnsWorthCounting(const KernelPattern& pattern)
{
    const std::vector<PlacesOfExpression> placesOf = placesOfEachExpression(pattern);
    std::vector<std::vector<WorthOfValues>> worthOf;
    std::vector<std::vector<unsigned int>> repetitionsCountedBy;
    for (const KernelRule& rule : pattern.rules) {
        worthOf.push_back(worthOfTheValuesIn(pattern, rule));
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

    std::vector<std::optional<WorthOfTurns>> turnsOfRepetition(pattern.expressions.size());
    forEachBoundRepetition([&](ExpressionIndex repetition, const PlacesOfExpression& places, VariableIndex variable) {
        if (repetitionsCountedBy[places.rule][variable] == 1) {
            turnsOfRepetition[repetition] = worthOf[places.rule][variable];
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
{
    for (const std::optional<WorthOfTurns>& worth : turnsWorthCounting(pattern)) {
        turnsWorthCountingOf.push_back(worth && worth->period == 1 ? std::optional(worth->from) : std::nullopt);
    }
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
