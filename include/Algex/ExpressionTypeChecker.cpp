#include "Algex/ExpressionTypeChecker.hpp"

#include <format>

namespace Algex {

std::string_view describeKind(ValueKind kind)
{
    switch (kind) {
    case ValueKind::Integer:
        return "an integer";
    case ValueKind::Boolean:
        return "a true/false condition";
    case ValueKind::Text:
        return "a text";
    case ValueKind::IntegerList:
        return "a list of integers";
    case ValueKind::TextList:
        return "a list of texts";
    case ValueKind::Unknown:
        break;
    }
    return "a value";
}

ExpressionTypeChecker::ExpressionTypeChecker(ExpressionTree& tree, const VariableKindLookup& lookup)
    : tree(tree)
    , lookup(lookup)
{
}

std::expected<ValueKind, CompileError> ExpressionTypeChecker::check(ExpressionTree& tree, ExpectedValue expected, const VariableKindLookup& lookup)
{
    ExpressionTypeChecker checker(tree, lookup);
    try {
        const ValueKind result = checker.kindOf(tree.root);
        const std::size_t rootStart = tree.rootNode().sourceStart;
        switch (expected) {
        case ExpectedValue::Integer:
            if (result != ValueKind::Integer) {
                checker.fail(rootStart, "an integer expression is expected here (e.g. 2*n+1)");
            }
            break;
        case ExpectedValue::Condition:
            if (result != ValueKind::Boolean) {
                checker.fail(rootStart, "a condition is expected here (e.g. p == n + m)");
            }
            break;
        case ExpectedValue::IntegerOrText:
            if (result != ValueKind::Integer && result != ValueKind::Text) {
                checker.fail(rootStart, "a text or an integer is expected here (e.g. reverse(w) or n + 1)");
            }
            break;
        }
        return result;
    } catch (const TypeFailure& failure) {
        return std::unexpected(failure.error);
    }
}

ValueKind ExpressionTypeChecker::kindOf(ExpressionNodeIndex index)
{
    if (tree.nodes[index].valueKind != ValueKind::Unknown) {
        return tree.nodes[index].valueKind;
    }
    const ExpressionNode& node = tree.nodes[index];
    ValueKind result = ValueKind::Unknown;
    switch (node.kind) {
    case ExpressionNodeKind::IntegerLiteral:
        result = ValueKind::Integer;
        break;
    case ExpressionNodeKind::BooleanLiteral:
        result = ValueKind::Boolean;
        break;
    case ExpressionNodeKind::TextLiteral:
        result = ValueKind::Text;
        break;
    case ExpressionNodeKind::Variable:
        result = typingOf(node).elementKind;
        break;
    case ExpressionNodeKind::ListElement: {
        const VariableTyping typing = typingOf(node);
        if (!typing.isList) {
            failNotAList(node);
        }
        require(node.operands[0], ValueKind::Integer, "a list index");
        result = typing.elementKind;
        break;
    }
    case ExpressionNodeKind::ListDeclaration:
        failMisplacedListDeclaration(node);
    case ExpressionNodeKind::Negation:
        require(node.operands[0], ValueKind::Integer, "the `-` sign");
        result = ValueKind::Integer;
        break;
    case ExpressionNodeKind::UnaryPlus:
        require(node.operands[0], ValueKind::Integer, "the `+` sign");
        result = ValueKind::Integer;
        break;
    case ExpressionNodeKind::LogicalNot:
        require(node.operands[0], ValueKind::Boolean, "`not`");
        result = ValueKind::Boolean;
        break;
    case ExpressionNodeKind::Addition: {
        const ValueKind left = kindOf(node.operands[0]);
        const ValueKind right = kindOf(node.operands[1]);
        if (left != right || (left != ValueKind::Integer && left != ValueKind::Text)) {
            failAt(node.sourceStart, "`+` expects two integers or two texts");
        }
        result = left;
        break;
    }
    case ExpressionNodeKind::Multiplication: {
        const ValueKind left = kindOf(node.operands[0]);
        const ValueKind right = kindOf(node.operands[1]);
        const bool integers = left == ValueKind::Integer && right == ValueKind::Integer;
        const bool repetition = (left == ValueKind::Text && right == ValueKind::Integer) || (left == ValueKind::Integer && right == ValueKind::Text);
        if (!integers && !repetition) {
            failAt(node.sourceStart, "`*` expects two integers, or a text and an integer (repetition)");
        }
        result = integers ? ValueKind::Integer : ValueKind::Text;
        break;
    }
    case ExpressionNodeKind::Subtraction:
        require(node.operands[0], ValueKind::Integer, "subtraction");
        require(node.operands[1], ValueKind::Integer, "subtraction");
        result = ValueKind::Integer;
        break;
    case ExpressionNodeKind::Division:
    case ExpressionNodeKind::Modulo:
        require(node.operands[0], ValueKind::Integer, "division and modulo");
        require(node.operands[1], ValueKind::Integer, "division and modulo");
        result = ValueKind::Integer;
        break;
    case ExpressionNodeKind::Power:
        require(node.operands[0], ValueKind::Integer, "the power operator `^`");
        require(node.operands[1], ValueKind::Integer, "the power operator `^`");
        result = ValueKind::Integer;
        break;
    case ExpressionNodeKind::Equal:
    case ExpressionNodeKind::NotEqual: {
        const ValueKind left = kindOf(node.operands[0]);
        if (kindOf(node.operands[1]) != left) {
            failMismatchedEquality(node.operands[1], left);
        }
        result = ValueKind::Boolean;
        break;
    }
    case ExpressionNodeKind::Less:
    case ExpressionNodeKind::LessOrEqual:
    case ExpressionNodeKind::Greater:
    case ExpressionNodeKind::GreaterOrEqual: {
        const ValueKind left = kindOf(node.operands[0]);
        const ValueKind right = kindOf(node.operands[1]);
        if (left != right || (left != ValueKind::Integer && left != ValueKind::Text)) {
            failAt(node.sourceStart, "an ordering comparison expects two integers or two texts");
        }
        result = ValueKind::Boolean;
        break;
    }
    case ExpressionNodeKind::LogicalAnd:
        require(node.operands[0], ValueKind::Boolean, "`and`");
        require(node.operands[1], ValueKind::Boolean, "`and`");
        result = ValueKind::Boolean;
        break;
    case ExpressionNodeKind::LogicalOr:
        require(node.operands[0], ValueKind::Boolean, "`or`");
        require(node.operands[1], ValueKind::Boolean, "`or`");
        result = ValueKind::Boolean;
        break;
    case ExpressionNodeKind::FunctionCall:
        result = kindOfFunctionCall(node);
        break;
    }
    tree.nodes[index].valueKind = result;
    return result;
}

VariableTyping ExpressionTypeChecker::typingOf(const ExpressionNode& variable) const
{
    const std::optional<VariableTyping> typing = lookup(variable.variableName);
    if (!typing) {
        fail(variable.sourceStart, std::format("unknown variable `{}`", variable.variableName));
    }
    return *typing;
}

std::optional<ValueKind> ExpressionTypeChecker::kindOfListAggregate(const ExpressionNode& call)
{
    const bool aggregates = call.function == ExpressionFunction::Count || call.function == ExpressionFunction::Sum
        || ((call.function == ExpressionFunction::Minimum || call.function == ExpressionFunction::Maximum) && call.operands.size() == 1);
    if (!aggregates) {
        return std::nullopt;
    }
    const std::string_view name = signatureOf(call.function).name;
    ExpressionNode& argument = tree.nodes[call.operands[0]];
    const bool namesList = argument.kind == ExpressionNodeKind::Variable && typingOf(argument).isList;
    if (!namesList) {
        if (call.function == ExpressionFunction::Count || call.function == ExpressionFunction::Sum) {
            fail(argument.sourceStart, std::format("{}() expects a list variable, declared with [] (a{{c[]}} or (?<c[]>...))", name));
        }
        return std::nullopt;
    }
    const ValueKind elementKind = typingOf(argument).elementKind;
    argument.valueKind = elementKind == ValueKind::Text ? ValueKind::TextList : ValueKind::IntegerList;
    if (call.function != ExpressionFunction::Count && elementKind != ValueKind::Integer) {
        fail(argument.sourceStart, std::format("{}() expects a list of integers", name));
    }
    return ValueKind::Integer;
}

ValueKind ExpressionTypeChecker::kindOfFunctionCall(const ExpressionNode& call)
{
    if (const std::optional<ValueKind> aggregate = kindOfListAggregate(call)) {
        return *aggregate;
    }
    const std::string context = std::format("the function {}()", signatureOf(call.function).name);
    const auto requireAll = [&](ValueKind expected) {
        for (ExpressionNodeIndex argument : call.operands) {
            require(argument, expected, context);
        }
    };
    switch (call.function) {
    case ExpressionFunction::Minimum:
    case ExpressionFunction::Maximum:
    case ExpressionFunction::Absolute:
    case ExpressionFunction::GreatestCommonDivisor:
        requireAll(ValueKind::Integer);
        return ValueKind::Integer;
    case ExpressionFunction::IsPrime:
        requireAll(ValueKind::Integer);
        return ValueKind::Boolean;
    case ExpressionFunction::Length:
    case ExpressionFunction::ToInteger:
        requireAll(ValueKind::Text);
        return ValueKind::Integer;
    case ExpressionFunction::Upper:
    case ExpressionFunction::Lower:
    case ExpressionFunction::Reverse:
        requireAll(ValueKind::Text);
        return ValueKind::Text;
    case ExpressionFunction::ToText:
    case ExpressionFunction::ToHexadecimalText:
        requireAll(ValueKind::Integer);
        return ValueKind::Text;
    case ExpressionFunction::Substring:
        require(call.operands[0], ValueKind::Text, context);
        require(call.operands[1], ValueKind::Integer, context);
        require(call.operands[2], ValueKind::Integer, context);
        return ValueKind::Text;
    case ExpressionFunction::Contains:
    case ExpressionFunction::StartsWith:
    case ExpressionFunction::EndsWith:
        requireAll(ValueKind::Text);
        return ValueKind::Boolean;
    case ExpressionFunction::Count:
    case ExpressionFunction::Sum:
        break;
    }
    return ValueKind::Unknown;
}

void ExpressionTypeChecker::require(ExpressionNodeIndex operand, ValueKind expected, std::string_view context)
{
    if (kindOf(operand) != expected) {
        failRequirement(operand, expected, context);
    }
}

void ExpressionTypeChecker::failRequirement(ExpressionNodeIndex operand, ValueKind expected, std::string_view context) const
{
    fail(tree.nodes[operand].sourceStart, std::format("{} expects {}", context, describeKind(expected)));
}

void ExpressionTypeChecker::failAt(std::size_t at, std::string_view message) const
{
    fail(at, std::string(message));
}

void ExpressionTypeChecker::failNotAList(const ExpressionNode& node) const
{
    fail(node.sourceStart, std::format("`{0}` is not a list: declare it with [] (a{{{0}[]}} or (?<{0}[]>...)) to index it", node.variableName));
}

void ExpressionTypeChecker::failMisplacedListDeclaration(const ExpressionNode& node) const
{
    fail(node.sourceStart, std::format("`{0}[]` declares a list: write it alone in a quantifier {{{0}[]}} or in a group name (?<{0}[]>...)", node.variableName));
}

void ExpressionTypeChecker::failMismatchedEquality(ExpressionNodeIndex rightOperand, ValueKind leftKind) const
{
    fail(tree.nodes[rightOperand].sourceStart, std::format("an equality comparison expects {} on both sides", describeKind(leftKind)));
}

void ExpressionTypeChecker::fail(std::size_t at, std::string message) const
{
    throw TypeFailure{CompileError(tree.source, at, std::move(message))};
}

}
