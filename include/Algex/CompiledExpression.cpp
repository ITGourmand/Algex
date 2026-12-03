#include "Algex/CompiledExpression.hpp"

#include <algorithm>
#include <array>
#include <format>

namespace Algex {

struct CompiledExpression::Emitter {
    struct EmitFailure {
        CompileError error;
    };

    const ExpressionTree& tree;
    const VariableTable& variables;
    CompiledExpression& output;
    std::size_t currentDepth = 0;

    void append(Opcode opcode, std::uint32_t operand, Integer constant, int stackEffect, std::size_t sourcePosition)
    {
        output.steps.push_back(Step{opcode, operand, constant});
        currentDepth = static_cast<std::size_t>(static_cast<long long>(currentDepth) + stackEffect);
        if (currentDepth > stackCapacity) {
            throw EmitFailure{CompileError(tree.source, sourcePosition, "expression nested too deeply")};
        }
    }

    static Opcode binaryOpcodeFor(ExpressionNodeKind kind)
    {
        switch (kind) {
        case ExpressionNodeKind::Addition:
            return Opcode::Add;
        case ExpressionNodeKind::Subtraction:
            return Opcode::Subtract;
        case ExpressionNodeKind::Multiplication:
            return Opcode::Multiply;
        case ExpressionNodeKind::Division:
            return Opcode::Divide;
        case ExpressionNodeKind::Modulo:
            return Opcode::Modulo;
        case ExpressionNodeKind::Power:
            return Opcode::Power;
        case ExpressionNodeKind::Equal:
            return Opcode::Equal;
        case ExpressionNodeKind::NotEqual:
            return Opcode::NotEqual;
        case ExpressionNodeKind::Less:
            return Opcode::Less;
        case ExpressionNodeKind::LessOrEqual:
            return Opcode::LessOrEqual;
        case ExpressionNodeKind::Greater:
            return Opcode::Greater;
        default:
            return Opcode::GreaterOrEqual;
        }
    }

    static Opcode functionOpcodeFor(ExpressionFunction function)
    {
        switch (function) {
        case ExpressionFunction::Minimum:
            return Opcode::Minimum;
        case ExpressionFunction::Maximum:
            return Opcode::Maximum;
        case ExpressionFunction::Absolute:
            return Opcode::Absolute;
        case ExpressionFunction::GreatestCommonDivisor:
            return Opcode::GreatestCommonDivisor;
        case ExpressionFunction::IsPrime:
            return Opcode::IsPrime;
        }
        return Opcode::IsPrime;
    }

    void emit(ExpressionNodeIndex index)
    {
        const ExpressionNode& node = tree.node(index);
        switch (node.kind) {
        case ExpressionNodeKind::IntegerLiteral:
        case ExpressionNodeKind::BooleanLiteral:
            append(Opcode::PushConstant, 0, node.literal, +1, node.sourceStart);
            return;
        case ExpressionNodeKind::Variable: {
            const auto variable = variables.find(node.variableName);
            if (!variable || *variable >= maximumVariableCount) {
                throw EmitFailure{CompileError(tree.source, node.sourceStart, std::format("unknown variable `{}`", node.variableName))};
            }
            output.dependencyMask |= maskOf(*variable);
            append(Opcode::PushVariable, *variable, 0, +1, node.sourceStart);
            return;
        }
        case ExpressionNodeKind::Negation:
            emit(node.operands[0]);
            append(Opcode::Negate, 0, 0, 0, node.sourceStart);
            return;
        case ExpressionNodeKind::LogicalNot:
            emit(node.operands[0]);
            append(Opcode::Not, 0, 0, 0, node.sourceStart);
            return;
        case ExpressionNodeKind::LogicalAnd:
        case ExpressionNodeKind::LogicalOr: {
            emit(node.operands[0]);
            const std::size_t jumpStep = output.steps.size();
            const Opcode jump = node.kind == ExpressionNodeKind::LogicalAnd ? Opcode::JumpIfFalseOrPop : Opcode::JumpIfTrueOrPop;
            append(jump, 0, 0, -1, node.sourceStart);
            emit(node.operands[1]);
            output.steps[jumpStep].operand = static_cast<std::uint32_t>(output.steps.size());
            return;
        }
        case ExpressionNodeKind::FunctionCall: {
            for (ExpressionNodeIndex argument : node.operands) {
                emit(argument);
            }
            const auto argumentCount = static_cast<int>(node.operands.size());
            append(functionOpcodeFor(node.function), static_cast<std::uint32_t>(argumentCount), 0, 1 - argumentCount, node.sourceStart);
            return;
        }
        default:
            emit(node.operands[0]);
            emit(node.operands[1]);
            append(binaryOpcodeFor(node.kind), 0, 0, -1, node.sourceStart);
            return;
        }
    }
};

std::expected<CompiledExpression, CompileError> CompiledExpression::compile(const ExpressionTree& tree, ExpressionNodeIndex root, const VariableTable& variables)
{
    CompiledExpression compiled;
    Emitter emitter{tree, variables, compiled};
    try {
        emitter.emit(root);
    } catch (const Emitter::EmitFailure& failure) {
        return std::unexpected(failure.error);
    }
    return compiled;
}

EvaluationResult CompiledExpression::evaluate(const Integer* variableValues) const
{
    std::array<Integer, stackCapacity> stack{};
    std::size_t top = 0;
    const std::size_t stepCount = steps.size();
    for (std::size_t index = 0; index < stepCount; ++index) {
        const Step& step = steps[index];
        EvaluationStatus status = EvaluationStatus::Valid;
        switch (step.opcode) {
        case Opcode::PushConstant:
            stack[top++] = step.constant;
            break;
        case Opcode::PushVariable:
            stack[top++] = variableValues[step.operand];
            break;
        case Opcode::Negate:
            status = Arithmetic::negate(stack[top - 1], stack[top - 1]);
            break;
        case Opcode::Not:
            stack[top - 1] = stack[top - 1] == 0 ? 1 : 0;
            break;
        case Opcode::Add:
            --top;
            status = Arithmetic::addWithoutOverflow(stack[top - 1], stack[top], stack[top - 1]) ? EvaluationStatus::Valid : EvaluationStatus::Overflow;
            break;
        case Opcode::Subtract:
            --top;
            status = Arithmetic::subtractWithoutOverflow(stack[top - 1], stack[top], stack[top - 1]) ? EvaluationStatus::Valid : EvaluationStatus::Overflow;
            break;
        case Opcode::Multiply:
            --top;
            status = Arithmetic::multiplyWithoutOverflow(stack[top - 1], stack[top], stack[top - 1]) ? EvaluationStatus::Valid : EvaluationStatus::Overflow;
            break;
        case Opcode::Divide:
            --top;
            status = Arithmetic::floorDivide(stack[top - 1], stack[top], stack[top - 1]);
            break;
        case Opcode::Modulo:
            --top;
            status = Arithmetic::floorModulo(stack[top - 1], stack[top], stack[top - 1]);
            break;
        case Opcode::Power:
            --top;
            status = Arithmetic::power(stack[top - 1], stack[top], stack[top - 1]);
            break;
        case Opcode::Equal:
            --top;
            stack[top - 1] = stack[top - 1] == stack[top];
            break;
        case Opcode::NotEqual:
            --top;
            stack[top - 1] = stack[top - 1] != stack[top];
            break;
        case Opcode::Less:
            --top;
            stack[top - 1] = stack[top - 1] < stack[top];
            break;
        case Opcode::LessOrEqual:
            --top;
            stack[top - 1] = stack[top - 1] <= stack[top];
            break;
        case Opcode::Greater:
            --top;
            stack[top - 1] = stack[top - 1] > stack[top];
            break;
        case Opcode::GreaterOrEqual:
            --top;
            stack[top - 1] = stack[top - 1] >= stack[top];
            break;
        case Opcode::JumpIfFalseOrPop:
            if (stack[top - 1] == 0) {
                index = step.operand - 1;
            } else {
                --top;
            }
            break;
        case Opcode::JumpIfTrueOrPop:
            if (stack[top - 1] != 0) {
                index = step.operand - 1;
            } else {
                --top;
            }
            break;
        case Opcode::Minimum:
        case Opcode::Maximum: {
            top -= step.operand;
            Integer chosen = stack[top];
            for (std::size_t argument = 1; argument < step.operand; ++argument) {
                const Integer candidate = stack[top + argument];
                chosen = step.opcode == Opcode::Minimum ? std::min(chosen, candidate) : std::max(chosen, candidate);
            }
            stack[top++] = chosen;
            break;
        }
        case Opcode::Absolute:
            status = Arithmetic::absolute(stack[top - 1], stack[top - 1]);
            break;
        case Opcode::GreatestCommonDivisor: {
            top -= step.operand;
            Integer accumulated = stack[top];
            for (std::size_t argument = 1; argument < step.operand && status == EvaluationStatus::Valid; ++argument) {
                status = Arithmetic::greatestCommonDivisor(accumulated, stack[top + argument], accumulated);
            }
            stack[top++] = accumulated;
            break;
        }
        case Opcode::IsPrime:
            stack[top - 1] = Arithmetic::isPrime(stack[top - 1]) ? 1 : 0;
            break;
        }
        if (status != EvaluationStatus::Valid) {
            return EvaluationResult{status, 0};
        }
    }
    return EvaluationResult{EvaluationStatus::Valid, stack[0]};
}

}
