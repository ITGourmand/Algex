#pragma once

#include "Algex/Integer.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/LinearConstraintSolver.hpp"

#include <optional>
#include <vector>

namespace Algex {

// For each bound repetition of a well-formed pattern, by its place among the expressions: the number of turns from which
// its rule no longer tells one number from another. It is 0 for x*, which no condition bears on, 1 for x+, and 3 for
// x{n} under the condition n >= 3. Nothing when the turns have to be counted to the end, because their variable counts
// another repetition as well or is compared with another variable. Nothing either for what is not a bound repetition.
[[nodiscard]] std::vector<std::optional<Integer>> turnsWorthCounting(const KernelPattern& pattern);

// One turn more, counted no further than what it is worth: from there on, one number of turns stands for every number that
// follows.
[[nodiscard]] AllowedValues oneTurnMoreThan(AllowedValues turns, std::optional<Integer> worthCounting);

// Counts the turns of the bound repetitions of a pattern in that way. A turn that takes no character changes no word, so
// when a repetition has one, its turns can always be more than the ones that were counted.
class TurnCounter {
public:
    explicit TurnCounter(const KernelPattern& pattern);

    [[nodiscard]] AllowedValues turnsOfTheEmptyWord(ExpressionIndex repetition, bool aTurnMayTakeNoCharacter) const;
    [[nodiscard]] AllowedValues oneTurnMoreThan(AllowedValues turns, ExpressionIndex repetition) const;

private:
    std::vector<std::optional<Integer>> turnsWorthCountingOf;
};

}
