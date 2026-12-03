#pragma once

#include "Algex/Arithmetic.hpp"
#include "Algex/Base.hpp"
#include "Algex/CompileError.hpp"
#include "Algex/ExpressionSyntax.hpp"
#include "Algex/VariableTable.hpp"

#include <expected>
#include <vector>

namespace Algex {

class CompiledExpression {
public:
    static std::expected<CompiledExpression, CompileError> compile(const ExpressionTree& tree, ExpressionNodeIndex root, const VariableTable& variables);

    [[nodiscard]] EvaluationResult evaluate(const Integer* variableValues) const;
    [[nodiscard]] VariableMask dependencies() const { return dependencyMask; }

private:
    enum class Opcode : unsigned char {
        PushConstant,
        PushVariable,
        Negate,
        Not,
        Add,
        Subtract,
        Multiply,
        Divide,
        Modulo,
        Power,
        Equal,
        NotEqual,
        Less,
        LessOrEqual,
        Greater,
        GreaterOrEqual,
        JumpIfFalseOrPop,
        JumpIfTrueOrPop,
        Minimum,
        Maximum,
        Absolute,
        GreatestCommonDivisor,
        IsPrime,
    };

    struct Step {
        Opcode opcode;
        std::uint32_t operand;
        Integer constant;
    };

    static constexpr std::size_t stackCapacity = 32;

    struct Emitter;

    std::vector<Step> steps;
    VariableMask dependencyMask = 0;
};

}
