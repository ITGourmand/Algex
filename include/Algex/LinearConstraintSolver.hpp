#pragma once

#include "Algex/Kernel.hpp"

#include <compare>
#include <cstddef>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <vector>

namespace Algex {

// The values a variable may take: every natural number from `least` to `most`, both included.
struct AllowedValues {
    static constexpr Integer withoutLimit = std::numeric_limits<Integer>::max();

    Integer least = 0;
    Integer most = withoutLimit;

    [[nodiscard]] static constexpr AllowedValues exactly(Integer value) { return {value, value}; }
    [[nodiscard]] static constexpr AllowedValues atLeast(Integer least) { return {least, withoutLimit}; }

    [[nodiscard]] constexpr bool isExact() const { return least == most; }
    [[nodiscard]] constexpr bool isEveryValue() const { return least == 0 && most == withoutLimit; }

    auto operator<=>(const AllowedValues&) const = default;
};

// The values that both allow, or nothing when there is none.
[[nodiscard]] std::optional<AllowedValues> valuesInBoth(AllowedValues first, AllowedValues second);

// The values that one or the other allows, or nothing when some value between them is allowed by neither.
[[nodiscard]] std::optional<AllowedValues> valuesInEither(AllowedValues first, AllowedValues second);

// One entry per variable of a rule: the valuations that give every variable one of its allowed values.
using ValuationBox = std::vector<AllowedValues>;

// The valuations that lie in both boxes, which are those of one rule, or nothing when there is none.
[[nodiscard]] std::optional<ValuationBox> intersectionOf(const ValuationBox& first, const ValuationBox& second);

// One question took the solver more steps than it was allowed, its condition mentions more than
// maximumUnknownsOfOneCondition variables whose value is not exact, or it nests too many disjunctions.
class SolverLimitExceeded : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

inline constexpr Integer maximumStepsOfTheSolver = 20'000'000;
inline constexpr std::size_t maximumUnknownsOfOneCondition = 128;

// Whether the variables of a rule can take natural values, each inside its allowed values, that satisfy this
// condition of the pattern. The answer is exact: the unknowns are eliminated one by one (docs/engine.md, section 4).
// Throws std::overflow_error when a coefficient leaves the 64-bit range, SolverLimitExceeded, among other reasons
// when the question takes more than maximumSteps steps, and std::out_of_range when the condition bears on a variable
// that has no allowed values.
[[nodiscard]] bool conditionHasSolution(const KernelPattern& pattern, ConditionIndex condition, std::span<const AllowedValues> allowedValues,
    Integer maximumSteps = maximumStepsOfTheSolver);

// The same, for whoever asks many questions and counts what they take.
struct AnswerOfTheSolver {
    bool hasSolution = false;
    Integer stepCount = 0;
};
[[nodiscard]] AnswerOfTheSolver answerOfTheSolver(const KernelPattern& pattern, ConditionIndex condition, std::span<const AllowedValues> allowedValues, Integer maximumSteps);

// Among the valuations that give each variable one of its allowed values. Nothing where it is not known.
struct TruthOfACondition {
    std::optional<bool> holdsSomewhere;
    std::optional<bool> failsSomewhere;

    bool operator==(const TruthOfACondition&) const = default;
};

// What the least and the greatest value of each comparison tell, without eliminating anything. They tell everything of
// one comparison, and of any condition once every variable has one value.
[[nodiscard]] TruthOfACondition truthByTheExtremeValues(const KernelPattern& pattern, ConditionIndex condition, std::span<const AllowedValues> allowedValues);

}
