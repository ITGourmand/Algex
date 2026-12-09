#pragma once

#include "Algex/Arithmetic.hpp"
#include "Algex/Base.hpp"
#include "Algex/CompileError.hpp"
#include "Algex/ExpressionSyntax.hpp"
#include "Algex/VariableTable.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

struct VariableValues {
    const BigInteger* integers = nullptr;
    const std::string_view* texts = nullptr;
    const std::vector<BigInteger>* integerLists = nullptr;
    const std::vector<std::string_view>* textLists = nullptr;
};

class CompiledExpression {
public:
    static std::expected<CompiledExpression, CompileError> compile(const ExpressionTree& tree, ExpressionNodeIndex root, const VariableTable& variables, bool textInCodePoints = false);

    [[nodiscard]] EvaluationResult evaluate(VariableValues values) const;
    [[nodiscard]] EvaluationStatus evaluateText(VariableValues values, std::string& text) const;
    [[nodiscard]] VariableMask dependencies() const { return dependencyMask; }
    [[nodiscard]] VariableMask listDependencies() const { return listDependencyMask; }
    [[nodiscard]] ValueKind resultKind() const { return result; }

private:
    enum class Opcode : unsigned char {
        PushConstant,
        PushWideConstant,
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
        PushLastElement,
        ListElementAt,
        ListCount,
        ListSum,
        ListMinimum,
        ListMaximum,
        PushText,
        PushTextVariable,
        Concatenate,
        RepeatText,
        CompareTexts,
        Length,
        Upper,
        Lower,
        Reverse,
        ToInteger,
        ToText,
        ToHexadecimalText,
        Substring,
        Contains,
        StartsWith,
        EndsWith,
        PushLastTextElement,
        TextListElementAt,
        CodePointLength,
        UnicodeUpper,
        UnicodeLower,
        CodePointReverse,
        CodePointSubstring,
    };

    struct Step {
        Opcode opcode;
        std::uint32_t operand;
        Integer constant;
    };

    template <typename Number>
    struct TextAwareValue {
        Number integer{};
        std::string_view text;
    };

    static constexpr std::size_t stackCapacity = 32;

    struct Emitter;

    template <typename StackValue>
    EvaluationStatus execute(VariableValues values, StackValue& outcome) const;
    template <typename Number>
    EvaluationStatus executeTextStep(const Step& step, TextAwareValue<Number>* stack, std::size_t& top, VariableValues values) const;

    std::vector<Step> steps;
    std::vector<BigInteger> wideConstants;
    std::vector<std::string> textConstants;
    VariableMask dependencyMask = 0;
    VariableMask listDependencyMask = 0;
    ValueKind result = ValueKind::Integer;
    bool usesText = false;
    std::uint32_t textProducingStepCount = 0;
};

}
