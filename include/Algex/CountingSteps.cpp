#include "Algex/CountingSteps.hpp"

#include "Algex/TurnsWorthCounting.hpp"

#include <optional>

namespace Algex {

bool take(const GoOn&, std::span<AllowedValues>)
{
    return true;
}

bool take(const BeginTurns& step, std::span<AllowedValues> counts)
{
    counts[step.turns] = step.noTurn;
    return true;
}

bool take(const TakeOneTurnMore& step, std::span<AllowedValues> counts)
{
    const Integer turns = counts[step.turns].least;
    return turns < step.mostTurns && turns < counts[step.count].most;
}

bool take(const EndTurn& step, std::span<AllowedValues> counts)
{
    counts[step.turns] = oneTurnMoreThan(counts[step.turns], step.worthCounting);
    return true;
}

// Such a turn teaches something the first time only.
bool take(const EndTurnWithoutCharacter& step, std::span<AllowedValues> counts)
{
    const AllowedValues turns = counts[step.turns];
    counts[step.turns] = AllowedValues::atLeast(turns.least);
    return turns.most != AllowedValues::withoutLimit;
}

bool take(const LeaveTurns& step, std::span<AllowedValues> counts)
{
    const std::optional<AllowedValues> count = valuesInBoth(counts[step.turns], counts[step.count]);
    counts[step.turns] = AllowedValues();
    counts[step.count] = count.value_or(AllowedValues());
    return count.has_value();
}

bool take(const SetCount& step, std::span<AllowedValues> counts)
{
    counts[step.count] = step.value;
    return true;
}

ValuationBox valuationsIn(const ReadingSteps& steps, RuleIndex rule, std::span<const AllowedValues> countsOfTheRule)
{
    ValuationBox valuations(steps.pattern.rules[rule].variableNames.size());
    for (const CountedVariable& counted : steps.countsOfRule[rule].variables) {
        valuations[counted.variable] = countsOfTheRule[counted.count];
    }
    return valuations;
}

}
