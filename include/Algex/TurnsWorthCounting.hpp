#pragma once

#include "Algex/Integer.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/LinearConstraintSolver.hpp"

#include <optional>
#include <vector>

namespace Algex {

// From some number of turns on, a rule does not tell a number from the one that is `period` more: the numbers below
// from + period are the only ones worth telling apart.
struct WorthOfTurns {
    Integer from = 0;
    Integer period = 1;

    bool operator==(const WorthOfTurns&) const = default;
};

// For each bound repetition of a well-formed pattern, by its place among the expressions. The numbers begin to be worth
// each other from 0 on for x*, which no condition bears on, from 1 for x+, and from 3 for x{n} under the condition
// n >= 3; under the condition n % 2 == 0, each number is worth the one that is 2 more. Nothing when the turns are to be
// counted to the end, because their variable counts another repetition as well or is compared with another variable.
// Nothing either for what is not a bound repetition.
[[nodiscard]] std::vector<std::optional<WorthOfTurns>> turnsWorthCounting(const KernelPattern& pattern);

// One turn more, counted no further than what it is worth: from there on, one number of turns stands for every number that
// follows.
[[nodiscard]] AllowedValues oneTurnMoreThan(AllowedValues turns, std::optional<Integer> worthCounting);

// Counts the turns of the bound repetitions of a pattern in that way, and to the end where a period would come back. A turn
// that takes no character changes no word, so when a repetition has one, its turns can always be more than the ones that
// were counted.
class TurnCounter {
public:
    explicit TurnCounter(const KernelPattern& pattern);

    [[nodiscard]] AllowedValues turnsOfTheEmptyWord(ExpressionIndex repetition, bool aTurnMayTakeNoCharacter) const;
    [[nodiscard]] AllowedValues oneTurnMoreThan(AllowedValues turns, ExpressionIndex repetition) const;

private:
    std::vector<std::optional<Integer>> turnsWorthCountingOf;
};

}
