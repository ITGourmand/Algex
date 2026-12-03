#pragma once

#include "Algex/Base.hpp"
#include "Algex/ByteSet.hpp"
#include "Algex/CompiledExpression.hpp"

#include <optional>
#include <string>
#include <vector>

namespace Algex {

enum class Opcode : unsigned char {
    MatchByte,
    MatchByteSet,
    MatchLiteral,
    MatchLiteralIgnoringCase,
    AssertAnchor,
    SplitPreferNext,
    SplitPreferTarget,
    Jump,
    SaveCapture,
    BackReference,
    RepeatByteSet,
    RepeatLiteral,
    LoopStart,
    LoopCheck,
    LoopIterationBegin,
    LoopIterationEnd,
    LoopExit,
    ProgressMark,
    ProgressCheck,
    ActivateConstraints,
    SubMatchBegin,
    SubMatchSucceed,
    Accept,
};

enum class SubMatchKind : unsigned char {
    PositiveLookAhead,
    NegativeLookAhead,
    PositiveLookBehind,
    NegativeLookBehind,
    Atomic,
};

struct Instruction {
    Opcode opcode = Opcode::Accept;
    std::uint8_t mode = 0;
    std::uint32_t operand = 0;
    std::uint32_t countIndex = 0;
    std::uint32_t target = 0;
    std::uint32_t captureGroup = 0;
};

struct CountSpecification {
    VariableIndex countVariable = noVariable;
    Integer constantMinimum = 0;
    Integer constantMaximum = unboundedCount;
    std::optional<std::uint32_t> minimumExpression;
    std::optional<std::uint32_t> maximumExpression;
};

struct CountWindow {
    Integer minimum = 0;
    Integer maximum = unboundedCount;
};

inline constexpr std::uint32_t noMemoSlot = std::numeric_limits<std::uint32_t>::max();

struct Program {
    std::vector<Instruction> instructions;
    std::vector<NodeIndex> sourceNodes;
    std::vector<ByteSet> byteSets;
    std::vector<std::string> literals;
    std::vector<CountSpecification> counts;
    std::vector<CompiledExpression> boundExpressions;
    std::vector<ConstraintIndex> activations;
    std::vector<std::uint32_t> memoSlots;
    std::uint32_t memoSlotCount = 0;
    std::uint32_t loopCount = 0;
    std::uint32_t progressRegisterCount = 0;
    std::uint32_t captureSlotCount = 2;
    bool memoizationAllowed = false;

    [[nodiscard]] CountWindow resolveCountWindow(std::uint32_t countIndex, VariableMask boundVariables, const Integer* variableValues) const;
};

std::string_view nameOf(Opcode opcode);

class VariableTable;
class ConstraintCatalog;

std::string disassemble(const Program& program, const VariableTable& variables, const ConstraintCatalog& constraints);

}
