#include "Algex/Program.hpp"

#include "Algex/ConstraintCatalog.hpp"
#include "Algex/VariableTable.hpp"

#include <algorithm>
#include <format>

namespace Algex {

namespace {

std::string_view describeMode(std::uint8_t mode)
{
    switch (mode) {
    case 0:
        return "greedy";
    case 1:
        return "lazy";
    default:
        return "possessive";
    }
}

std::string_view describeSubMatch(std::uint8_t kind)
{
    switch (static_cast<SubMatchKind>(kind)) {
    case SubMatchKind::PositiveLookAhead:
        return "(?=";
    case SubMatchKind::NegativeLookAhead:
        return "(?!";
    case SubMatchKind::PositiveLookBehind:
        return "(?<=";
    case SubMatchKind::NegativeLookBehind:
        return "(?<!";
    case SubMatchKind::Atomic:
        return "(?>";
    }
    return "?";
}

std::string describeCount(const Program& program, std::uint32_t countIndex, const VariableTable& variables)
{
    const CountSpecification& count = program.counts[countIndex];
    if (count.countVariable != noVariable) {
        return std::format("count={}", variables.nameOf(count.countVariable));
    }
    if (count.appendedList != noVariable) {
        return std::format("count -> {}[]", variables.nameOf(count.appendedList));
    }
    if (count.computedWhenReached) {
        return "count=computed when reached";
    }
    const std::string maximum = count.constantMaximum == unboundedCount ? "∞" : std::to_string(count.constantMaximum);
    return std::format("count=[{}, {}]", count.constantMinimum, maximum);
}

}

CountWindow Program::resolveVariableCountWindow(const CountSpecification& count, VariableMask boundVariables, VariableValues values) const
{
    CountWindow window{count.constantMinimum, count.constantMaximum};
    if (count.countVariable != noVariable && (boundVariables & maskOf(count.countVariable)) != 0) {
        const Integer value = values.integers[count.countVariable].saturatedInteger();
        window.minimum = std::max(window.minimum, value);
        window.maximum = std::min(window.maximum, value);
        return window;
    }
    const auto narrow = [&](const std::optional<std::uint32_t>& expressionIndex, bool isMinimum) {
        if (!expressionIndex || !window.isKnown()) {
            return;
        }
        const CompiledExpression& bound = boundExpressions[*expressionIndex];
        if ((bound.dependencies() & ~boundVariables) != 0) {
            if (count.computedWhenReached) {
                window.availability = CountAvailability::WaitsForVariables;
            }
            return;
        }
        const EvaluationResult evaluated = bound.evaluate(values);
        if (!evaluated.isValid()) {
            if (count.computedWhenReached) {
                window.availability = CountAvailability::NotComputable;
                window.status = evaluated.status;
            }
            return;
        }
        if (isMinimum) {
            window.minimum = std::max(window.minimum, evaluated.value.saturatedInteger());
        } else {
            window.maximum = std::min(window.maximum, evaluated.value.saturatedInteger());
        }
    };
    narrow(count.minimumExpression, true);
    narrow(count.maximumExpression, false);
    if (!window.isKnown()) {
        window.minimum = 1;
        window.maximum = 0;
    }
    return window;
}

bool Program::countWindowIsSettled(std::uint32_t countIndex, VariableMask boundVariables) const
{
    const CountSpecification& count = counts[countIndex];
    if (count.countVariable != noVariable) {
        return (boundVariables & maskOf(count.countVariable)) != 0;
    }
    const auto waitsForNoVariable = [&](const std::optional<std::uint32_t>& expressionIndex) {
        return !expressionIndex || (boundExpressions[*expressionIndex].dependencies() & ~boundVariables) == 0;
    };
    return waitsForNoVariable(count.minimumExpression) && waitsForNoVariable(count.maximumExpression);
}

std::string_view nameOf(Opcode opcode)
{
    switch (opcode) {
    case Opcode::MatchByte:
        return "MatchByte";
    case Opcode::MatchByteSet:
        return "MatchByteSet";
    case Opcode::MatchCodePointSet:
        return "MatchCodePointSet";
    case Opcode::MatchLiteral:
        return "MatchLiteral";
    case Opcode::MatchLiteralIgnoringCase:
        return "MatchLiteralIgnoringCase";
    case Opcode::AssertAnchor:
        return "AssertAnchor";
    case Opcode::SplitPreferNext:
        return "SplitPreferNext";
    case Opcode::SplitPreferTarget:
        return "SplitPreferTarget";
    case Opcode::Jump:
        return "Jump";
    case Opcode::SaveCapture:
        return "SaveCapture";
    case Opcode::BindCapture:
        return "BindCapture";
    case Opcode::AppendCapture:
        return "AppendCapture";
    case Opcode::PopList:
        return "PopList";
    case Opcode::CallSubroutine:
        return "CallSubroutine";
    case Opcode::ReturnIfCalled:
        return "ReturnIfCalled";
    case Opcode::BackReference:
        return "BackReference";
    case Opcode::MatchExpression:
        return "MatchExpression";
    case Opcode::RepeatByteSet:
        return "RepeatByteSet";
    case Opcode::RepeatCodePointSet:
        return "RepeatCodePointSet";
    case Opcode::RepeatLiteral:
        return "RepeatLiteral";
    case Opcode::LoopStart:
        return "LoopStart";
    case Opcode::LoopCheck:
        return "LoopCheck";
    case Opcode::LoopIterationBegin:
        return "LoopIterationBegin";
    case Opcode::LoopIterationEnd:
        return "LoopIterationEnd";
    case Opcode::LoopExit:
        return "LoopExit";
    case Opcode::ProgressMark:
        return "ProgressMark";
    case Opcode::ProgressCheck:
        return "ProgressCheck";
    case Opcode::ActivateConstraints:
        return "ActivateConstraints";
    case Opcode::SubMatchBegin:
        return "SubMatchBegin";
    case Opcode::SubMatchSucceed:
        return "SubMatchSucceed";
    case Opcode::Accept:
        return "Accept";
    }
    return "?";
}

std::string disassemble(const Program& program, const VariableTable& variables, const ConstraintCatalog& constraints)
{
    std::string listing;
    for (std::size_t pc = 0; pc < program.instructions.size(); ++pc) {
        const Instruction& instruction = program.instructions[pc];
        std::string details;
        switch (instruction.opcode) {
        case Opcode::MatchByte:
            details = std::format("'{}'", describeByte(static_cast<unsigned char>(instruction.operand)));
            break;
        case Opcode::MatchByteSet:
            details = program.byteSets[instruction.operand].describe();
            break;
        case Opcode::MatchCodePointSet:
            details = program.codePointMatchers[instruction.operand].members().describe();
            break;
        case Opcode::MatchLiteral:
        case Opcode::MatchLiteralIgnoringCase:
            details = quoteForDisplay(program.literals[instruction.operand]);
            break;
        case Opcode::AssertAnchor:
            details = std::format("anchor #{}", instruction.mode);
            break;
        case Opcode::SplitPreferNext:
        case Opcode::SplitPreferTarget:
        case Opcode::Jump:
            details = std::format("-> {:04}", instruction.target);
            break;
        case Opcode::SaveCapture:
            details = std::format("slot {}", instruction.operand);
            break;
        case Opcode::BindCapture:
            details = std::format("group {} -> {} ({})", instruction.operand, variables.nameOf(instruction.target), describeConversion(static_cast<CaptureConversion>(instruction.mode)));
            break;
        case Opcode::AppendCapture:
            details = std::format("group {} -> {}[] ({})", instruction.operand, variables.nameOf(instruction.target), describeConversion(static_cast<CaptureConversion>(instruction.mode)));
            break;
        case Opcode::PopList:
            details = std::format("{}[]", variables.nameOf(instruction.target));
            break;
        case Opcode::CallSubroutine:
            details = std::format("{} -> {:04}", instruction.operand == 0 ? std::string("whole pattern") : std::format("group {}", instruction.operand), instruction.target);
            break;
        case Opcode::ReturnIfCalled:
            details = instruction.operand == 0 ? std::string("whole pattern") : std::format("group {}", instruction.operand);
            break;
        case Opcode::BackReference:
            details = std::format("group {}", instruction.operand);
            break;
        case Opcode::MatchExpression:
            details = std::format("`{}`{}", program.valueExpressionTexts[instruction.operand], instruction.mode != 0 ? " (ignoring case)" : "");
            break;
        case Opcode::RepeatByteSet:
            details = std::format("{} {} {}", program.byteSets[instruction.operand].describe(), describeCount(program, instruction.countIndex, variables), describeMode(instruction.mode));
            break;
        case Opcode::RepeatCodePointSet:
            details = std::format("{} {} {}", program.codePointMatchers[instruction.operand].members().describe(), describeCount(program, instruction.countIndex, variables), describeMode(instruction.mode));
            break;
        case Opcode::RepeatLiteral:
            details = std::format("{} {} {}", quoteForDisplay(program.literals[instruction.operand]), describeCount(program, instruction.countIndex, variables), describeMode(instruction.mode));
            break;
        case Opcode::LoopStart:
            details = std::format("loop {}{}", instruction.operand, instruction.mode != 0 ? " (skips idle iterations)" : "");
            break;
        case Opcode::LoopIterationBegin:
            details = std::format("loop {}", instruction.operand);
            break;
        case Opcode::LoopCheck:
            details = std::format("loop {} {} {} exit -> {:04}", instruction.operand, describeCount(program, instruction.countIndex, variables), describeMode(instruction.mode), instruction.target);
            break;
        case Opcode::LoopIterationEnd:
            details = std::format("loop {} -> {:04}", instruction.operand, instruction.target);
            break;
        case Opcode::LoopExit:
            details = std::format("loop {} {}", instruction.operand, describeCount(program, instruction.countIndex, variables));
            break;
        case Opcode::ProgressMark:
        case Opcode::ProgressCheck:
            details = std::format("register {}", instruction.operand);
            break;
        case Opcode::ActivateConstraints:
            for (std::uint32_t offset = 0; offset < instruction.countIndex; ++offset) {
                details += std::format("{}`{}`", offset == 0 ? "" : ", ", constraints.at(program.activations[instruction.operand + offset]).description);
            }
            break;
        case Opcode::SubMatchBegin: {
            const auto kind = static_cast<SubMatchKind>(instruction.mode);
            if (kind == SubMatchKind::PositiveLookBehind || kind == SubMatchKind::NegativeLookBehind) {
                const LookBehindSpecification& lookBehind = program.lookBehinds[instruction.operand];
                details = std::format("{} back {}..{} continue -> {:04}", describeSubMatch(instruction.mode), lookBehind.minimumLength, lookBehind.maximumLength, instruction.target);
            } else {
                details = std::format("{} continue -> {:04}", describeSubMatch(instruction.mode), instruction.target);
            }
            break;
        }
        case Opcode::SubMatchSucceed:
        case Opcode::Accept:
            break;
        }
        const bool memoized = program.memoizationAllowed && program.memoSlots[pc] != noMemoSlot;
        listing += std::format("{:04}  {:<26}{}{}\n", pc, nameOf(instruction.opcode), details, memoized ? "  [memo]" : "");
    }
    return listing;
}

}
