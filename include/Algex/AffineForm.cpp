#include "Algex/AffineForm.hpp"

#include "Algex/Arithmetic.hpp"

#include <algorithm>

namespace Algex {

std::optional<AffineForm> AffineForm::ofDifference(const ExpressionTree& tree, ExpressionNodeIndex left, ExpressionNodeIndex right, const VariableTable& variables)
{
    const auto leftForm = of(tree, left, variables);
    const auto rightForm = of(tree, right, variables);
    if (!leftForm || !rightForm) {
        return std::nullopt;
    }
    return combine(*leftForm, *rightForm, -1);
}

std::optional<AffineForm> AffineForm::ofDefinition(VariableIndex defined, const ExpressionTree& tree, const VariableTable& variables)
{
    const auto expression = of(tree, tree.root, variables);
    if (!expression) {
        return std::nullopt;
    }
    AffineForm definedVariable;
    definedVariable.termList.push_back(Term{defined, 1});
    return combine(*expression, definedVariable, -1);
}

AffineSolution AffineForm::solveForZero(VariableIndex unknown, const Integer* variableValues) const
{
    Integer unknownCoefficient = 0;
    Integer knownPart = constant;
    for (const Term& term : termList) {
        if (term.variable == unknown) {
            unknownCoefficient = term.coefficient;
            continue;
        }
        Integer contribution = 0;
        if (!Arithmetic::multiplyWithoutOverflow(term.coefficient, variableValues[term.variable], contribution)
            || !Arithmetic::addWithoutOverflow(knownPart, contribution, knownPart)) {
            return {AffineSolutionKind::Impossible, 0};
        }
    }
    if (unknownCoefficient == 0) {
        return {AffineSolutionKind::Undetermined, 0};
    }
    Integer target = 0;
    if (Arithmetic::negate(knownPart, target) != EvaluationStatus::Valid || target % unknownCoefficient != 0) {
        return {AffineSolutionKind::Impossible, 0};
    }
    Integer solution = 0;
    if (Arithmetic::floorDivide(target, unknownCoefficient, solution) != EvaluationStatus::Valid) {
        return {AffineSolutionKind::Impossible, 0};
    }
    return {AffineSolutionKind::Determined, solution};
}

std::optional<AffineForm> AffineForm::of(const ExpressionTree& tree, ExpressionNodeIndex index, const VariableTable& variables)
{
    const ExpressionNode& node = tree.node(index);
    if (node.valueKind != ValueKind::Integer && node.valueKind != ValueKind::Unknown) {
        return std::nullopt;
    }
    switch (node.kind) {
    case ExpressionNodeKind::IntegerLiteral: {
        AffineForm form;
        form.constant = node.literal;
        return form;
    }
    case ExpressionNodeKind::Variable: {
        const auto variable = variables.find(node.variableName);
        if (!variable || variables.holdsText(*variable) || variables.isList(*variable)) {
            return std::nullopt;
        }
        AffineForm form;
        form.termList.push_back(Term{*variable, 1});
        return form;
    }
    case ExpressionNodeKind::Negation: {
        const auto operand = of(tree, node.operands[0], variables);
        return operand ? operand->scaledBy(-1) : std::nullopt;
    }
    case ExpressionNodeKind::UnaryPlus:
        return of(tree, node.operands[0], variables);
    case ExpressionNodeKind::Addition:
    case ExpressionNodeKind::Subtraction: {
        const auto left = of(tree, node.operands[0], variables);
        const auto right = of(tree, node.operands[1], variables);
        if (!left || !right) {
            return std::nullopt;
        }
        return combine(*left, *right, node.kind == ExpressionNodeKind::Addition ? 1 : -1);
    }
    case ExpressionNodeKind::Multiplication: {
        const auto left = of(tree, node.operands[0], variables);
        const auto right = of(tree, node.operands[1], variables);
        if (!left || !right) {
            return std::nullopt;
        }
        if (left->isConstant()) {
            return right->scaledBy(left->constant);
        }
        if (right->isConstant()) {
            return left->scaledBy(right->constant);
        }
        return std::nullopt;
    }
    default:
        return std::nullopt;
    }
}

std::optional<AffineForm> AffineForm::combine(const AffineForm& left, const AffineForm& right, Integer rightFactor)
{
    const auto scaledRight = right.scaledBy(rightFactor);
    if (!scaledRight) {
        return std::nullopt;
    }
    AffineForm result = left;
    if (!Arithmetic::addWithoutOverflow(result.constant, scaledRight->constant, result.constant)) {
        return std::nullopt;
    }
    for (const Term& term : scaledRight->termList) {
        const auto existing = std::ranges::find(result.termList, term.variable, &Term::variable);
        if (existing == result.termList.end()) {
            result.termList.push_back(term);
        } else if (!Arithmetic::addWithoutOverflow(existing->coefficient, term.coefficient, existing->coefficient)) {
            return std::nullopt;
        }
    }
    std::erase_if(result.termList, [](const Term& term) { return term.coefficient == 0; });
    return result;
}

std::optional<AffineForm> AffineForm::shifted(Integer delta) const
{
    AffineForm result = *this;
    if (!Arithmetic::addWithoutOverflow(result.constant, delta, result.constant)) {
        return std::nullopt;
    }
    return result;
}

bool AffineForm::mentions(VariableIndex variable) const
{
    return std::ranges::any_of(termList, [variable](const Term& term) { return term.variable == variable; });
}

std::optional<AffineForm> AffineForm::scaledBy(Integer factor) const
{
    AffineForm result;
    if (!Arithmetic::multiplyWithoutOverflow(constant, factor, result.constant)) {
        return std::nullopt;
    }
    for (const Term& term : termList) {
        Integer coefficient = 0;
        if (!Arithmetic::multiplyWithoutOverflow(term.coefficient, factor, coefficient)) {
            return std::nullopt;
        }
        if (coefficient != 0) {
            result.termList.push_back(Term{term.variable, coefficient});
        }
    }
    return result;
}

}
