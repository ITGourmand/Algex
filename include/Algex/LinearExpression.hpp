#pragma once

#include "Algex/Integer.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace Algex {

using VariableIndex = std::uint32_t;

struct ScaledVariable {
    VariableIndex variable = 0;
    Integer coefficient = 0;

    bool operator==(const ScaledVariable&) const = default;
};

// constant + the sum of coefficient × variable. The variables are sorted and no coefficient is zero.
struct LinearExpression {
    Integer constant = 0;
    std::vector<ScaledVariable> scaledVariables;

    [[nodiscard]] static LinearExpression ofConstant(Integer value);
    [[nodiscard]] static LinearExpression ofVariable(VariableIndex variable);

    [[nodiscard]] bool isConstant() const { return scaledVariables.empty(); }
    [[nodiscard]] Integer coefficientOf(VariableIndex variable) const;

    bool operator==(const LinearExpression&) const = default;
};

// Nothing when a coefficient or the constant leaves the range of Integer.
[[nodiscard]] std::optional<LinearExpression> sumOf(const LinearExpression& left, const LinearExpression& right);
[[nodiscard]] std::optional<LinearExpression> differenceOf(const LinearExpression& left, const LinearExpression& right);
[[nodiscard]] std::optional<LinearExpression> productOf(const LinearExpression& expression, Integer factor);

}
