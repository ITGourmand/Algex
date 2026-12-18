#include "Algex/LinearExpression.hpp"

#include <algorithm>

namespace Algex {

LinearExpression LinearExpression::ofConstant(Integer value)
{
    LinearExpression expression;
    expression.constant = value;
    return expression;
}

LinearExpression LinearExpression::ofVariable(VariableIndex variable)
{
    LinearExpression expression;
    expression.scaledVariables.push_back({variable, 1});
    return expression;
}

Integer LinearExpression::coefficientOf(VariableIndex variable) const
{
    const auto found = std::ranges::lower_bound(scaledVariables, variable, {}, &ScaledVariable::variable);
    return found != scaledVariables.end() && found->variable == variable ? found->coefficient : 0;
}

std::optional<LinearExpression> productOf(const LinearExpression& expression, Integer factor)
{
    LinearExpression product;
    if (factor == 0) {
        return product;
    }
    const std::optional<Integer> constant = productWithoutOverflow(expression.constant, factor);
    if (!constant) {
        return std::nullopt;
    }
    product.constant = *constant;
    product.scaledVariables.reserve(expression.scaledVariables.size());
    for (const ScaledVariable& scaledVariable : expression.scaledVariables) {
        const std::optional<Integer> coefficient = productWithoutOverflow(scaledVariable.coefficient, factor);
        if (!coefficient) {
            return std::nullopt;
        }
        product.scaledVariables.push_back({scaledVariable.variable, *coefficient});
    }
    return product;
}

std::optional<LinearExpression> sumOf(const LinearExpression& left, const LinearExpression& right)
{
    LinearExpression sum;
    const std::optional<Integer> constant = sumWithoutOverflow(left.constant, right.constant);
    if (!constant) {
        return std::nullopt;
    }
    sum.constant = *constant;

    auto leftPart = left.scaledVariables.begin();
    auto rightPart = right.scaledVariables.begin();
    while (leftPart != left.scaledVariables.end() || rightPart != right.scaledVariables.end()) {
        if (rightPart == right.scaledVariables.end() || (leftPart != left.scaledVariables.end() && leftPart->variable < rightPart->variable)) {
            sum.scaledVariables.push_back(*leftPart++);
        } else if (leftPart == left.scaledVariables.end() || rightPart->variable < leftPart->variable) {
            sum.scaledVariables.push_back(*rightPart++);
        } else {
            const std::optional<Integer> coefficient = sumWithoutOverflow(leftPart->coefficient, rightPart->coefficient);
            if (!coefficient) {
                return std::nullopt;
            }
            if (*coefficient != 0) {
                sum.scaledVariables.push_back({leftPart->variable, *coefficient});
            }
            ++leftPart;
            ++rightPart;
        }
    }
    return sum;
}

std::optional<LinearExpression> differenceOf(const LinearExpression& left, const LinearExpression& right)
{
    const std::optional<LinearExpression> oppositeOfRight = productOf(right, -1);
    return oppositeOfRight ? sumOf(left, *oppositeOfRight) : std::nullopt;
}

}
