#pragma once

#include "Algex/CompiledPattern.hpp"
#include "Algex/VariableBindings.hpp"

#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace Algex {

class MatchBudgetExceeded : public std::runtime_error {
public:
    MatchBudgetExceeded();
};

enum class FailureKind : unsigned char {
    UnexpectedInput,
    MissingRepetitions,
    RepetitionCountUnreachable,
    AnchorNotSatisfied,
    BackReferenceMismatch,
    ConstraintRejected,
    UnmeasuredVariables,
    UnconsumedText,
    LookAroundRejected,
};

struct VariableSnapshot {
    VariableIndex variable = noVariable;
    Integer value = 0;
    ConstraintIndex deducedBy = noConstraint;
};

struct FailureRecord {
    FailureKind kind = FailureKind::UnexpectedInput;
    std::size_t position = 0;
    ProgramCounter pc = 0;
    Integer requiredCount = 0;
    Integer availableCount = 0;
    ConstraintFailure constraintFailure{};
    ConstraintIndex incompleteConstraint = noConstraint;
    std::vector<VariableSnapshot> variables{};
};

struct FailureReport {
    std::size_t furthestPosition = 0;
    std::vector<FailureRecord> records;
};

class BacktrackingMachine {
public:
    void load(std::shared_ptr<const CompiledPattern> compiledPattern, MatchLimits matchLimits);
    void setFailureRecording(bool enabled) { recordingFailures = enabled; }

    [[nodiscard]] bool matchWhole(std::string_view text);
    [[nodiscard]] bool searchFrom(std::string_view text, std::size_t from);

    [[nodiscard]] std::size_t matchStart() const { return captures[0]; }
    [[nodiscard]] std::size_t matchEnd() const { return captures[1]; }
    [[nodiscard]] const std::vector<std::size_t>& captureSlots() const { return captures; }
    [[nodiscard]] const VariableBindings& variableBindings() const { return bindings; }
    [[nodiscard]] const FailureReport& failureReport() const { return report; }

private:
    enum class ChoiceKind : unsigned char {
        Alternative,
        RetryRepetition,
        Barrier,
    };

    enum class StepOutcome : unsigned char {
        Continue,
        Fail,
        Accept,
    };

    enum class RegisterKind : unsigned char {
        CaptureSlot,
        LoopCounter,
        IterationStart,
        ProgressMark,
    };

    struct ChoicePoint {
        ChoiceKind kind = ChoiceKind::Alternative;
        std::uint8_t subMatchKind = 0;
        std::int8_t countStep = 0;
        ProgramCounter pc = 0;
        ProgramCounter subMatchBeginPc = 0;
        std::size_t position = 0;
        std::size_t registerMark = 0;
        std::size_t bindingMark = 0;
        Integer nextCount = 0;
        Integer lastCount = 0;
    };

    struct KnownRun {
        std::size_t start = 0;
        std::size_t end = 0;
    };

    struct RegisterUndo {
        RegisterKind kind;
        std::uint32_t index;
        std::uint64_t previousValue;
    };

    void beginCall(std::string_view text);
    bool attempt(std::size_t start);
    template <bool RecordFailures> bool run(std::size_t start);
    template <bool RecordFailures> StepOutcome step(ProgramCounter& pc, std::size_t& position);
    template <bool RecordFailures> bool backtrack(ProgramCounter& pc, std::size_t& position);
    template <bool RecordFailures> bool advanceRepetition(ProgramCounter& pc, std::size_t& position);

    [[nodiscard]] std::optional<std::size_t> nextCandidateStart(std::size_t from) const;
    [[nodiscard]] std::size_t measureRun(const Instruction& instruction, std::size_t position, Integer limit);
    [[nodiscard]] bool anchorHolds(AnchorKind anchor, std::size_t position) const;
    [[nodiscard]] bool matchBackReference(const Instruction& instruction, std::size_t& position) const;

    void pushChoice(ChoicePoint choice);
    void pushAlternative(ProgramCounter target, std::size_t position);
    void saveRegister(RegisterKind kind, std::uint32_t index);
    void undoRegistersTo(std::size_t mark);
    void setCapture(std::uint32_t slot, std::size_t value);
    bool alreadyVisited(std::uint32_t memoSlot, std::size_t position);
    void activateMemoIfWorthwhile();
    std::uint32_t latestUnvisitedKey(std::size_t listBase, std::uint32_t key);
    void recordFailure(FailureRecord record);
    [[nodiscard]] std::vector<VariableSnapshot> snapshotVariables() const;

    std::shared_ptr<const CompiledPattern> pattern;
    const Program* program = nullptr;
    MatchLimits limits;
    std::string_view subject;
    bool requireWholeText = false;
    std::optional<unsigned char> onlyFirstByte;
    std::vector<std::size_t> captures;
    std::vector<Integer> loopCounters;
    std::vector<std::size_t> loopIterationStarts;
    std::vector<std::size_t> progressMarks;
    std::vector<RegisterUndo> registerTrail;
    std::vector<ChoicePoint> choices;
    std::vector<std::size_t> barrierChoiceIndices;
    VariableBindings bindings;
    std::uint64_t backtracksThisCall = 0;
    std::uint64_t memoActivationThreshold = 0;
    bool memoActive = false;
    std::vector<std::uint64_t> memoVisited;
    std::vector<KnownRun> knownRuns;
    static constexpr std::size_t noSkipList = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> skipListIndexOf;
    std::size_t skipListCount = 0;
    std::size_t keysPerSkipList = 0;
    bool skipListsActive = false;
    std::vector<std::uint32_t> descendingSkipLinks;
    bool recordingFailures = false;
    FailureReport report;
};

}
