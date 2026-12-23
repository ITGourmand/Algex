#include "Algex/LinearExpression.hpp"

#include <algorithm>
#include <span>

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

namespace {

using RemainingTerms = std::span<const ScaledVariable>;

// The smallest variable that one of the two lists still mentions; one of them is not empty.
VariableIndex firstVariableOf(RemainingTerms left, RemainingTerms right)
{
    if (left.empty()) {
        return right.front().variable;
    }
    return right.empty() ? left.front().variable : std::min(left.front().variable, right.front().variable);
}

// The coefficient of the variable when the list mentions it next, and that term is then passed; 0 otherwise.
Integer takeCoefficientOf(VariableIndex variable, RemainingTerms& terms)
{
    if (terms.empty() || terms.front().variable != variable) {
        return 0;
    }
    const Integer coefficient = terms.front().coefficient;
    terms = terms.subspan(1);
    return coefficient;
}

// The constants combined, and the coefficients of each variable combined: a variable that one side does not mention
// has coefficient 0 there. Both lists of variables are sorted, and so is the result.
template <class Combine>
std::optional<LinearExpression> combinedTermByTerm(const LinearExpression& left, const LinearExpression& right, Combine combine)
{
    LinearExpression combination;
    const std::optional<Integer> constant = combine(left.constant, right.constant);
    if (!constant) {
        return std::nullopt;
    }
    combination.constant = *constant;

    RemainingTerms leftTerms = left.scaledVariables;
    RemainingTerms rightTerms = right.scaledVariables;
    while (!leftTerms.empty() || !rightTerms.empty()) {
        const VariableIndex variable = firstVariableOf(leftTerms, rightTerms);
        const Integer leftCoefficient = takeCoefficientOf(variable, leftTerms);
        const Integer rightCoefficient = takeCoefficientOf(variable, rightTerms);
        const std::optional<Integer> coefficient = combine(leftCoefficient, rightCoefficient);
        if (!coefficient) {
            return std::nullopt;
        }
        if (*coefficient != 0) {
            combination.scaledVariables.push_back({variable, *coefficient});
        }
    }
    return combination;
}

}

std::optional<LinearExpression> sumOf(const LinearExpression& left, const LinearExpression& right)
{
    return combinedTermByTerm(left, right, sumWithoutOverflow);
}

std::optional<LinearExpression> differenceOf(const LinearExpression& left, const LinearExpression& right)
{
    return combinedTermByTerm(left, right, differenceWithoutOverflow);
}

}
