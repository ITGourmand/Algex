#pragma once

#include "Algex/Base.hpp"
#include "Algex/ByteSet.hpp"
#include "Algex/CompiledExpression.hpp"
#include "Algex/Unicode.hpp"

#include <optional>
#include <string>
#include <vector>

namespace Algex {

enum class Opcode : unsigned char {
    MatchByte,
    MatchByteSet,
    MatchCodePointSet,
    MatchLiteral,
    MatchLiteralIgnoringCase,
    AssertAnchor,
    SplitPreferNext,
    SplitPreferTarget,
    Jump,
    SaveCapture,
    BindCapture,
    AppendCapture,
    PopList,
    CallSubroutine,
    ReturnIfCalled,
    BackReference,
    MatchExpression,
    RepeatByteSet,
    RepeatCodePointSet,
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
    std::int16_t followingByte = -1;
    std::uint32_t operand = 0;
    std::uint32_t countIndex = 0;
    std::uint32_t target = 0;
    std::uint32_t captureGroup = 0;
};

struct LookBehindSpecification {
    std::size_t minimumLength = 0;
    std::size_t maximumLength = 0;
    std::optional<ByteSet> firstBytes;
};

struct CountSpecification {
    VariableIndex countVariable = noVariable;
    VariableIndex appendedList = noVariable;
    Integer constantMinimum = 0;
    Integer constantMaximum = unboundedCount;
    std::optional<std::uint32_t> minimumExpression;
    std::optional<std::uint32_t> maximumExpression;
    bool computedWhenReached = false;
};

enum class CountAvailability : unsigned char {
    Known,
    WaitsForVariables,
    NotComputable,
};

struct CountWindow {
    Integer minimum = 0;
    Integer maximum = unboundedCount;
    CountAvailability availability = CountAvailability::Known;
    EvaluationStatus status = EvaluationStatus::Valid;

    [[nodiscard]] bool isKnown() const { return availability == CountAvailability::Known; }
};

struct IdleIterationProfile {
    std::uint32_t firstCaptureSlot = 0;
    std::uint32_t captureSlotCount = 0;
    bool tracked = false;
    bool outcomesAreBounded = false;
};

inline constexpr std::uint32_t noMemoSlot = std::numeric_limits<std::uint32_t>::max();

enum class MemoContextKind : unsigned char {
    LoopCounter,
    IterationProgress,
    MarkProgress,
};

struct MemoContextElement {
    MemoContextKind kind = MemoContextKind::LoopCounter;
    std::uint32_t index = 0;
    Integer saturation = unboundedCount;

    bool operator==(const MemoContextElement&) const = default;
};

struct Program {
    std::vector<Instruction> instructions;
    std::vector<NodeIndex> sourceNodes;
    std::vector<ByteSet> byteSets;
    std::vector<CodePointMatcher> codePointMatchers;
    std::vector<LookBehindSpecification> lookBehinds;
    std::vector<std::string> literals;
    std::vector<CountSpecification> counts;
    std::vector<IdleIterationProfile> idleIterationProfiles;
    std::vector<CompiledExpression> boundExpressions;
    std::vector<CompiledExpression> valueExpressions;
    std::vector<std::string> valueExpressionTexts;
    std::vector<ConstraintIndex> activations;
    std::vector<std::uint32_t> memoSlots;
    std::vector<std::uint32_t> memoContextOfInstruction;
    std::vector<std::vector<MemoContextElement>> memoContexts{{}};
    std::uint32_t memoSlotCount = 0;
    std::uint32_t contextualMemoSlotCount = 0;
    std::uint32_t loopCount = 0;
    std::uint32_t progressRegisterCount = 0;
    std::uint32_t captureSlotCount = 2;
    bool memoizationAllowed = false;

    [[nodiscard]] CountWindow resolveCountWindow(std::uint32_t countIndex, VariableMask boundVariables, VariableValues values) const
    {
        const CountSpecification& count = counts[countIndex];
        if (count.countVariable == noVariable && !count.minimumExpression && !count.maximumExpression) {
            return CountWindow{count.constantMinimum, count.constantMaximum};
        }
        return resolveVariableCountWindow(count, boundVariables, values);
    }
    [[nodiscard]] CountWindow resolveVariableCountWindow(const CountSpecification& count, VariableMask boundVariables, VariableValues values) const;
    [[nodiscard]] bool countWindowIsSettled(std::uint32_t countIndex, VariableMask boundVariables) const;
};

std::string_view nameOf(Opcode opcode);

class VariableTable;
class ConstraintCatalog;

std::string disassemble(const Program& program, const VariableTable& variables, const ConstraintCatalog& constraints);

}
