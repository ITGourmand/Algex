#pragma once

#include "Algex/CompiledPattern.hpp"
#include "Algex/ContextualMemo.hpp"
#include "Algex/LazyDfa.hpp"
#include "Algex/VariableBindings.hpp"

#include <array>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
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
    CaptureNotANumber,
    CaptureConflict,
    ExpressionUnavailable,
    ExpressionError,
    ExpressionMismatch,
    CountUnavailable,
    RecursionWithoutProgress,
    RecursionTooDeep,
    EmptyListPopped,
    ListFull,
};

struct VariableSnapshot {
    VariableIndex variable = noVariable;
    BigInteger value{};
    std::string text{};
    ConstraintIndex deducedBy = noConstraint;
    std::size_t listSize = 0;
    std::vector<BigInteger> integerListTail{};
    std::vector<std::string> textListTail{};
};

struct FailureRecord {
    FailureKind kind = FailureKind::UnexpectedInput;
    std::size_t position = 0;
    ProgramCounter pc = 0;
    Integer requiredCount = 0;
    Integer availableCount = 0;
    ConstraintFailure constraintFailure{};
    ConstraintIndex incompleteConstraint = noConstraint;
    VariableIndex variable = noVariable;
    EvaluationStatus status = EvaluationStatus::Valid;
    std::string observedText{};
    std::string expectedText{};
    std::vector<VariableSnapshot> variables{};
};

struct FailureReport {
    std::size_t furthestPosition = 0;
    std::vector<FailureRecord> records;
};

enum class SearchContinuation : unsigned char {
    Fresh,
    StartsEnumeration,
    ContinuesEnumeration,
};

class BacktrackingMachine {
public:
    void load(const std::shared_ptr<const CompiledPattern>& compiledPattern, MatchLimits matchLimits);
    void setFailureRecording(bool enabled) { recordingFailures = enabled; }
    void useAttemptsOnly(bool enabled) { attemptsOnly = enabled; }

    [[nodiscard]] bool matchWhole(std::string_view text, bool needsCaptures = true);
    [[nodiscard]] bool matchPrefix(std::string_view text, std::size_t from);
    [[nodiscard]] bool searchFrom(std::string_view text, std::size_t from, bool needsCaptures = true, SearchContinuation continuation = SearchContinuation::Fresh, std::size_t emptyMatchForbiddenAt = unsetPosition);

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

    enum class CallKind : unsigned char {
        WholeMatch,
        Prefix,
        Search,
    };

    enum class RegisterKind : unsigned char {
        CaptureSlot,
        OpenCaptureStart,
        LoopCounter,
        IterationStart,
        ProgressMark,
        IdleWitness,
        CurrentFrame,
        FramePush,
    };

    struct CallFrame {
        std::uint32_t group = 0;
        ProgramCounter returnPc = 0;
        std::size_t entryPosition = 0;
        std::size_t parent = 0;
        std::size_t depth = 0;
        std::size_t savedRegistersOffset = 0;
    };

    struct ChoicePoint {
        ChoiceKind kind = ChoiceKind::Alternative;
        std::uint8_t subMatchKind = 0;
        std::int8_t countStep = 0;
        ProgramCounter pc = 0;
        ProgramCounter subMatchBeginPc = 0;
        std::size_t position = 0;
        std::size_t cursor = 0;
        std::size_t limitCursor = 0;
        std::size_t registerMark = 0;
        std::size_t bindingMark = 0;
        Integer nextCount = 0;
        Integer lastCount = 0;
    };

    struct KnownRun {
        std::size_t start = 0;
        std::size_t end = 0;
    };

    struct KnownCodePointRun {
        std::size_t start = 0;
        std::size_t end = 0;
        std::size_t probe = 0;
        std::size_t codePointsFromProbe = 0;
    };

    struct CodePointRun {
        Integer count = 0;
        std::size_t end = 0;
    };

    struct RegisterUndo {
        RegisterKind kind;
        std::uint32_t index;
        std::uint64_t previousValue;
    };

    struct IdleIterationWitness {
        std::uint64_t serial = 0;
        Integer completedIterations = 0;
        std::size_t bindingMark = 0;
        std::size_t choiceCount = 0;
        std::uint64_t iterationEndsSeen = 0;
        std::uint64_t iterationEndsSeenBefore = 0;
        std::size_t capturesOffset = 0;
        std::uint32_t changingIterationsInARow = 0;
        std::uint32_t pauseLength = 0;
        std::uint32_t pausedIterations = 0;
    };

    void beginCall(std::string_view text, CallKind kind, std::size_t origin);
    [[nodiscard, gnu::noinline]] bool automatonRulesOutTheCall();
    bool attempt(std::size_t start);
    template <bool RecordFailures> bool run(std::size_t start);
    template <bool RecordFailures> [[gnu::always_inline]] StepOutcome step(ProgramCounter& pc, std::size_t& position);
    template <bool RecordFailures> bool backtrack(ProgramCounter& pc, std::size_t& position);
    template <bool RecordFailures> bool advanceRepetition(ProgramCounter& pc, std::size_t& position);
    template <bool RecordFailures> bool takeOnlyRepetitionCount(const Instruction& instruction, const ChoicePoint& only, ProgramCounter& pc, std::size_t& position);
    [[nodiscard]] bool jumpToFollowingByte(ChoicePoint& choice, const Instruction& instruction) const;

    [[nodiscard]] std::optional<std::size_t> nextCandidateStart(std::size_t from) const;
    [[nodiscard]] bool lacksRequiredLiteral(std::string_view text, std::size_t from) const;
    void resetScanCursors();
    [[nodiscard]] static std::optional<std::size_t> nextMarkedStart(const std::vector<std::uint64_t>& starts, std::size_t base, std::size_t from, std::size_t last);
    [[nodiscard]] bool dfaPreferred();
    [[nodiscard]] bool vmWorkIsExcessive(std::size_t bytesCovered) const;
    [[nodiscard]] bool searchByAttempts(std::string_view text, std::size_t from, std::size_t lastStart, bool needsCaptures, bool mayEscalate, bool& concluded);
    [[nodiscard]] std::optional<bool> searchWithForwardPrefilter(std::string_view text, std::size_t from, bool needsCaptures, std::size_t& resumeFrom);
    [[nodiscard]] std::optional<bool> searchWithMarkedStarts(std::string_view text, std::size_t from, bool needsCaptures);
    [[nodiscard]] std::optional<bool> searchAroundInnerLiteral(std::string_view text, std::size_t from, std::size_t& resumeFrom);
    [[nodiscard]] bool attemptMarkedStarts(std::size_t from);
    LazyDfa& wholeMatchDfa();
    LazyDfa& searchDfa();
    LazyDfa& matchStartsDfa();
    [[nodiscard]] std::size_t measureRun(const Instruction& instruction, std::size_t position, Integer limit);
    [[nodiscard]] CodePointRun measureCodePointRun(std::uint32_t matcherIndex, std::size_t position, Integer limit);
    [[nodiscard]] std::size_t advanceCodePoints(std::size_t position, Integer count) const;
    [[nodiscard]] std::size_t previousCodePointStart(std::size_t position) const;
    [[nodiscard]] bool wordCodePointStartsAt(std::size_t position) const;
    [[nodiscard]] bool wordCodePointEndsAt(std::size_t position) const;
    [[nodiscard]] bool startLookBehindAt(ProgramCounter pc, const Instruction& instruction, std::size_t& position);
    [[nodiscard]] bool anchorHolds(AnchorKind anchor, std::size_t position) const;
    [[nodiscard]] bool matchBackReference(const Instruction& instruction, std::size_t& position) const;
    template <bool RecordFailures> bool bindCapture(const Instruction& instruction, std::size_t position, ProgramCounter pc);
    EvaluationStatus readCapturedInteger(std::uint32_t group, CaptureConversion conversion, BigInteger& value);
    [[nodiscard]] static bool digitCountExcludes(std::string_view captured, CaptureConversion conversion, const BigInteger& known);
    template <bool RecordFailures> bool matchExpression(const Instruction& instruction, std::size_t& position, ProgramCounter pc);
    template <bool RecordFailures> bool appendCapture(const Instruction& instruction, std::size_t position, ProgramCounter pc);
    template <bool RecordFailures> bool enterSubroutine(const Instruction& instruction, ProgramCounter& pc, std::size_t position);
    bool returnFromSubroutine(const Instruction& instruction, ProgramCounter& pc);
    template <bool RecordFailures> bool countWindowIsKnown(const CountWindow& window, std::size_t position, ProgramCounter pc);
    template <bool RecordFailures> bool appendRepetitionCount(const Instruction& instruction, Integer count, std::size_t position, ProgramCounter pc);
    template <bool RecordFailures> bool listHasRoom(VariableIndex list, std::size_t position, ProgramCounter pc);
    void chargeEmptyIteration(Integer iterationsStillOwed);
    [[gnu::noinline]] void chargeStormIteration();
    [[nodiscard]] bool budgetIsExceeded() const { return limits.maximumBacktracks != 0 && backtracksThisCall + emptyIterationsThisCall > limits.maximumBacktracks; }
    [[nodiscard, gnu::noinline]] Integer completedAfterEmptyIteration(const Instruction& instruction, Integer completed, Integer owedMinimum, std::size_t position);
    [[nodiscard]] Integer iterationsWorthRunningAfterIdleOne(const IdleIterationProfile& profile, std::uint32_t countIndex, std::size_t position) const;

    void pushChoice(ChoicePoint choice);
    void pushAlternative(ProgramCounter target, std::size_t position);
    void saveRegister(RegisterKind kind, std::uint32_t index);
    void undoRegistersTo(std::size_t mark);
    void setCapture(std::uint32_t slot, std::size_t value);
    bool alreadyVisited(std::uint32_t memoSlot, std::size_t position);
    bool alreadyVisitedAt(ProgramCounter pc, std::uint32_t memoSlot, std::size_t position);
    void activateMemoIfWorthwhile();
    std::uint32_t latestUnvisitedKey(std::size_t listBase, std::uint32_t key);
    void recordFailure(FailureRecord record);
    [[nodiscard]] std::vector<VariableSnapshot> snapshotVariables() const;

    std::shared_ptr<const CompiledPattern> pattern;
    const Program* program = nullptr;
    MatchLimits limits;
    std::string_view subject;
    bool requireWholeText = false;
    bool startsOnCharacters = false;
    std::size_t forbiddenEmptyMatchPosition = unsetPosition;
    std::optional<unsigned char> onlyFirstByte;
    std::vector<std::size_t> captures;
    std::vector<std::size_t> openCaptureStarts;
    std::vector<Integer> loopCounters;
    std::vector<std::size_t> loopIterationStarts;
    std::vector<std::size_t> progressMarks;
    std::vector<std::uint64_t> idleWitnessSerials;
    std::vector<IdleIterationWitness> idleIterationWitnesses;
    std::vector<std::size_t> witnessedCaptures;
    std::uint64_t lastIdleWitnessSerial = 0;
    static constexpr std::size_t noFrame = std::numeric_limits<std::size_t>::max();
    std::vector<CallFrame> callFrames;
    std::vector<std::uint64_t> savedFrameRegisters;
    std::size_t currentFrame = noFrame;
    std::vector<RegisterUndo> registerTrail;
    std::vector<ChoicePoint> choices;
    std::vector<std::size_t> barrierChoiceIndices;
    VariableBindings bindings;
    std::string expressionText;
    std::uint64_t backtracksThisCall = 0;
    std::uint64_t emptyIterationsThisCall = 0;
    std::uint64_t unchargedEmptyIterationsThisCall = 0;
    std::uint64_t stepsThisCall = 0;
    std::uint64_t memoActivationThreshold = 0;
    bool memoActive = false;
    std::vector<std::uint64_t> memoVisited;
    ContextualMemo contextualMemo;
    std::vector<std::uint64_t> contextualKey;
    struct ParsedCapture {
        std::size_t start = unsetPosition;
        std::size_t end = 0;
        CaptureConversion conversion = CaptureConversion::Decimal;
        BigInteger value;
    };

    std::vector<KnownRun> knownRuns;
    std::vector<ParsedCapture> parsedCaptures;
    bool parsedCapturesAreKnown = false;
    std::vector<std::array<bool, 256>> byteSetMembership;
    std::vector<KnownCodePointRun> knownCodePointRuns;
    static constexpr std::size_t noSkipList = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> skipListIndexOf;
    std::size_t skipListCount = 0;
    std::size_t keysPerSkipList = 0;
    bool skipListsActive = false;
    std::vector<std::uint32_t> descendingSkipLinks;
    bool recordingFailures = false;
    bool attemptsOnly = false;
    CallKind callKind = CallKind::Search;
    std::size_t callOrigin = 0;
    bool automatonConsultedThisCall = false;
    bool callRuledOutByAutomaton = false;
    FailureReport report;
    std::optional<LazyDfa> anchoredForwardDfa;
    std::optional<LazyDfa> unanchoredForwardDfa;
    std::optional<LazyDfa> unanchoredReverseDfa;
    std::optional<LazyDfa> innerPrefixReverseDfa;
    std::vector<unsigned char> fewFirstBytes;
    mutable std::array<std::size_t, 3> nextFewFirstByte{};
    mutable LiteralCursor requiredPrefixCursor;
    mutable LiteralCursor requiredLiteralCursor;
    LiteralCursor innerLiteralCursor;
    std::vector<std::uint64_t> matchStarts;
    std::vector<std::uint64_t> windowStarts;
    std::size_t matchStartsFrom = 0;
    bool matchStartsValid = false;
    bool preferDfa = false;
    bool broadCandidates = false;
    std::size_t searchOrigin = 0;
    const char* enumeratedText = nullptr;
    std::size_t enumeratedSize = 0;
    std::uint64_t enumerationWork = 0;
    std::uint64_t enumerationBytes = 0;
};

}
