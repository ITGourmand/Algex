#pragma once

#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/ReadingSteps.hpp"

#include <span>

// What the steps that only count do to the counts of a reading. The answer is no when the reading cannot take the step.

namespace Algex {

[[nodiscard]] bool take(const GoOn& step, std::span<AllowedValues> counts);
[[nodiscard]] bool take(const BeginTurns& step, std::span<AllowedValues> counts);
[[nodiscard]] bool take(const TakeOneTurnMore& step, std::span<AllowedValues> counts);
[[nodiscard]] bool take(const EndTurn& step, std::span<AllowedValues> counts);
[[nodiscard]] bool take(const EndTurnWithoutCharacter& step, std::span<AllowedValues> counts);
[[nodiscard]] bool take(const LeaveTurns& step, std::span<AllowedValues> counts);
[[nodiscard]] bool take(const SetCount& step, std::span<AllowedValues> counts);

// The values of the variables of a rule whose counts begin at this one: every value for a variable that nothing counted.
[[nodiscard]] ValuationBox valuationsIn(const ReadingSteps& steps, RuleIndex rule, std::span<const AllowedValues> countsOfTheRule);

}
