#include "Algex/CompiledExpression.hpp"

#include "Algex/TextOffsets.hpp"
#include "Algex/Unicode.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <type_traits>

namespace Algex {

namespace {

class TextScratch {
public:
    void prepare(std::size_t neededBuffers)
    {
        if (buffers.size() < neededBuffers) {
            buffers.resize(neededBuffers);
        }
        used = 0;
    }

    std::string& next()
    {
        std::string& buffer = buffers[used++];
        buffer.clear();
        return buffer;
    }

private:
    std::vector<std::string> buffers;
    std::size_t used = 0;
};

thread_local TextScratch textScratch;

template <typename Element>
const Element* elementAt(const std::vector<Element>& list, Integer index)
{
    const auto size = static_cast<Integer>(list.size());
    const Integer position = index < 0 ? size + index : index;
    if (position < 0 || position >= size) {
        return nullptr;
    }
    return &list[static_cast<std::size_t>(position)];
}

bool load(const BigInteger& stored, Integer& target)
{
    if (!stored.fitsInteger()) {
        return false;
    }
    target = stored.integer();
    return true;
}

bool load(const BigInteger& stored, BigInteger& target)
{
    target = stored;
    return true;
}

bool isZero(Integer value)
{
    return value == 0;
}

bool isZero(const BigInteger& value)
{
    return value.isZero();
}

bool isNegative(Integer value)
{
    return value < 0;
}

bool isNegative(const BigInteger& value)
{
    return value.isNegative();
}

Integer saturated(Integer value)
{
    return value;
}

Integer saturated(const BigInteger& value)
{
    return value.saturatedInteger();
}

constexpr EvaluationStatus needsWideIntegers = EvaluationStatus::Overflow;

bool fitsTextLimit(std::size_t length)
{
    return length <= maximumTextLength;
}

bool compareTexts(ExpressionNodeKind comparison, std::string_view left, std::string_view right)
{
    const int order = left.compare(right);
    switch (comparison) {
    case ExpressionNodeKind::Equal:
        return order == 0;
    case ExpressionNodeKind::NotEqual:
        return order != 0;
    case ExpressionNodeKind::Less:
        return order < 0;
    case ExpressionNodeKind::LessOrEqual:
        return order <= 0;
    case ExpressionNodeKind::Greater:
        return order > 0;
    default:
        return order >= 0;
    }
}

}

struct CompiledExpression::Emitter {
    struct EmitFailure {
        CompileError error;
    };

    const ExpressionTree& tree;
    const VariableTable& variables;
    CompiledExpression& output;
    bool textInCodePoints = false;
    std::size_t currentDepth = 0;

    void append(Opcode opcode, std::uint32_t operand, Integer constant, int stackEffect, std::size_t sourcePosition)
    {
        output.steps.push_back(Step{opcode, operand, constant});
        output.usesText = output.usesText || opcode >= Opcode::PushText;
        if (producesScratchText(opcode)) {
            ++output.textProducingStepCount;
        }
        currentDepth = static_cast<std::size_t>(static_cast<long long>(currentDepth) + stackEffect);
        if (currentDepth > stackCapacity) {
            failAt(sourcePosition, "expression nested too deeply");
        }
    }

    [[noreturn, gnu::noinline, gnu::cold]] void failAt(std::size_t sourcePosition, std::string message) const
    {
        throw EmitFailure{CompileError(tree.source, sourcePosition, std::move(message))};
    }

    [[noreturn, gnu::noinline, gnu::cold]] void failListDeclarationUsedAsValue(const ExpressionNode& node) const
    {
        failAt(node.sourceStart, std::format("`{}[]` is a list declaration, not a value", node.variableName));
    }

    static bool producesScratchText(Opcode opcode)
    {
        switch (opcode) {
        case Opcode::Concatenate:
        case Opcode::RepeatText:
        case Opcode::Upper:
        case Opcode::Lower:
        case Opcode::Reverse:
        case Opcode::UnicodeUpper:
        case Opcode::UnicodeLower:
        case Opcode::CodePointReverse:
        case Opcode::ToText:
        case Opcode::ToHexadecimalText:
            return true;
        default:
            return false;
        }
    }

    bool isText(ExpressionNodeIndex index) const
    {
        return tree.node(index).valueKind == ValueKind::Text;
    }

    static Opcode integerBinaryOpcodeFor(ExpressionNodeKind kind)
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

    static Opcode codePointVariantOf(Opcode opcode)
    {
        switch (opcode) {
        case Opcode::Length:
            return Opcode::CodePointLength;
        case Opcode::Upper:
            return Opcode::UnicodeUpper;
        case Opcode::Lower:
            return Opcode::UnicodeLower;
        case Opcode::Reverse:
            return Opcode::CodePointReverse;
        case Opcode::Substring:
            return Opcode::CodePointSubstring;
        default:
            return opcode;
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
        case ExpressionFunction::Length:
            return Opcode::Length;
        case ExpressionFunction::Upper:
            return Opcode::Upper;
        case ExpressionFunction::Lower:
            return Opcode::Lower;
        case ExpressionFunction::Reverse:
            return Opcode::Reverse;
        case ExpressionFunction::ToInteger:
            return Opcode::ToInteger;
        case ExpressionFunction::ToText:
            return Opcode::ToText;
        case ExpressionFunction::ToHexadecimalText:
            return Opcode::ToHexadecimalText;
        case ExpressionFunction::Substring:
            return Opcode::Substring;
        case ExpressionFunction::Contains:
            return Opcode::Contains;
        case ExpressionFunction::StartsWith:
            return Opcode::StartsWith;
        case ExpressionFunction::EndsWith:
            return Opcode::EndsWith;
        case ExpressionFunction::Count:
            return Opcode::ListCount;
        case ExpressionFunction::Sum:
            return Opcode::ListSum;
        }
        return Opcode::IsPrime;
    }

    [[gnu::noinline]] VariableIndex variableOf(const ExpressionNode& node) const
    {
        const auto variable = variables.find(node.variableName);
        if (!variable || *variable >= maximumVariableCount) {
            failAt(node.sourceStart, std::format("unknown variable `{}`", node.variableName));
        }
        return *variable;
    }

    [[gnu::noinline]] bool emitListAggregate(const ExpressionNode& call)
    {
        if (call.operands.size() != 1) {
            return false;
        }
        const ExpressionNode& argument = tree.node(call.operands[0]);
        if (argument.valueKind != ValueKind::IntegerList && argument.valueKind != ValueKind::TextList) {
            return false;
        }
        const VariableIndex list = variableOf(argument);
        output.listDependencyMask |= maskOf(list);
        Opcode aggregate = Opcode::ListCount;
        if (call.function == ExpressionFunction::Sum) {
            aggregate = Opcode::ListSum;
        } else if (call.function == ExpressionFunction::Minimum) {
            aggregate = Opcode::ListMinimum;
        } else if (call.function == ExpressionFunction::Maximum) {
            aggregate = Opcode::ListMaximum;
        }
        const Integer countsTexts = argument.valueKind == ValueKind::TextList ? 1 : 0;
        append(aggregate, list, countsTexts, +1, call.sourceStart);
        return true;
    }

    void emit(ExpressionNodeIndex index)
    {
        const ExpressionNode& node = tree.node(index);
        switch (node.kind) {
        case ExpressionNodeKind::IntegerLiteral:
        case ExpressionNodeKind::BooleanLiteral:
            if (!node.literal.fitsInteger()) {
                output.wideConstants.push_back(node.literal);
                append(Opcode::PushWideConstant, static_cast<std::uint32_t>(output.wideConstants.size() - 1), 0, +1, node.sourceStart);
                return;
            }
            append(Opcode::PushConstant, 0, node.literal.integer(), +1, node.sourceStart);
            return;
        case ExpressionNodeKind::TextLiteral:
            output.textConstants.push_back(node.textLiteral);
            append(Opcode::PushText, static_cast<std::uint32_t>(output.textConstants.size() - 1), 0, +1, node.sourceStart);
            return;
        case ExpressionNodeKind::Variable: {
            const VariableIndex variable = variableOf(node);
            const bool holdsText = variables.holdsText(variable);
            if (variables.isList(variable)) {
                output.listDependencyMask |= maskOf(variable);
                append(holdsText ? Opcode::PushLastTextElement : Opcode::PushLastElement, variable, 0, +1, node.sourceStart);
                return;
            }
            output.dependencyMask |= maskOf(variable);
            append(holdsText ? Opcode::PushTextVariable : Opcode::PushVariable, variable, 0, +1, node.sourceStart);
            return;
        }
        case ExpressionNodeKind::ListElement: {
            const VariableIndex list = variableOf(node);
            output.listDependencyMask |= maskOf(list);
            emit(node.operands[0]);
            append(variables.holdsText(list) ? Opcode::TextListElementAt : Opcode::ListElementAt, list, 0, 0, node.sourceStart);
            return;
        }
        case ExpressionNodeKind::ListDeclaration:
            failListDeclarationUsedAsValue(node);
        case ExpressionNodeKind::Negation:
            emit(node.operands[0]);
            append(Opcode::Negate, 0, 0, 0, node.sourceStart);
            return;
        case ExpressionNodeKind::UnaryPlus:
            emit(node.operands[0]);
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
            if (emitListAggregate(node)) {
                return;
            }
            for (ExpressionNodeIndex argument : node.operands) {
                emit(argument);
            }
            const auto argumentCount = static_cast<int>(node.operands.size());
            append(textInCodePoints ? codePointVariantOf(functionOpcodeFor(node.function)) : functionOpcodeFor(node.function), static_cast<std::uint32_t>(argumentCount), 0, 1 - argumentCount,
                node.sourceStart);
            return;
        }
        default:
            emitBinary(node);
            return;
        }
    }

    void emitBinary(const ExpressionNode& node)
    {
        const ExpressionNodeIndex left = node.operands[0];
        const ExpressionNodeIndex right = node.operands[1];
        emit(left);
        emit(right);
        const bool leftIsText = isText(left);
        const bool rightIsText = isText(right);
        if (node.kind == ExpressionNodeKind::Addition && leftIsText) {
            append(Opcode::Concatenate, 0, 0, -1, node.sourceStart);
            return;
        }
        if (node.kind == ExpressionNodeKind::Multiplication && (leftIsText || rightIsText)) {
            append(Opcode::RepeatText, rightIsText ? 1 : 0, 0, -1, node.sourceStart);
            return;
        }
        if (leftIsText) {
            append(Opcode::CompareTexts, static_cast<std::uint32_t>(node.kind), 0, -1, node.sourceStart);
            return;
        }
        append(integerBinaryOpcodeFor(node.kind), 0, 0, -1, node.sourceStart);
    }
};

std::expected<CompiledExpression, CompileError> CompiledExpression::compile(const ExpressionTree& tree, ExpressionNodeIndex root, const VariableTable& variables, bool textInCodePoints)
{
    CompiledExpression compiled;
    Emitter emitter{tree, variables, compiled, textInCodePoints};
    try {
        emitter.emit(root);
    } catch (const Emitter::EmitFailure& failure) {
        return std::unexpected(failure.error);
    }
    const ValueKind rootKind = tree.node(root).valueKind;
    compiled.result = rootKind == ValueKind::Unknown ? ValueKind::Integer : rootKind;
    return compiled;
}

EvaluationResult CompiledExpression::evaluate(VariableValues values) const
{
    EvaluationResult result;
    if (!usesText) {
        Integer narrowOutcome = 0;
        result.status = execute(values, narrowOutcome);
        if (result.status != needsWideIntegers) {
            if (result.isValid()) {
                result.value = narrowOutcome;
            }
            return result;
        }
        BigInteger wideOutcome;
        result.status = execute(values, wideOutcome);
        if (result.isValid()) {
            result.value = std::move(wideOutcome);
        }
        return result;
    }
    TextAwareValue<Integer> narrowOutcome;
    result.status = execute(values, narrowOutcome);
    if (result.status != needsWideIntegers) {
        if (result.isValid()) {
            result.value = narrowOutcome.integer;
        }
        return result;
    }
    TextAwareValue<BigInteger> wideOutcome;
    result.status = execute(values, wideOutcome);
    if (result.isValid()) {
        result.value = std::move(wideOutcome.integer);
    }
    return result;
}

EvaluationStatus CompiledExpression::evaluateText(VariableValues values, std::string& text) const
{
    text.clear();
    if (result != ValueKind::Text) {
        const EvaluationResult evaluated = evaluate(values);
        if (evaluated.isValid()) {
            Arithmetic::appendDecimal(evaluated.value, text);
        }
        return evaluated.status;
    }
    TextAwareValue<Integer> narrowOutcome;
    EvaluationStatus status = execute(values, narrowOutcome);
    if (status == needsWideIntegers) {
        TextAwareValue<BigInteger> wideOutcome;
        status = execute(values, wideOutcome);
        if (status == EvaluationStatus::Valid) {
            text.assign(wideOutcome.text);
        }
        return status;
    }
    if (status == EvaluationStatus::Valid) {
        text.assign(narrowOutcome.text);
    }
    return status;
}

template <typename StackValue>
EvaluationStatus CompiledExpression::execute(VariableValues values, StackValue& outcome) const
{
    constexpr bool textAware = std::is_same_v<StackValue, TextAwareValue<Integer>> || std::is_same_v<StackValue, TextAwareValue<BigInteger>>;
    using Number = std::conditional_t<std::is_same_v<StackValue, Integer> || std::is_same_v<StackValue, TextAwareValue<Integer>>, Integer, BigInteger>;
    constexpr bool narrow = std::is_same_v<Number, Integer>;
    const auto integerOf = [](StackValue& value) -> Number& {
        if constexpr (textAware) {
            return value.integer;
        } else {
            return value;
        }
    };
    if constexpr (textAware) {
        textScratch.prepare(textProducingStepCount);
    }
    std::array<StackValue, stackCapacity> stack{};
    std::size_t top = 0;
    const std::size_t stepCount = steps.size();
    for (std::size_t index = 0; index < stepCount; ++index) {
        const Step& step = steps[index];
        EvaluationStatus status = EvaluationStatus::Valid;
        switch (step.opcode) {
        case Opcode::PushConstant:
            integerOf(stack[top++]) = step.constant;
            break;
        case Opcode::PushWideConstant:
            if constexpr (narrow) {
                return needsWideIntegers;
            } else {
                integerOf(stack[top++]) = wideConstants[step.operand];
            }
            break;
        case Opcode::PushVariable:
            if (!load(values.integers[step.operand], integerOf(stack[top++]))) {
                return needsWideIntegers;
            }
            break;
        case Opcode::Negate:
            status = Arithmetic::negate(integerOf(stack[top - 1]), integerOf(stack[top - 1]));
            break;
        case Opcode::Not:
            integerOf(stack[top - 1]) = isZero(integerOf(stack[top - 1])) ? 1 : 0;
            break;
        case Opcode::Add:
            --top;
            status = Arithmetic::add(integerOf(stack[top - 1]), integerOf(stack[top]), integerOf(stack[top - 1]));
            break;
        case Opcode::Subtract:
            --top;
            status = Arithmetic::subtract(integerOf(stack[top - 1]), integerOf(stack[top]), integerOf(stack[top - 1]));
            break;
        case Opcode::Multiply:
            --top;
            status = Arithmetic::multiply(integerOf(stack[top - 1]), integerOf(stack[top]), integerOf(stack[top - 1]));
            break;
        case Opcode::Divide:
            --top;
            status = Arithmetic::floorDivide(integerOf(stack[top - 1]), integerOf(stack[top]), integerOf(stack[top - 1]));
            break;
        case Opcode::Modulo:
            --top;
            status = Arithmetic::floorModulo(integerOf(stack[top - 1]), integerOf(stack[top]), integerOf(stack[top - 1]));
            break;
        case Opcode::Power:
            --top;
            status = Arithmetic::power(integerOf(stack[top - 1]), integerOf(stack[top]), integerOf(stack[top - 1]));
            break;
        case Opcode::Equal:
            --top;
            integerOf(stack[top - 1]) = static_cast<Integer>(integerOf(stack[top - 1]) == integerOf(stack[top]));
            break;
        case Opcode::NotEqual:
            --top;
            integerOf(stack[top - 1]) = static_cast<Integer>(integerOf(stack[top - 1]) != integerOf(stack[top]));
            break;
        case Opcode::Less:
            --top;
            integerOf(stack[top - 1]) = static_cast<Integer>(integerOf(stack[top - 1]) < integerOf(stack[top]));
            break;
        case Opcode::LessOrEqual:
            --top;
            integerOf(stack[top - 1]) = static_cast<Integer>(integerOf(stack[top - 1]) <= integerOf(stack[top]));
            break;
        case Opcode::Greater:
            --top;
            integerOf(stack[top - 1]) = static_cast<Integer>(integerOf(stack[top - 1]) > integerOf(stack[top]));
            break;
        case Opcode::GreaterOrEqual:
            --top;
            integerOf(stack[top - 1]) = static_cast<Integer>(integerOf(stack[top - 1]) >= integerOf(stack[top]));
            break;
        case Opcode::JumpIfFalseOrPop:
            if (isZero(integerOf(stack[top - 1]))) {
                index = step.operand - 1;
            } else {
                --top;
            }
            break;
        case Opcode::JumpIfTrueOrPop:
            if (!isZero(integerOf(stack[top - 1]))) {
                index = step.operand - 1;
            } else {
                --top;
            }
            break;
        case Opcode::Minimum:
        case Opcode::Maximum: {
            top -= step.operand;
            std::size_t chosen = top;
            for (std::size_t argument = 1; argument < step.operand; ++argument) {
                const Number& candidate = integerOf(stack[top + argument]);
                if (step.opcode == Opcode::Minimum ? candidate < integerOf(stack[chosen]) : integerOf(stack[chosen]) < candidate) {
                    chosen = top + argument;
                }
            }
            if (chosen != top) {
                integerOf(stack[top]) = std::move(integerOf(stack[chosen]));
            }
            ++top;
            break;
        }
        case Opcode::Absolute:
            status = Arithmetic::absolute(integerOf(stack[top - 1]), integerOf(stack[top - 1]));
            break;
        case Opcode::GreatestCommonDivisor: {
            top -= step.operand;
            for (std::size_t argument = 1; argument < step.operand && status == EvaluationStatus::Valid; ++argument) {
                status = Arithmetic::greatestCommonDivisor(integerOf(stack[top]), integerOf(stack[top + argument]), integerOf(stack[top]));
            }
            ++top;
            break;
        }
        case Opcode::IsPrime:
            status = Arithmetic::testPrimality(integerOf(stack[top - 1]), integerOf(stack[top - 1]));
            break;
        case Opcode::PushLastElement: {
            const std::vector<BigInteger>& list = values.integerLists[step.operand];
            if (list.empty()) {
                return EvaluationStatus::EmptyList;
            }
            if (!load(list.back(), integerOf(stack[top++]))) {
                return needsWideIntegers;
            }
            break;
        }
        case Opcode::ListElementAt: {
            const BigInteger* element = elementAt(values.integerLists[step.operand], saturated(integerOf(stack[top - 1])));
            if (element == nullptr) {
                return EvaluationStatus::IndexOutOfRange;
            }
            if (!load(*element, integerOf(stack[top - 1]))) {
                return needsWideIntegers;
            }
            break;
        }
        case Opcode::ListCount: {
            const std::size_t size = step.constant != 0 ? values.textLists[step.operand].size() : values.integerLists[step.operand].size();
            integerOf(stack[top++]) = static_cast<Integer>(size);
            break;
        }
        case Opcode::ListSum: {
            Number& total = integerOf(stack[top++]);
            total = 0;
            for (const BigInteger& element : values.integerLists[step.operand]) {
                if constexpr (narrow) {
                    if (!element.fitsInteger() || !Arithmetic::addWithoutOverflow(total, element.integer(), total)) {
                        return needsWideIntegers;
                    }
                } else if (const EvaluationStatus added = Arithmetic::add(total, element, total); added != EvaluationStatus::Valid) {
                    return added;
                }
            }
            break;
        }
        case Opcode::ListMinimum:
        case Opcode::ListMaximum: {
            const std::vector<BigInteger>& list = values.integerLists[step.operand];
            if (list.empty()) {
                return EvaluationStatus::EmptyList;
            }
            const BigInteger& extreme = step.opcode == Opcode::ListMinimum ? *std::ranges::min_element(list) : *std::ranges::max_element(list);
            if (!load(extreme, integerOf(stack[top++]))) {
                return needsWideIntegers;
            }
            break;
        }
        default:
            if constexpr (textAware) {
                status = executeTextStep(step, stack.data(), top, values);
            }
            break;
        }
        if (status != EvaluationStatus::Valid) {
            return status;
        }
    }
    outcome = std::move(stack[0]);
    return EvaluationStatus::Valid;
}

template <typename Number>
EvaluationStatus CompiledExpression::executeTextStep(const Step& step, TextAwareValue<Number>* stack, std::size_t& top, VariableValues values) const
{
    const auto pushText = [&](std::string_view text) {
        stack[top].integer = 0;
        stack[top].text = text;
        ++top;
    };
    switch (step.opcode) {
    case Opcode::PushText:
        pushText(textConstants[step.operand]);
        return EvaluationStatus::Valid;
    case Opcode::PushTextVariable:
        pushText(values.texts[step.operand]);
        return EvaluationStatus::Valid;
    case Opcode::PushLastTextElement: {
        const std::vector<std::string_view>& list = values.textLists[step.operand];
        if (list.empty()) {
            return EvaluationStatus::EmptyList;
        }
        pushText(list.back());
        return EvaluationStatus::Valid;
    }
    case Opcode::TextListElementAt: {
        const std::string_view* element = elementAt(values.textLists[step.operand], saturated(stack[top - 1].integer));
        if (element == nullptr) {
            return EvaluationStatus::IndexOutOfRange;
        }
        stack[top - 1].text = *element;
        return EvaluationStatus::Valid;
    }
    case Opcode::Concatenate: {
        --top;
        const std::string_view left = stack[top - 1].text;
        const std::string_view right = stack[top].text;
        if (!fitsTextLimit(left.size() + right.size())) {
            return EvaluationStatus::TextTooLong;
        }
        std::string& joined = textScratch.next();
        joined.reserve(left.size() + right.size());
        joined.append(left).append(right);
        stack[top - 1].text = joined;
        return EvaluationStatus::Valid;
    }
    case Opcode::RepeatText: {
        --top;
        const bool integerFirst = step.operand == 1;
        const std::string_view unit = integerFirst ? stack[top].text : stack[top - 1].text;
        const Number& times = integerFirst ? stack[top - 1].integer : stack[top].integer;
        if (isNegative(times)) {
            return EvaluationStatus::NegativeRepetition;
        }
        std::string& repeated = textScratch.next();
        if (!unit.empty()) {
            const Integer copies = saturated(times);
            std::size_t totalLength = 0;
            if (__builtin_mul_overflow(unit.size(), static_cast<std::uint64_t>(copies), &totalLength) || !fitsTextLimit(totalLength)) {
                return EvaluationStatus::TextTooLong;
            }
            repeated.reserve(totalLength);
            for (Integer copy = 0; copy < copies; ++copy) {
                repeated.append(unit);
            }
        }
        stack[top - 1].text = repeated;
        return EvaluationStatus::Valid;
    }
    case Opcode::CompareTexts:
        --top;
        stack[top - 1].integer = compareTexts(static_cast<ExpressionNodeKind>(step.operand), stack[top - 1].text, stack[top].text) ? 1 : 0;
        return EvaluationStatus::Valid;
    case Opcode::Length:
        stack[top - 1].integer = static_cast<Integer>(stack[top - 1].text.size());
        return EvaluationStatus::Valid;
    case Opcode::Upper:
    case Opcode::Lower: {
        std::string& converted = textScratch.next();
        converted.assign(stack[top - 1].text);
        for (char& character : converted) {
            const auto byte = static_cast<unsigned char>(character);
            if (step.opcode == Opcode::Lower) {
                character = static_cast<char>(toLowerAscii(byte));
            } else if (byte >= 'a' && byte <= 'z') {
                character = static_cast<char>(byte - ('a' - 'A'));
            }
        }
        stack[top - 1].text = converted;
        return EvaluationStatus::Valid;
    }
    case Opcode::Reverse: {
        std::string& reversed = textScratch.next();
        reversed.assign(stack[top - 1].text.rbegin(), stack[top - 1].text.rend());
        stack[top - 1].text = reversed;
        return EvaluationStatus::Valid;
    }
    case Opcode::CodePointLength:
        stack[top - 1].integer = static_cast<Integer>(countCharacters(stack[top - 1].text));
        return EvaluationStatus::Valid;
    case Opcode::UnicodeUpper:
    case Opcode::UnicodeLower: {
        std::string& converted = textScratch.next();
        appendWithSimpleCase(stack[top - 1].text, step.opcode == Opcode::UnicodeUpper, converted);
        if (!fitsTextLimit(converted.size())) {
            return EvaluationStatus::TextTooLong;
        }
        stack[top - 1].text = converted;
        return EvaluationStatus::Valid;
    }
    case Opcode::CodePointReverse: {
        std::string& reversed = textScratch.next();
        appendCodePointsReversed(stack[top - 1].text, reversed);
        stack[top - 1].text = reversed;
        return EvaluationStatus::Valid;
    }
    case Opcode::CodePointSubstring:
        top -= 2;
        stack[top - 1].text = codePointSubstring(stack[top - 1].text, saturated(stack[top].integer), saturated(stack[top + 1].integer));
        return EvaluationStatus::Valid;
    case Opcode::ToInteger:
        return Arithmetic::parseDecimal(stack[top - 1].text, true, stack[top - 1].integer);
    case Opcode::ToText:
    case Opcode::ToHexadecimalText: {
        std::string& rendered = textScratch.next();
        if (step.opcode == Opcode::ToText) {
            Arithmetic::appendDecimal(stack[top - 1].integer, rendered);
        } else {
            Arithmetic::appendHexadecimal(stack[top - 1].integer, rendered);
        }
        stack[top - 1].text = rendered;
        return EvaluationStatus::Valid;
    }
    case Opcode::Substring: {
        top -= 2;
        const std::string_view whole = stack[top - 1].text;
        const auto size = static_cast<Integer>(whole.size());
        const Integer first = std::clamp(saturated(stack[top].integer), Integer{0}, size);
        const Integer length = std::clamp(saturated(stack[top + 1].integer), Integer{0}, size - first);
        stack[top - 1].text = whole.substr(static_cast<std::size_t>(first), static_cast<std::size_t>(length));
        return EvaluationStatus::Valid;
    }
    case Opcode::Contains:
    case Opcode::StartsWith:
    case Opcode::EndsWith: {
        --top;
        const std::string_view haystack = stack[top - 1].text;
        const std::string_view needle = stack[top].text;
        bool holds = false;
        if (step.opcode == Opcode::Contains) {
            holds = haystack.contains(needle);
        } else if (step.opcode == Opcode::StartsWith) {
            holds = haystack.starts_with(needle);
        } else {
            holds = haystack.ends_with(needle);
        }
        stack[top - 1].integer = holds ? 1 : 0;
        return EvaluationStatus::Valid;
    }
    default:
        return EvaluationStatus::Valid;
    }
}

}
