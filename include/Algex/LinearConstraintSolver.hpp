#pragma once

#include "Algex/Kernel.hpp"

#include <compare>
#include <cstddef>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

namespace Algex {

// The values a variable may take: exactly `least`, or every natural number from `least` up.
struct AllowedValues {
    Integer least = 0;
    bool isExact = false;

    auto operator<=>(const AllowedValues&) const = default;
};

// One entry per variable of a rule: the valuations that give every variable one of its allowed values.
using ValuationBox = std::vector<AllowedValues>;

// The valuations that lie in both boxes, or nothing when there is none.
[[nodiscard]] std::optional<ValuationBox> intersectionOf(const ValuationBox& first, const ValuationBox& second);

// One question took the solver more than maximumStepsOfTheSolver steps, its condition mentions more than
// maximumUnknownsOfOneCondition variables whose value is not exact, or it nests too many disjunctions.
class SolverLimitExceeded : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

inline constexpr Integer maximumStepsOfTheSolver = 20'000'000;
inline constexpr std::size_t maximumUnknownsOfOneCondition = 128;

// Whether the variables of the rule can take natural values, each inside its allowed values, that satisfy the condition
// of the rule. The answer is exact: the unknowns are eliminated one by one (docs/reference-recognizer.md).
// Throws std::overflow_error when a coefficient leaves the 64-bit range, and SolverLimitExceeded.
[[nodiscard]] bool conditionHasSolution(const KernelPattern& pattern, const KernelRule& rule, std::span<const AllowedValues> allowedValues);

}
