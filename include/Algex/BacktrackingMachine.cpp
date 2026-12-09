#include "Algex/BacktrackingMachine.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <numeric>
#include <span>

namespace Algex {

namespace {

#ifndef ALGEX_ALWAYS_USE_DFA
#define ALGEX_ALWAYS_USE_DFA 0
#endif
#ifndef ALGEX_MEMO_ACTIVATION_BASE
#define ALGEX_MEMO_ACTIVATION_BASE 256
#endif
#ifndef ALGEX_MEMO_ACTIVATION_PER_BYTE
#define ALGEX_MEMO_ACTIVATION_PER_BYTE 4
#endif

constexpr std::uint64_t memoActivationBase = ALGEX_MEMO_ACTIVATION_BASE;
constexpr std::uint64_t memoActivationPerByte = ALGEX_MEMO_ACTIVATION_PER_BYTE;
constexpr std::size_t maximumRecordedFailures = 6;
constexpr bool alwaysUseDfa = ALGEX_ALWAYS_USE_DFA != 0;
constexpr std::uint64_t dfaSwitchWorkBase = 1024;
constexpr std::uint64_t dfaSwitchWorkPerByte = 2;
constexpr std::size_t narrowFirstByteSetSize = 3;
constexpr std::size_t automataFirstMinimumLength = 256;
constexpr std::uint64_t attemptWork = 4;
constexpr std::size_t maximumCallDepth = 100'000;
constexpr std::size_t listLengthBase = 65'536;
constexpr std::size_t listLengthPerTextByte = 64;
constexpr Integer owedIterationsOfAStorm = 1'048'576;
constexpr std::uint32_t changingIterationsBeforePause = 2;
constexpr std::uint32_t shortestWitnessPause = 16;
constexpr std::uint32_t longestWitnessPause = 4'096;
constexpr std::uint64_t unchargedEmptyIterationsPerCall = 16'777'216;
constexpr std::size_t snapshotListTail = 8;
constexpr std::size_t memoBitBudget = std::size_t{1} << 28;
constexpr std::size_t skipListEntryBudget = std::size_t{1} << 24;

bool isLookBehind(SubMatchKind kind)
{
    return kind == SubMatchKind::PositiveLookBehind || kind == SubMatchKind::NegativeLookBehind;
}

bool isNegative(SubMatchKind kind)
{
    return kind == SubMatchKind::NegativeLookAhead || kind == SubMatchKind::NegativeLookBehind;
}

}

MatchBudgetExceeded::MatchBudgetExceeded()
    : std::runtime_error("backtracking budget exceeded (MatchLimits::maximumBacktracks)")
{
}

void BacktrackingMachine::load(const std::shared_ptr<const CompiledPattern>& compiledPattern, MatchLimits matchLimits)
{
    limits = matchLimits;
    if (pattern.get() == compiledPattern.get()) {
        return;
    }
    pattern = compiledPattern;
    program = &pattern->program;
    startsOnCharacters = pattern->syntax.textInCodePoints;
    anchoredForwardDfa.reset();
    unanchoredForwardDfa.reset();
    unanchoredReverseDfa.reset();
    innerPrefixReverseDfa.reset();
    matchStartsValid = false;
    preferDfa = false;
    enumeratedText = nullptr;
    resetScanCursors();
    captures.assign(program->captureSlotCount, unsetPosition);
    openCaptureStarts.assign(program->captureSlotCount / 2, unsetPosition);
    parsedCaptures.assign(program->captureSlotCount / 2, ParsedCapture{});
    parsedCapturesAreKnown = false;
    loopCounters.assign(program->loopCount, 0);
    loopIterationStarts.assign(program->loopCount, 0);
    progressMarks.assign(program->progressRegisterCount, 0);
    idleWitnessSerials.assign(program->loopCount, 0);
    idleIterationWitnesses.assign(program->loopCount, IdleIterationWitness{});
    std::size_t witnessedSlotCount = 0;
    for (std::uint32_t loop = 0; loop < program->loopCount; ++loop) {
        idleIterationWitnesses[loop].capturesOffset = witnessedSlotCount;
        witnessedSlotCount += program->idleIterationProfiles[loop].captureSlotCount;
    }
    witnessedCaptures.assign(witnessedSlotCount, unsetPosition);
    bindings.prepare(pattern->constraints, pattern->variables);
    onlyFirstByte = pattern->analysis.firstBytes ? pattern->analysis.firstBytes->onlyByte() : std::nullopt;
    broadCandidates = !pattern->analysis.anchoredAtTextStart && pattern->analysis.requiredPrefix.isEmpty() && !onlyFirstByte
        && (!pattern->analysis.firstBytes || pattern->analysis.firstBytes->size() > narrowFirstByteSetSize);
    fewFirstBytes.clear();
    if (pattern->analysis.firstBytes && !onlyFirstByte && pattern->analysis.firstBytes->size() <= narrowFirstByteSetSize) {
        for (unsigned byte = 0; byte < 256; ++byte) {
            if (pattern->analysis.firstBytes->contains(static_cast<unsigned char>(byte))) {
                fewFirstBytes.push_back(static_cast<unsigned char>(byte));
            }
        }
    }
    innerPrefixReverseDfa.reset();
    knownRuns.assign(program->byteSets.size(), KnownRun{});
    byteSetMembership.assign(program->byteSets.size(), {});
    for (std::size_t set = 0; set < program->byteSets.size(); ++set) {
        for (unsigned byte = 0; byte < 256; ++byte) {
            byteSetMembership[set][byte] = program->byteSets[set].contains(static_cast<unsigned char>(byte));
        }
    }
    knownCodePointRuns.assign(program->codePointMatchers.size(), KnownCodePointRun{});
    skipListIndexOf.assign(program->instructions.size(), noSkipList);
    skipListCount = 0;
    for (std::size_t pc = 0; pc < program->instructions.size(); ++pc) {
        const Instruction& instruction = program->instructions[pc];
        const bool isGreedyByteRepetition = instruction.opcode == Opcode::RepeatByteSet && static_cast<RepetitionMode>(instruction.mode) == RepetitionMode::Greedy;
        if (isGreedyByteRepetition && program->memoSlots[pc] != noMemoSlot && program->memoContextOfInstruction[pc] == 0) {
            skipListIndexOf[pc] = skipListCount++;
        }
    }
}

bool BacktrackingMachine::matchWhole(std::string_view text, bool needsCaptures)
{
    beginCall(text, CallKind::WholeMatch, 0);
    resetScanCursors();
    enumeratedText = nullptr;
    requireWholeText = true;
    forbiddenEmptyMatchPosition = unsetPosition;
    const PatternAnalysis& analysis = pattern->analysis;
    const bool lengthIsImpossible = text.size() < analysis.minimumLength || (analysis.maximumLength && text.size() > *analysis.maximumLength);
    if ((lengthIsImpossible || lacksRequiredLiteral(text, 0)) && !recordingFailures) {
        return false;
    }
    if (dfaPreferred()) {
        automatonConsultedThisCall = true;
        const DfaVerdict verdict = wholeMatchDfa().matchesWhole(text);
        if (verdict == DfaVerdict::Rejected) {
            return false;
        }
        if (verdict == DfaVerdict::Accepted && !needsCaptures && pattern->forwardNfa()->exactForWholeMatch) {
            return true;
        }
    }
    const bool matched = attempt(0);
    if (!preferDfa && vmWorkIsExcessive(text.size())) {
        preferDfa = true;
    }
    return matched;
}

bool BacktrackingMachine::matchPrefix(std::string_view text, std::size_t from)
{
    beginCall(text, CallKind::Prefix, from);
    resetScanCursors();
    enumeratedText = nullptr;
    requireWholeText = false;
    forbiddenEmptyMatchPosition = unsetPosition;
    if (from > text.size() || (text.size() - from < pattern->analysis.minimumLength && !recordingFailures)) {
        return false;
    }
    return attempt(from);
}

bool BacktrackingMachine::searchFrom(std::string_view text, std::size_t from, bool needsCaptures, SearchContinuation continuation, std::size_t emptyMatchForbiddenAt)
{
    beginCall(text, CallKind::Search, from);
    requireWholeText = false;
    forbiddenEmptyMatchPosition = emptyMatchForbiddenAt;
    const bool continuesEnumeration = continuation == SearchContinuation::ContinuesEnumeration && enumeratedText == text.data() && enumeratedSize == text.size();
    if (!continuesEnumeration) {
        resetScanCursors();
        matchStartsValid = false;
        enumerationWork = 0;
        enumerationBytes = 0;
        enumeratedText = continuation == SearchContinuation::Fresh ? nullptr : text.data();
        enumeratedSize = text.size();
    }
    if (from > text.size() || (lacksRequiredLiteral(text, from) && !recordingFailures)) {
        return false;
    }
    searchOrigin = from;
    std::size_t resumeFrom = from;
    const bool automataUsable = !recordingFailures && !attemptsOnly && !pattern->analysis.anchoredAtTextStart && pattern->forwardNfa() != nullptr;
    if (automataUsable) {
        if (continuesEnumeration && matchStartsValid && from >= matchStartsFrom) {
            return attemptMarkedStarts(from);
        }
        const bool longText = text.size() - from >= automataFirstMinimumLength;
        if (longText && pattern->analysis.innerLiteral && !preferDfa) {
            if (const std::optional<bool> found = searchAroundInnerLiteral(text, from, resumeFrom)) {
                return *found;
            }
        }
        const bool enumerating = continuation != SearchContinuation::Fresh;
        if (dfaPreferred()) {
            automatonConsultedThisCall = true;
            if (const std::optional<bool> found = enumerating ? searchWithMarkedStarts(text, resumeFrom, needsCaptures) : searchWithForwardPrefilter(text, resumeFrom, needsCaptures, resumeFrom)) {
                return *found;
            }
        } else if (broadCandidates && longText && !enumerating) {
            automatonConsultedThisCall = true;
            if (const std::optional<bool> found = searchWithForwardPrefilter(text, resumeFrom, needsCaptures, resumeFrom)) {
                return *found;
            }
        }
    }
    bool concluded = false;
    const bool found = searchByAttempts(text, resumeFrom, unsetPosition, needsCaptures, automataUsable, concluded);
    enumerationWork += stepsThisCall + backtracksThisCall;
    enumerationBytes += (found ? matchEnd() : text.size()) - from;
    return found;
}

bool BacktrackingMachine::searchByAttempts(std::string_view text, std::size_t from, std::size_t lastStart, bool needsCaptures, bool mayEscalate, bool& concluded)
{
    std::size_t start = from;
    while (start <= std::min(text.size(), lastStart)) {
        const auto candidate = nextCandidateStart(start);
        if (!candidate || *candidate > lastStart) {
            return false;
        }
        if (attempt(*candidate)) {
            return true;
        }
        start = *candidate + 1;
        if (mayEscalate && !preferDfa && vmWorkIsExcessive(start - searchOrigin)) {
            preferDfa = true;
            if (const std::optional<bool> found = searchWithMarkedStarts(text, start, needsCaptures)) {
                concluded = true;
                return *found;
            }
            mayEscalate = false;
        }
    }
    return false;
}

std::optional<bool> BacktrackingMachine::searchWithForwardPrefilter(std::string_view text, std::size_t from, bool needsCaptures, std::size_t& resumeFrom)
{
    const std::optional<std::size_t> maximumLength = pattern->analysis.maximumLength;
    const bool windowsAreExact = maximumLength && pattern->reverseNfa() != nullptr;
    std::size_t start = from;
    while (start <= text.size()) {
        resumeFrom = start;
        std::size_t end = 0;
        const DfaVerdict verdict = searchDfa().findEarliestMatchEnd(text, start, end);
        if (verdict == DfaVerdict::GaveUp) {
            return std::nullopt;
        }
        if (verdict == DfaVerdict::Rejected) {
            return false;
        }
        if (!needsCaptures && pattern->forwardNfa()->exactForSearch) {
            return true;
        }
        if (windowsAreExact) {
            const std::size_t windowEnd = text.size() - end > *maximumLength ? end + *maximumLength : text.size();
            if (!matchStartsDfa().markMatchStarts(text, start, windowEnd, windowStarts)) {
                return std::nullopt;
            }
            for (auto candidate = nextMarkedStart(windowStarts, start, start, end); candidate; candidate = nextMarkedStart(windowStarts, start, *candidate + 1, end)) {
                if (attempt(*candidate)) {
                    return true;
                }
            }
        } else {
            bool concluded = false;
            if (searchByAttempts(text, start, end, needsCaptures, true, concluded)) {
                return true;
            }
            if (concluded) {
                return false;
            }
        }
        start = end + 1;
    }
    return false;
}

std::optional<bool> BacktrackingMachine::searchAroundInnerLiteral(std::string_view text, std::size_t from, std::size_t& resumeFrom)
{
    const InnerLiteral& inner = *pattern->analysis.innerLiteral;
    const Nfa* prefixNfa = pattern->innerPrefixNfa();
    if (prefixNfa == nullptr) {
        return std::nullopt;
    }
    if (!innerPrefixReverseDfa) {
        innerPrefixReverseDfa.emplace(*prefixNfa, LazyDfa::Mode::Anchored);
    }
    std::size_t start = from;
    while (start <= text.size()) {
        resumeFrom = start;
        if (text.size() - start < inner.prefixMinimumLength) {
            return false;
        }
        const std::size_t literalAt = inner.literal.find(text, start + inner.prefixMinimumLength, innerLiteralCursor);
        if (literalAt == std::string_view::npos) {
            return false;
        }
        if (!innerPrefixReverseDfa->markMatchStarts(text, start, literalAt, windowStarts)) {
            return std::nullopt;
        }
        for (auto candidate = nextMarkedStart(windowStarts, start, start, literalAt); candidate; candidate = nextMarkedStart(windowStarts, start, *candidate + 1, literalAt)) {
            if (attempt(*candidate)) {
                return true;
            }
        }
        if (vmWorkIsExcessive(literalAt - searchOrigin)) {
            resumeFrom = literalAt + 1;
            preferDfa = true;
            return std::nullopt;
        }
        start = literalAt + 1;
    }
    return false;
}

std::optional<bool> BacktrackingMachine::searchWithMarkedStarts(std::string_view text, std::size_t from, bool needsCaptures)
{
    if (from > text.size()) {
        return false;
    }
    if (!needsCaptures && pattern->forwardNfa()->exactForSearch) {
        std::size_t end = 0;
        const DfaVerdict verdict = searchDfa().findEarliestMatchEnd(text, from, end);
        if (verdict != DfaVerdict::GaveUp) {
            return verdict == DfaVerdict::Accepted;
        }
    }
    if (pattern->reverseNfa() == nullptr) {
        return std::nullopt;
    }
    matchStartsValid = matchStartsDfa().markMatchStarts(text, from, text.size(), matchStarts);
    matchStartsFrom = from;
    if (!matchStartsValid) {
        return std::nullopt;
    }
    return attemptMarkedStarts(from);
}

bool BacktrackingMachine::attemptMarkedStarts(std::size_t from)
{
    for (auto start = nextMarkedStart(matchStarts, matchStartsFrom, from, subject.size()); start; start = nextMarkedStart(matchStarts, matchStartsFrom, *start + 1, subject.size())) {
        if (attempt(*start)) {
            return true;
        }
    }
    return false;
}

bool BacktrackingMachine::vmWorkIsExcessive(std::size_t bytesCovered) const
{
    const std::uint64_t work = enumerationWork + stepsThisCall + backtracksThisCall;
    return work > dfaSwitchWorkBase + dfaSwitchWorkPerByte * (enumerationBytes + static_cast<std::uint64_t>(bytesCovered));
}

bool BacktrackingMachine::automatonRulesOutTheCall()
{
    const bool usable = !attemptsOnly && pattern->forwardNfa() != nullptr && (callKind == CallKind::WholeMatch || !pattern->analysis.anchoredAtTextStart);
    if (automatonConsultedThisCall || !usable) {
        return false;
    }
    automatonConsultedThisCall = true;
    std::size_t earliestEnd = 0;
    const DfaVerdict verdict = callKind == CallKind::WholeMatch ? wholeMatchDfa().matchesWhole(subject) : searchDfa().findEarliestMatchEnd(subject, callOrigin, earliestEnd);
    callRuledOutByAutomaton = verdict == DfaVerdict::Rejected;
    preferDfa = preferDfa || callRuledOutByAutomaton;
    return callRuledOutByAutomaton;
}

void BacktrackingMachine::beginCall(std::string_view text, CallKind kind, std::size_t origin)
{
    subject = text;
    bindings.limitListLength(text.size() > (std::numeric_limits<std::size_t>::max() - listLengthBase) / listLengthPerTextByte ? std::numeric_limits<std::size_t>::max() : listLengthBase + listLengthPerTextByte * text.size());
    callKind = kind;
    callOrigin = origin;
    automatonConsultedThisCall = false;
    callRuledOutByAutomaton = false;
    backtracksThisCall = 0;
    emptyIterationsThisCall = 0;
    unchargedEmptyIterationsThisCall = 0;
    stepsThisCall = 0;
    memoActive = false;
    skipListsActive = false;
    std::ranges::fill(knownRuns, KnownRun{});
    std::ranges::fill(knownCodePointRuns, KnownCodePointRun{});
    if (parsedCapturesAreKnown) {
        for (ParsedCapture& parsed : parsedCaptures) {
            parsed.start = unsetPosition;
        }
        parsedCapturesAreKnown = false;
    }

    memoActivationThreshold = memoActivationBase + memoActivationPerByte * (static_cast<std::uint64_t>(text.size()) + 1);
    if (recordingFailures) {
        report.furthestPosition = 0;
        report.records.clear();
    }
}

bool BacktrackingMachine::attempt(std::size_t start)
{
    if (callRuledOutByAutomaton) {
        return false;
    }
    if (startsOnCharacters && start > 0 && start < subject.size() && isUtf8ContinuationByte(static_cast<unsigned char>(subject[start]))) {
        return false;
    }
    stepsThisCall += attemptWork;
    return recordingFailures ? run<true>(start) : run<false>(start);
}

template <bool RecordFailures>
bool BacktrackingMachine::run(std::size_t start)
{
    choices.clear();
    barrierChoiceIndices.clear();
    registerTrail.clear();
    callFrames.clear();
    savedFrameRegisters.clear();
    currentFrame = noFrame;
    std::ranges::fill(captures, unsetPosition);
    std::ranges::fill(openCaptureStarts, unsetPosition);
    bindings.reset();
    if (!bindings.settleConstraintsSolvableFromStart()) {
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::ConstraintRejected, .position = start, .pc = 0, .constraintFailure = bindings.lastFailure()});
        }
        return false;
    }
    ProgramCounter pc = 0;
    std::size_t position = start;
    for (;;) {
        ++stepsThisCall;
        const StepOutcome outcome = step<RecordFailures>(pc, position);
        if (outcome == StepOutcome::Continue) {
            continue;
        }
        if (outcome == StepOutcome::Accept && !(position == start && start == forbiddenEmptyMatchPosition)) {
            captures[0] = start;
            captures[1] = position;
            return true;
        }
        if (!backtrack<RecordFailures>(pc, position)) {
            return false;
        }
    }
}

inline void BacktrackingMachine::chargeEmptyIteration(Integer iterationsStillOwed)
{
    if (iterationsStillOwed <= owedIterationsOfAStorm && unchargedEmptyIterationsThisCall < unchargedEmptyIterationsPerCall) {
        ++unchargedEmptyIterationsThisCall;
        return;
    }
    chargeStormIteration();
}

template <bool RecordFailures>
inline BacktrackingMachine::StepOutcome BacktrackingMachine::step(ProgramCounter& pc, std::size_t& position)
{
    const Instruction& instruction = program->instructions[pc];
    const std::size_t size = subject.size();
    const auto* bytes = reinterpret_cast<const unsigned char*>(subject.data());
    if (memoActive && program->memoSlots[pc] != noMemoSlot && alreadyVisitedAt(pc, program->memoSlots[pc], position)) {
        return StepOutcome::Fail;
    }
    switch (instruction.opcode) {
    case Opcode::MatchByte:
        if (position < size && bytes[position] == instruction.operand) {
            ++position;
            ++pc;
            return StepOutcome::Continue;
        }
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::UnexpectedInput, .position = position, .pc = pc});
        }
        return StepOutcome::Fail;
    case Opcode::MatchByteSet:
        if (position < size && program->byteSets[instruction.operand].contains(bytes[position])) {
            ++position;
            ++pc;
            return StepOutcome::Continue;
        }
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::UnexpectedInput, .position = position, .pc = pc});
        }
        return StepOutcome::Fail;
    case Opcode::MatchCodePointSet:
        if (position < size) {
            if (const std::size_t length = program->codePointMatchers[instruction.operand].matchLength(bytes + position, size - position)) {
                position += length;
                ++pc;
                return StepOutcome::Continue;
            }
        }
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::UnexpectedInput, .position = position, .pc = pc});
        }
        return StepOutcome::Fail;
    case Opcode::MatchLiteral: {
        const std::string& literal = program->literals[instruction.operand];
        if (size - position >= literal.size() && std::memcmp(bytes + position, literal.data(), literal.size()) == 0) {
            position += literal.size();
            ++pc;
            return StepOutcome::Continue;
        }
        if constexpr (RecordFailures) {
            const std::string_view remaining = subject.substr(position);
            const auto mismatch = std::ranges::mismatch(literal, remaining);
            const auto matchedPrefix = static_cast<std::size_t>(mismatch.in1 - literal.begin());
            recordFailure(FailureRecord{.kind = FailureKind::UnexpectedInput, .position = position + matchedPrefix, .pc = pc, .availableCount = static_cast<Integer>(matchedPrefix)});
        }
        return StepOutcome::Fail;
    }
    case Opcode::MatchLiteralIgnoringCase: {
        const std::string& literal = program->literals[instruction.operand];
        const bool matches = size - position >= literal.size()
            && std::ranges::equal(literal, subject.substr(position, literal.size()), [](char expected, char actual) {
                   return static_cast<unsigned char>(expected) == toLowerAscii(static_cast<unsigned char>(actual));
               });
        if (matches) {
            position += literal.size();
            ++pc;
            return StepOutcome::Continue;
        }
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::UnexpectedInput, .position = position, .pc = pc});
        }
        return StepOutcome::Fail;
    }
    case Opcode::AssertAnchor:
        if (anchorHolds(static_cast<AnchorKind>(instruction.mode), position)) {
            ++pc;
            return StepOutcome::Continue;
        }
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::AnchorNotSatisfied, .position = position, .pc = pc});
        }
        return StepOutcome::Fail;
    case Opcode::SplitPreferNext:
        pushAlternative(instruction.target, position);
        ++pc;
        return StepOutcome::Continue;
    case Opcode::SplitPreferTarget:
        pushAlternative(pc + 1, position);
        pc = instruction.target;
        return StepOutcome::Continue;
    case Opcode::Jump:
        pc = instruction.target;
        return StepOutcome::Continue;
    case Opcode::SaveCapture: {
        const std::uint32_t group = instruction.operand / 2;
        if (instruction.operand % 2 == 0) {
            saveRegister(RegisterKind::OpenCaptureStart, group);
            openCaptureStarts[group] = position;
        } else {
            setCapture(2 * group, openCaptureStarts[group]);
            setCapture(2 * group + 1, position);
        }
        ++pc;
        return StepOutcome::Continue;
    }
    case Opcode::BindCapture:
        if (bindCapture<RecordFailures>(instruction, position, pc)) {
            ++pc;
            return StepOutcome::Continue;
        }
        return StepOutcome::Fail;
    case Opcode::AppendCapture:
        if (appendCapture<RecordFailures>(instruction, position, pc)) {
            ++pc;
            return StepOutcome::Continue;
        }
        return StepOutcome::Fail;
    case Opcode::PopList:
        if (bindings.pop(instruction.target)) {
            ++pc;
            return StepOutcome::Continue;
        }
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::EmptyListPopped, .position = position, .pc = pc, .variable = instruction.target});
        }
        return StepOutcome::Fail;
    case Opcode::CallSubroutine:
        return enterSubroutine<RecordFailures>(instruction, pc, position) ? StepOutcome::Continue : StepOutcome::Fail;
    case Opcode::ReturnIfCalled:
        if (!returnFromSubroutine(instruction, pc)) {
            ++pc;
        }
        return StepOutcome::Continue;
    case Opcode::MatchExpression:
        if (matchExpression<RecordFailures>(instruction, position, pc)) {
            ++pc;
            return StepOutcome::Continue;
        }
        return StepOutcome::Fail;
    case Opcode::BackReference:
        if (matchBackReference(instruction, position)) {
            ++pc;
            return StepOutcome::Continue;
        }
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::BackReferenceMismatch, .position = position, .pc = pc});
        }
        return StepOutcome::Fail;
    case Opcode::RepeatByteSet:
    case Opcode::RepeatCodePointSet:
    case Opcode::RepeatLiteral: {
        const CountWindow window = program->resolveCountWindow(instruction.countIndex, bindings.boundVariables(), bindings.values());
        if (!countWindowIsKnown<RecordFailures>(window, position, pc)) {
            return StepOutcome::Fail;
        }
        if (window.minimum > window.maximum) {
            if constexpr (RecordFailures) {
                recordFailure(FailureRecord{.kind = FailureKind::RepetitionCountUnreachable, .position = position, .pc = pc, .requiredCount = window.minimum, .availableCount = window.maximum});
            }
            return StepOutcome::Fail;
        }
        const bool countsCodePoints = instruction.opcode == Opcode::RepeatCodePointSet;
        const CodePointRun codePointRun = countsCodePoints ? measureCodePointRun(instruction.operand, position, window.maximum) : CodePointRun{};
        const auto available = countsCodePoints ? codePointRun.count : static_cast<Integer>(measureRun(instruction, position, window.maximum));
        if (available < window.minimum) {
            if constexpr (RecordFailures) {
                recordFailure(FailureRecord{.kind = FailureKind::MissingRepetitions,
                    .position = position,
                    .pc = pc,
                    .requiredCount = window.minimum,
                    .availableCount = available});
            }
            return StepOutcome::Fail;
        }
        ChoicePoint retry{.kind = ChoiceKind::RetryRepetition, .pc = pc, .position = position, .cursor = codePointRun.end};
        const bool jumpsToFollowingByte = instruction.followingByte >= 0 && instruction.opcode != Opcode::RepeatLiteral;
        switch (static_cast<RepetitionMode>(instruction.mode)) {
        case RepetitionMode::Greedy:
            retry.nextCount = available;
            retry.lastCount = window.minimum;
            retry.countStep = -1;
            if (jumpsToFollowingByte) {
                retry.limitCursor = countsCodePoints ? advanceCodePoints(position, window.minimum) : position + static_cast<std::size_t>(window.minimum);
            }
            break;
        case RepetitionMode::Lazy:
            retry.nextCount = window.minimum;
            retry.lastCount = available;
            retry.countStep = +1;
            if (countsCodePoints) {
                retry.limitCursor = codePointRun.end;
                retry.cursor = advanceCodePoints(position, window.minimum);
            } else {
                retry.limitCursor = position + static_cast<std::size_t>(available);
            }
            break;
        case RepetitionMode::Possessive:
            retry.nextCount = available;
            retry.lastCount = available;
            retry.countStep = -1;
            break;
        }
        const bool skipListApplies = skipListsActive && skipListIndexOf[pc] != noSkipList;
        if (retry.nextCount == retry.lastCount && !skipListApplies) {
            return takeOnlyRepetitionCount<RecordFailures>(instruction, retry, pc, position) ? StepOutcome::Continue : StepOutcome::Fail;
        }
        pushChoice(retry);
        return advanceRepetition<RecordFailures>(pc, position) ? StepOutcome::Continue : StepOutcome::Fail;
    }
    case Opcode::LoopStart:
        saveRegister(RegisterKind::LoopCounter, instruction.operand);
        loopCounters[instruction.operand] = 0;
        if (instruction.mode != 0 && idleWitnessSerials[instruction.operand] != 0) {
            saveRegister(RegisterKind::IdleWitness, instruction.operand);
            idleWitnessSerials[instruction.operand] = 0;
        }
        ++pc;
        return StepOutcome::Continue;
    case Opcode::LoopCheck: {
        const Integer completed = loopCounters[instruction.operand];
        const CountWindow window = program->resolveCountWindow(instruction.countIndex, bindings.boundVariables(), bindings.values());
        if (!countWindowIsKnown<RecordFailures>(window, position, pc)) {
            return StepOutcome::Fail;
        }
        const bool canExit = completed >= window.minimum && completed <= window.maximum;
        const bool canContinue = completed < window.maximum;
        const bool lazy = static_cast<RepetitionMode>(instruction.mode) == RepetitionMode::Lazy;
        if (lazy && canExit) {
            if (canContinue) {
                pushAlternative(pc + 1, position);
            }
            pc = instruction.target;
            return StepOutcome::Continue;
        }
        if (!lazy && canContinue) {
            if (canExit) {
                pushAlternative(instruction.target, position);
            }
            ++pc;
            return StepOutcome::Continue;
        }
        if (canContinue) {
            ++pc;
            return StepOutcome::Continue;
        }
        if (canExit) {
            pc = instruction.target;
            return StepOutcome::Continue;
        }
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::RepetitionCountUnreachable,
                .position = position,
                .pc = pc,
                .requiredCount = window.minimum,
                .availableCount = window.maximum});
        }
        return StepOutcome::Fail;
    }
    case Opcode::LoopIterationBegin:
        saveRegister(RegisterKind::IterationStart, instruction.operand);
        loopIterationStarts[instruction.operand] = position;
        ++pc;
        return StepOutcome::Continue;
    case Opcode::LoopIterationEnd: {
        const std::uint32_t loop = instruction.operand;
        const Integer completed = loopCounters[loop];
        const bool tracksIdleIterations = instruction.mode != 0;
        Integer nowCompleted = completed + 1;
        if (position == loopIterationStarts[loop]) {
            const CountWindow window = program->resolveCountWindow(instruction.countIndex, bindings.boundVariables(), bindings.values());
            if (!window.isKnown() || completed >= window.minimum) {
                return StepOutcome::Fail;
            }
            chargeEmptyIteration(window.minimum - completed);
            if (tracksIdleIterations) {
                if (idleIterationWitnesses[loop].pausedIterations != 0) {
                    --idleIterationWitnesses[loop].pausedIterations;
                } else {
                    nowCompleted = completedAfterEmptyIteration(instruction, completed, window.minimum, position);
                }
            }
        } else if (tracksIdleIterations) {
            ++idleIterationWitnesses[loop].iterationEndsSeen;
        }
        saveRegister(RegisterKind::LoopCounter, loop);
        loopCounters[loop] = nowCompleted;
        pc = instruction.target;
        return StepOutcome::Continue;
    }
    case Opcode::LoopExit: {
        const VariableIndex variable = program->counts[instruction.countIndex].countVariable;
        if (variable != noVariable && !bindings.isBound(variable) && !bindings.bind(variable, loopCounters[instruction.operand])) {
            if constexpr (RecordFailures) {
                recordFailure(FailureRecord{.kind = FailureKind::ConstraintRejected, .position = position, .pc = pc, .constraintFailure = bindings.lastFailure()});
            }
            return StepOutcome::Fail;
        }
        if (!appendRepetitionCount<RecordFailures>(instruction, loopCounters[instruction.operand], position, pc)) {
            return StepOutcome::Fail;
        }
        ++pc;
        return StepOutcome::Continue;
    }
    case Opcode::ProgressMark:
        saveRegister(RegisterKind::ProgressMark, instruction.operand);
        progressMarks[instruction.operand] = position;
        ++pc;
        return StepOutcome::Continue;
    case Opcode::ProgressCheck:
        if (position == progressMarks[instruction.operand]) {
            return StepOutcome::Fail;
        }
        ++pc;
        return StepOutcome::Continue;
    case Opcode::ActivateConstraints:
        for (std::uint32_t offset = 0; offset < instruction.countIndex; ++offset) {
            if (!bindings.activate(program->activations[instruction.operand + offset])) {
                if constexpr (RecordFailures) {
                    recordFailure(FailureRecord{.kind = FailureKind::ConstraintRejected, .position = position, .pc = pc, .constraintFailure = bindings.lastFailure()});
                }
                return StepOutcome::Fail;
            }
        }
        ++pc;
        return StepOutcome::Continue;
    case Opcode::SubMatchBegin: {
        const auto kind = static_cast<SubMatchKind>(instruction.mode);
        pushChoice(ChoicePoint{.kind = ChoiceKind::Barrier, .subMatchKind = instruction.mode, .pc = instruction.target, .subMatchBeginPc = pc, .position = position});
        barrierChoiceIndices.push_back(choices.size() - 1);
        if (isLookBehind(kind) && !startLookBehindAt(pc, instruction, position)) {
            return StepOutcome::Fail;
        }
        ++pc;
        return StepOutcome::Continue;
    }
    case Opcode::SubMatchSucceed: {
        const std::size_t barrierIndex = barrierChoiceIndices.back();
        const ChoicePoint barrier = choices[barrierIndex];
        const auto kind = static_cast<SubMatchKind>(barrier.subMatchKind);
        if (isLookBehind(kind) && position != barrier.position) {
            return StepOutcome::Fail;
        }
        choices.erase(choices.begin() + static_cast<std::ptrdiff_t>(barrierIndex), choices.end());
        barrierChoiceIndices.pop_back();
        if (isNegative(kind)) {
            undoRegistersTo(barrier.registerMark);
            bindings.undoTo(barrier.bindingMark);
            position = barrier.position;
            if constexpr (RecordFailures) {
                recordFailure(FailureRecord{.kind = FailureKind::LookAroundRejected, .position = position, .pc = barrier.subMatchBeginPc});
            }
            return StepOutcome::Fail;
        }
        if (kind != SubMatchKind::Atomic) {
            position = barrier.position;
        }
        pc = barrier.pc;
        return StepOutcome::Continue;
    }
    case Opcode::Accept:
        if (requireWholeText && position != size) {
            if constexpr (RecordFailures) {
                recordFailure(FailureRecord{.kind = FailureKind::UnconsumedText, .position = position, .pc = pc});
            }
            return StepOutcome::Fail;
        }
        if (const auto incomplete = bindings.firstIncompleteActiveConstraint()) {
            if constexpr (RecordFailures) {
                recordFailure(FailureRecord{.kind = FailureKind::UnmeasuredVariables, .position = position, .pc = pc, .incompleteConstraint = *incomplete});
            }
            return StepOutcome::Fail;
        }
        return StepOutcome::Accept;
    }
    return StepOutcome::Fail;
}

template <bool RecordFailures>
bool BacktrackingMachine::backtrack(ProgramCounter& pc, std::size_t& position)
{
    for (;;) {
        if (choices.empty()) {
            return false;
        }
        ++backtracksThisCall;
        if (budgetIsExceeded()) {
            throw MatchBudgetExceeded();
        }
        if constexpr (!RecordFailures) {
            if (backtracksThisCall == memoActivationThreshold) {
                activateMemoIfWorthwhile();
                if (!memoActive && automatonRulesOutTheCall()) {
                    return false;
                }
            }
        }
        ChoicePoint& choice = choices.back();
        undoRegistersTo(choice.registerMark);
        bindings.undoTo(choice.bindingMark);
        switch (choice.kind) {
        case ChoiceKind::Alternative:
            pc = choice.pc;
            position = choice.position;
            choices.pop_back();
            return true;
        case ChoiceKind::RetryRepetition:
            if (advanceRepetition<RecordFailures>(pc, position)) {
                return true;
            }
            continue;
        case ChoiceKind::Barrier: {
            const auto kind = static_cast<SubMatchKind>(choice.subMatchKind);
            const ProgramCounter continuation = choice.pc;
            const std::size_t savedPosition = choice.position;
            const ProgramCounter beginPc = choice.subMatchBeginPc;
            choices.pop_back();
            barrierChoiceIndices.pop_back();
            if (isNegative(kind)) {
                pc = continuation;
                position = savedPosition;
                return true;
            }
            if constexpr (RecordFailures) {
                if (kind != SubMatchKind::Atomic) {
                    recordFailure(FailureRecord{.kind = FailureKind::LookAroundRejected, .position = savedPosition, .pc = beginPc});
                }
            }
            continue;
        }
        }
    }
}

template <bool RecordFailures>
bool BacktrackingMachine::takeOnlyRepetitionCount(const Instruction& instruction, const ChoicePoint& only, ProgramCounter& pc, std::size_t& position)
{
    const Integer count = only.nextCount;
    const std::size_t unitLength = instruction.opcode == Opcode::RepeatLiteral ? program->literals[instruction.operand].size() : 1;
    const std::size_t end = instruction.opcode == Opcode::RepeatCodePointSet ? only.cursor : position + static_cast<std::size_t>(count) * unitLength;
    if (memoActive && program->memoSlots[pc] != noMemoSlot && alreadyVisitedAt(pc, program->memoSlots[pc] + 1, end)) {
        return false;
    }
    const VariableIndex variable = program->counts[instruction.countIndex].countVariable;
    if (variable != noVariable && !bindings.isBound(variable) && !bindings.bind(variable, count)) {
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::ConstraintRejected, .position = end, .pc = pc, .constraintFailure = bindings.lastFailure()});
        }
        return false;
    }
    if (!appendRepetitionCount<RecordFailures>(instruction, count, end, pc)) {
        return false;
    }
    if (instruction.captureGroup != 0 && count > 0) {
        setCapture(2 * instruction.captureGroup, end - unitLength);
        setCapture(2 * instruction.captureGroup + 1, end);
    }
    ++pc;
    position = end;
    return true;
}

bool BacktrackingMachine::jumpToFollowingByte(ChoicePoint& choice, const Instruction& instruction) const
{
    const auto* bytes = reinterpret_cast<const unsigned char*>(subject.data());
    const std::size_t size = subject.size();
    const auto wanted = static_cast<unsigned char>(instruction.followingByte);
    const bool countsCodePoints = instruction.opcode == Opcode::RepeatCodePointSet;
    const std::size_t end = countsCodePoints ? choice.cursor : choice.position + static_cast<std::size_t>(choice.nextCount);
    if (end < size && bytes[end] == wanted) {
        return true;
    }
    std::size_t found = unsetPosition;
    if (choice.countStep < 0) {
        for (std::size_t candidate = end; candidate-- > choice.limitCursor;) {
            if (bytes[candidate] == wanted) {
                found = candidate;
                break;
            }
        }
    } else if (end + 1 < size && end < choice.limitCursor) {
        const std::size_t last = std::min(choice.limitCursor, size - 1);
        if (const void* hit = std::memchr(bytes + end + 1, wanted, last - end)) {
            found = static_cast<std::size_t>(static_cast<const unsigned char*>(hit) - bytes);
        }
    }
    if (found == unsetPosition) {
        return false;
    }
    if (countsCodePoints) {
        const auto isCharacterStart = [](unsigned char byte) { return !isUtf8ContinuationByte(byte); };
        const auto skipped = static_cast<Integer>(found < end ? std::count_if(bytes + found, bytes + end, isCharacterStart) : std::count_if(bytes + end, bytes + found, isCharacterStart));
        choice.nextCount += found < end ? -skipped : skipped;
        choice.cursor = found;
    } else {
        choice.nextCount = static_cast<Integer>(found - choice.position);
    }
    return true;
}

template <bool RecordFailures>
bool BacktrackingMachine::advanceRepetition(ProgramCounter& pc, std::size_t& position)
{
    ChoicePoint& choice = choices.back();
    const Instruction& instruction = program->instructions[choice.pc];
    const VariableIndex variable = program->counts[instruction.countIndex].countVariable;
    const bool bindsVariable = variable != noVariable && !bindings.isBound(variable);
    const std::size_t unitLength = instruction.opcode == Opcode::RepeatLiteral ? program->literals[instruction.operand].size() : 1;
    const bool countsCodePoints = instruction.opcode == Opcode::RepeatCodePointSet;
    const auto stepCandidate = [&] {
        choice.nextCount += choice.countStep;
        if (countsCodePoints) {
            choice.cursor = choice.countStep < 0 ? previousCodePointStart(choice.cursor) : advanceCodePoints(choice.cursor, 1);
        }
    };
    const std::uint32_t continuationSlot = program->memoSlots[choice.pc] == noMemoSlot ? noMemoSlot : program->memoSlots[choice.pc] + 1;
    const std::size_t skipListIndex = skipListsActive ? skipListIndexOf[choice.pc] : noSkipList;
    const std::size_t skipListBase = skipListIndex == noSkipList ? noSkipList : skipListIndex * keysPerSkipList;
    const bool jumpsToFollowingByte = !RecordFailures && skipListBase == noSkipList && instruction.followingByte >= 0 && instruction.opcode != Opcode::RepeatLiteral
        && static_cast<RepetitionMode>(instruction.mode) != RepetitionMode::Possessive;
    for (;;) {
        if (jumpsToFollowingByte && !jumpToFollowingByte(choice, instruction)) {
            choices.pop_back();
            return false;
        }
        if (skipListBase != noSkipList) {
            const std::uint32_t unvisitedKey = latestUnvisitedKey(skipListBase, static_cast<std::uint32_t>(choice.position + static_cast<std::size_t>(choice.nextCount) + 1));
            if (unvisitedKey == 0 || unvisitedKey - 1 < choice.position + static_cast<std::size_t>(choice.lastCount)) {
                choices.pop_back();
                return false;
            }
            descendingSkipLinks[skipListBase + unvisitedKey] = unvisitedKey - 1;
            choice.nextCount = static_cast<Integer>(unvisitedKey - 1 - choice.position);
        }
        const Integer count = choice.nextCount;
        const bool isLastCandidate = count == choice.lastCount;
        const std::size_t end = countsCodePoints ? choice.cursor : choice.position + static_cast<std::size_t>(count) * unitLength;
        bool accepted = skipListBase != noSkipList || !(memoActive && continuationSlot != noMemoSlot && alreadyVisitedAt(choice.pc, continuationSlot, end));
        if (accepted && bindsVariable && !bindings.bind(variable, count)) {
            accepted = false;
            if constexpr (RecordFailures) {
                recordFailure(FailureRecord{.kind = FailureKind::ConstraintRejected, .position = end, .pc = choice.pc, .constraintFailure = bindings.lastFailure()});
            }
            bindings.undoTo(choice.bindingMark);
        }
        if (accepted && !appendRepetitionCount<RecordFailures>(instruction, count, end, choice.pc)) {
            bindings.undoTo(choice.bindingMark);
            choices.pop_back();
            return false;
        }
        if (accepted) {
            if (instruction.captureGroup != 0 && count > 0) {
                setCapture(2 * instruction.captureGroup, end - unitLength);
                setCapture(2 * instruction.captureGroup + 1, end);
            }
            pc = choice.pc + 1;
            position = end;
            if (isLastCandidate) {
                choices.pop_back();
            } else {
                stepCandidate();
            }
            return true;
        }
        if (isLastCandidate) {
            choices.pop_back();
            return false;
        }
        stepCandidate();
    }
}

std::optional<std::size_t> BacktrackingMachine::nextMarkedStart(const std::vector<std::uint64_t>& starts, std::size_t base, std::size_t from, std::size_t last)
{
    if (from > last) {
        return std::nullopt;
    }
    std::size_t wordIndex = (from - base) / 64;
    std::uint64_t word = starts[wordIndex] & (~std::uint64_t{0} << ((from - base) % 64));
    while (word == 0) {
        if (++wordIndex >= starts.size()) {
            return std::nullopt;
        }
        word = starts[wordIndex];
    }
    const std::size_t position = base + wordIndex * 64 + static_cast<std::size_t>(std::countr_zero(word));
    return position <= last ? std::optional<std::size_t>{position} : std::nullopt;
}

bool BacktrackingMachine::dfaPreferred()
{
    if (recordingFailures || attemptsOnly) {
        return false;
    }
    const bool ambiguousPureLoops = pattern->analysis.hasAmbiguousLoops && program->memoizationAllowed;
    return (preferDfa || alwaysUseDfa || ambiguousPureLoops) && pattern->forwardNfa() != nullptr;
}

LazyDfa& BacktrackingMachine::wholeMatchDfa()
{
    if (!anchoredForwardDfa) {
        anchoredForwardDfa.emplace(*pattern->forwardNfa(), LazyDfa::Mode::Anchored);
    }
    return *anchoredForwardDfa;
}

LazyDfa& BacktrackingMachine::searchDfa()
{
    if (!unanchoredForwardDfa) {
        unanchoredForwardDfa.emplace(*pattern->forwardNfa(), LazyDfa::Mode::Unanchored);
    }
    return *unanchoredForwardDfa;
}

LazyDfa& BacktrackingMachine::matchStartsDfa()
{
    if (!unanchoredReverseDfa) {
        unanchoredReverseDfa.emplace(*pattern->reverseNfa(), LazyDfa::Mode::Unanchored);
    }
    return *unanchoredReverseDfa;
}

bool BacktrackingMachine::lacksRequiredLiteral(std::string_view text, std::size_t from) const
{
    const LiteralScanner& literal = pattern->analysis.requiredLiteral;
    return !literal.isEmpty() && literal.find(text, from, requiredLiteralCursor) == std::string_view::npos;
}

void BacktrackingMachine::resetScanCursors()
{
    nextFewFirstByte.fill(unsetPosition);
    requiredPrefixCursor = LiteralCursor{};
    requiredLiteralCursor = LiteralCursor{};
    innerLiteralCursor = LiteralCursor{};
}

std::optional<std::size_t> BacktrackingMachine::nextCandidateStart(std::size_t from) const
{
    const PatternAnalysis& analysis = pattern->analysis;
    const std::size_t size = subject.size();
    if (from > size) {
        return std::nullopt;
    }
    if (analysis.anchoredAtTextStart) {
        return from == 0 ? std::optional<std::size_t>{0} : std::nullopt;
    }
    if (size - from < analysis.minimumLength) {
        return std::nullopt;
    }
    if (!analysis.requiredPrefix.isEmpty()) {
        const std::size_t found = analysis.requiredPrefix.find(subject, from, requiredPrefixCursor);
        return found == std::string_view::npos ? std::nullopt : std::optional<std::size_t>{found};
    }
    if (onlyFirstByte) {
        const void* found = std::memchr(subject.data() + from, *onlyFirstByte, size - from);
        return found ? std::optional<std::size_t>{static_cast<std::size_t>(static_cast<const char*>(found) - subject.data())} : std::nullopt;
    }
    if (!fewFirstBytes.empty()) {
        std::size_t earliest = size;
        for (std::size_t index = 0; index < fewFirstBytes.size(); ++index) {
            std::size_t& next = nextFewFirstByte[index];
            if (next < from || next == unsetPosition) {
                const void* found = std::memchr(subject.data() + from, fewFirstBytes[index], size - from);
                next = found ? static_cast<std::size_t>(static_cast<const char*>(found) - subject.data()) : size;
            }
            earliest = std::min(earliest, next);
        }
        return earliest < size ? std::optional<std::size_t>{earliest} : std::nullopt;
    }
    if (analysis.firstBytes) {
        const ByteSet& firstBytes = *analysis.firstBytes;
        for (std::size_t candidate = from; candidate < size; ++candidate) {
            if (firstBytes.contains(static_cast<unsigned char>(subject[candidate]))) {
                return candidate;
            }
        }
        return std::nullopt;
    }
    return from;
}

std::size_t BacktrackingMachine::measureRun(const Instruction& instruction, std::size_t position, Integer limit)
{
    const std::size_t remaining = subject.size() - position;
    const auto* bytes = reinterpret_cast<const unsigned char*>(subject.data()) + position;
    if (instruction.opcode == Opcode::RepeatLiteral) {
        const std::string& literal = program->literals[instruction.operand];
        const std::size_t capacity = std::min<std::size_t>(remaining / literal.size(), static_cast<std::size_t>(limit));
        std::size_t count = 0;
        while (count < capacity && std::memcmp(bytes + count * literal.size(), literal.data(), literal.size()) == 0) {
            ++count;
        }
        return count;
    }
    const std::size_t capacity = std::min<std::size_t>(remaining, static_cast<std::size_t>(limit));
    const ByteSet& set = program->byteSets[instruction.operand];
    if (set.isEveryByte()) {
        return capacity;
    }
    KnownRun& known = knownRuns[instruction.operand];
    if (known.start <= position && position < known.end) {
        return std::min(capacity, known.end - position);
    }
    const bool knownRunAhead = known.end > known.start && known.start > position && known.start - position <= capacity;
    const std::size_t scanned = knownRunAhead ? known.start - position : capacity;
    const bool* member = byteSetMembership[instruction.operand].data();
    std::size_t count = 0;
    while (count < scanned && member[bytes[count]]) {
        ++count;
    }
    if (knownRunAhead && count == scanned) {
        known.start = position;
        return std::min(capacity, known.end - position);
    }
    const bool reachedTrueEnd = count < capacity || position + count == subject.size();
    if (count > 0 && reachedTrueEnd) {
        known = KnownRun{position, position + count};
    }
    return count;
}

BacktrackingMachine::CodePointRun BacktrackingMachine::measureCodePointRun(std::uint32_t matcherIndex, std::size_t position, Integer limit)
{
    const std::size_t size = subject.size();
    const auto* bytes = reinterpret_cast<const unsigned char*>(subject.data());
    KnownCodePointRun& known = knownCodePointRuns[matcherIndex];
    if (known.start <= position && position < known.end) {
        if (isUtf8ContinuationByte(bytes[position])) {
            return CodePointRun{0, position};
        }
        if (position < known.probe) {
            known.probe = known.start;
            known.codePointsFromProbe = static_cast<std::size_t>(std::count_if(bytes + known.start, bytes + known.end, [](unsigned char byte) { return !isUtf8ContinuationByte(byte); }));
        }
        known.codePointsFromProbe -= static_cast<std::size_t>(std::count_if(bytes + known.probe, bytes + position, [](unsigned char byte) { return !isUtf8ContinuationByte(byte); }));
        known.probe = position;
        const auto count = static_cast<Integer>(known.codePointsFromProbe);
        if (count <= limit) {
            return CodePointRun{count, known.end};
        }
        return CodePointRun{limit, advanceCodePoints(position, limit)};
    }
    const CodePointMatcher& matcher = program->codePointMatchers[matcherIndex];
    Integer count = 0;
    std::size_t cursor = position;
    while (count < limit && cursor < size) {
        const std::size_t length = matcher.matchLength(bytes + cursor, size - cursor);
        if (length == 0) {
            break;
        }
        cursor += length;
        ++count;
    }
    if (count > 0 && (count < limit || cursor == size)) {
        known = KnownCodePointRun{position, cursor, position, static_cast<std::size_t>(count)};
    }
    return CodePointRun{count, cursor};
}

std::size_t BacktrackingMachine::advanceCodePoints(std::size_t position, Integer count) const
{
    const auto* bytes = reinterpret_cast<const unsigned char*>(subject.data());
    for (Integer advanced = 0; advanced < count; ++advanced) {
        const unsigned char lead = bytes[position];
        position += lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
    }
    return position;
}

std::size_t BacktrackingMachine::previousCodePointStart(std::size_t position) const
{
    const auto* bytes = reinterpret_cast<const unsigned char*>(subject.data());
    do {
        --position;
    } while (isUtf8ContinuationByte(bytes[position]));
    return position;
}

bool BacktrackingMachine::anchorHolds(AnchorKind anchor, std::size_t position) const
{
    const std::size_t size = subject.size();
    switch (anchor) {
    case AnchorKind::StartOfText:
        return position == 0;
    case AnchorKind::EndOfText:
        return position == size;
    case AnchorKind::EndOfTextOrFinalNewline:
        return position == size || (position + 1 == size && subject[position] == '\n');
    case AnchorKind::StartOfLine:
        return position == 0 || subject[position - 1] == '\n';
    case AnchorKind::EndOfLine:
        return position == size || subject[position] == '\n';
    case AnchorKind::WordBoundary:
    case AnchorKind::NotWordBoundary: {
        const bool wordBefore = position > 0 && isWordByte(static_cast<unsigned char>(subject[position - 1]));
        const bool wordAfter = position < size && isWordByte(static_cast<unsigned char>(subject[position]));
        return (wordBefore != wordAfter) == (anchor == AnchorKind::WordBoundary);
    }
    case AnchorKind::UnicodeWordBoundary:
    case AnchorKind::NotUnicodeWordBoundary:
        return (wordCodePointEndsAt(position) != wordCodePointStartsAt(position)) == (anchor == AnchorKind::UnicodeWordBoundary);
    }
    return false;
}

bool BacktrackingMachine::wordCodePointStartsAt(std::size_t position) const
{
    if (position >= subject.size()) {
        return false;
    }
    const auto* bytes = reinterpret_cast<const unsigned char*>(subject.data());
    if (bytes[position] < 0x80) {
        return isWordByte(bytes[position]);
    }
    char32_t codePoint = 0;
    return decodeWellFormedUtf8(bytes + position, subject.size() - position, codePoint) != 0 && isUnicodeWordCodePoint(codePoint);
}

bool BacktrackingMachine::wordCodePointEndsAt(std::size_t position) const
{
    if (position == 0) {
        return false;
    }
    const auto* bytes = reinterpret_cast<const unsigned char*>(subject.data());
    if (bytes[position - 1] < 0x80) {
        return isWordByte(bytes[position - 1]);
    }
    std::size_t start = position - 1;
    while (start > 0 && position - start < 4 && isUtf8ContinuationByte(bytes[start])) {
        --start;
    }
    char32_t codePoint = 0;
    return decodeWellFormedUtf8(bytes + start, subject.size() - start, codePoint) == position - start && isUnicodeWordCodePoint(codePoint);
}

bool BacktrackingMachine::startLookBehindAt(ProgramCounter pc, const Instruction& instruction, std::size_t& position)
{
    const LookBehindSpecification& lookBehind = program->lookBehinds[instruction.operand];
    if (position < lookBehind.minimumLength) {
        return false;
    }
    const std::size_t latest = position - lookBehind.minimumLength;
    const std::size_t earliest = position > lookBehind.maximumLength ? position - lookBehind.maximumLength : 0;
    const auto* bytes = reinterpret_cast<const unsigned char*>(subject.data());
    std::size_t chosen = unsetPosition;
    for (std::size_t candidate = latest + 1; candidate-- > earliest;) {
        if (lookBehind.firstBytes && (candidate >= subject.size() || !lookBehind.firstBytes->contains(bytes[candidate]))) {
            continue;
        }
        if (chosen != unsetPosition) {
            pushAlternative(pc + 1, chosen);
        }
        chosen = candidate;
    }
    if (chosen == unsetPosition) {
        return false;
    }
    position = chosen;
    return true;
}

bool BacktrackingMachine::matchBackReference(const Instruction& instruction, std::size_t& position) const
{
    const std::size_t groupStart = captures[2 * instruction.operand];
    const std::size_t groupEnd = captures[2 * instruction.operand + 1];
    if (groupStart == unsetPosition || groupEnd == unsetPosition || groupEnd < groupStart) {
        return false;
    }
    const std::size_t length = groupEnd - groupStart;
    if (subject.size() - position < length) {
        return false;
    }
    const std::string_view captured = subject.substr(groupStart, length);
    const std::string_view candidate = subject.substr(position, length);
    const bool ignoringCase = instruction.mode != 0;
    const bool equal = ignoringCase ? std::ranges::equal(captured, candidate, [](char left, char right) {
        return toLowerAscii(static_cast<unsigned char>(left)) == toLowerAscii(static_cast<unsigned char>(right));
    })
                                    : captured == candidate;
    if (equal) {
        position += length;
    }
    return equal;
}

bool BacktrackingMachine::digitCountExcludes(std::string_view captured, CaptureConversion conversion, const BigInteger& known)
{
    std::size_t first = conversion == CaptureConversion::SignedDecimal && !captured.empty() && (captured.front() == '+' || captured.front() == '-') ? 1 : 0;
    while (first < captured.size() && captured[first] == '0') {
        ++first;
    }
    const std::uint64_t significantDigits = captured.size() - first;
    const std::uint64_t bits = known.bitLength();
    if (bits == 0) {
        return significantDigits != 0;
    }
    if (conversion == CaptureConversion::Hexadecimal) {
        return significantDigits != (bits + 3) / 4;
    }
    const std::uint64_t fewestDigits = (bits - 1) * 301029 / 1000000 + 1;
    const std::uint64_t mostDigits = bits * 301030 / 1000000 + 1;
    return significantDigits < fewestDigits || significantDigits > mostDigits;
}

EvaluationStatus BacktrackingMachine::readCapturedInteger(std::uint32_t group, CaptureConversion conversion, BigInteger& value)
{
    constexpr std::size_t lengthReadDirectly = 18;
    const std::size_t start = captures[2 * group];
    const std::size_t end = captures[2 * group + 1];
    const std::string_view captured = end >= start ? subject.substr(start, end - start) : std::string_view{};
    const bool hexadecimal = conversion == CaptureConversion::Hexadecimal;
    const auto parse = [&](std::string_view text, BigInteger& parsed) {
        return hexadecimal ? Arithmetic::parseHexadecimal(text, parsed) : Arithmetic::parseDecimal(text, conversion == CaptureConversion::SignedDecimal, parsed);
    };
    if (captured.size() <= lengthReadDirectly) {
        return parse(captured, value);
    }
    ParsedCapture& known = parsedCaptures[group];
    const std::size_t digitsPerStep = hexadecimal ? 7 : 9;
    if (known.start == start && known.conversion == conversion && end != known.end && std::max(end, known.end) - std::min(end, known.end) <= digitsPerStep) {
        const std::size_t step = std::max(end, known.end) - std::min(end, known.end);
        Integer scale = 1;
        for (std::size_t digit = 0; digit < step; ++digit) {
            scale *= hexadecimal ? 16 : 10;
        }
        const bool negative = known.value.isNegative();
        BigInteger magnitude = known.value.absolute();
        if (end < known.end) {
            BigInteger::divideFloored(magnitude, BigInteger(scale), &magnitude, nullptr);
            known.value = negative ? magnitude.negated() : std::move(magnitude);
            known.end = end;
            value = known.value;
            return EvaluationStatus::Valid;
        }
        Integer appended = 0;
        const std::string_view appendedDigits = subject.substr(known.end, end - known.end);
        if ((hexadecimal ? Arithmetic::parseHexadecimal(appendedDigits, appended) : Arithmetic::parseDecimal(appendedDigits, false, appended)) == EvaluationStatus::Valid) {
            std::optional<BigInteger> scaled = BigInteger::product(magnitude, BigInteger(scale));
            std::optional<BigInteger> grown = scaled ? BigInteger::sum(*scaled, BigInteger(appended)) : std::nullopt;
            if (!grown) {
                return EvaluationStatus::IntegerTooLarge;
            }
            known.value = negative ? grown->negated() : std::move(*grown);
            known.end = end;
            value = known.value;
            return EvaluationStatus::Valid;
        }
    }
    if (known.start == start && known.conversion == conversion && known.end == end) {
        value = known.value;
        return EvaluationStatus::Valid;
    }
    const EvaluationStatus status = parse(captured, value);
    if (status == EvaluationStatus::Valid) {
        known.start = start;
        known.end = end;
        known.conversion = conversion;
        known.value = value;
        parsedCapturesAreKnown = true;
    }
    return status;
}

template <bool RecordFailures>
bool BacktrackingMachine::bindCapture(const Instruction& instruction, std::size_t position, ProgramCounter pc)
{
    const VariableIndex variable = instruction.target;
    const std::size_t groupStart = captures[2 * instruction.operand];
    const std::size_t groupEnd = captures[2 * instruction.operand + 1];
    const std::string_view captured = groupEnd >= groupStart ? subject.substr(groupStart, groupEnd - groupStart) : std::string_view{};
    const auto conversion = static_cast<CaptureConversion>(instruction.mode);
    const auto reportFailure = [&](FailureKind kind, EvaluationStatus status) {
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = kind,
                .position = position,
                .pc = pc,
                .constraintFailure = kind == FailureKind::ConstraintRejected ? bindings.lastFailure() : ConstraintFailure{},
                .variable = variable,
                .status = status,
                .observedText = std::string(captured)});
        }
        return false;
    };
    if (conversion == CaptureConversion::Text) {
        if (bindings.isBound(variable)) {
            return bindings.textOf(variable) == captured || reportFailure(FailureKind::CaptureConflict, EvaluationStatus::Valid);
        }
        return bindings.bindText(variable, captured) || reportFailure(FailureKind::ConstraintRejected, EvaluationStatus::Valid);
    }
    Integer narrowValue = 0;
    const EvaluationStatus narrowStatus = conversion == CaptureConversion::Hexadecimal
        ? Arithmetic::parseHexadecimal(captured, narrowValue)
        : Arithmetic::parseDecimal(captured, conversion == CaptureConversion::SignedDecimal, narrowValue);
    if (narrowStatus == EvaluationStatus::Valid) {
        if (bindings.isBound(variable)) {
            const BigInteger& bound = bindings.valueOf(variable);
            return (bound.fitsInteger() && bound.integer() == narrowValue) || reportFailure(FailureKind::CaptureConflict, EvaluationStatus::Valid);
        }
        return bindings.bind(variable, narrowValue) || reportFailure(FailureKind::ConstraintRejected, EvaluationStatus::Valid);
    }
    if (narrowStatus != EvaluationStatus::Overflow) {
        return reportFailure(FailureKind::CaptureNotANumber, narrowStatus);
    }
    if constexpr (!RecordFailures) {
        if (bindings.isBound(variable) && digitCountExcludes(captured, conversion, bindings.valueOf(variable))) {
            return false;
        }
    }
    BigInteger value;
    const EvaluationStatus parsed = readCapturedInteger(instruction.operand, conversion, value);
    if (parsed != EvaluationStatus::Valid) {
        return reportFailure(FailureKind::CaptureNotANumber, parsed);
    }
    if (bindings.isBound(variable)) {
        return bindings.valueOf(variable) == value || reportFailure(FailureKind::CaptureConflict, EvaluationStatus::Valid);
    }
    return bindings.bind(variable, std::move(value)) || reportFailure(FailureKind::ConstraintRejected, EvaluationStatus::Valid);
}

template <bool RecordFailures>
bool BacktrackingMachine::matchExpression(const Instruction& instruction, std::size_t& position, ProgramCounter pc)
{
    const CompiledExpression& expression = program->valueExpressions[instruction.operand];
    if ((expression.dependencies() & ~bindings.boundVariables()) != 0) {
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::ExpressionUnavailable, .position = position, .pc = pc});
        }
        return false;
    }
    const EvaluationStatus status = expression.evaluateText(bindings.values(), expressionText);
    if (status != EvaluationStatus::Valid) {
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::ExpressionError, .position = position, .pc = pc, .status = status});
        }
        return false;
    }
    const std::string_view remaining = subject.substr(position);
    const bool ignoringCase = instruction.mode != 0;
    const auto sameByte = [ignoringCase](char expected, char actual) {
        return ignoringCase ? toLowerAscii(static_cast<unsigned char>(expected)) == toLowerAscii(static_cast<unsigned char>(actual)) : expected == actual;
    };
    if (remaining.size() >= expressionText.size() && std::ranges::equal(expressionText, remaining.substr(0, expressionText.size()), sameByte)) {
        position += expressionText.size();
        return true;
    }
    if constexpr (RecordFailures) {
        const auto mismatch = std::ranges::mismatch(expressionText, remaining, sameByte);
        const auto matchedPrefix = static_cast<std::size_t>(mismatch.in1 - expressionText.begin());
        recordFailure(FailureRecord{.kind = FailureKind::ExpressionMismatch,
            .position = position + matchedPrefix,
            .pc = pc,
            .availableCount = static_cast<Integer>(matchedPrefix),
            .expectedText = expressionText});
    }
    return false;
}

template <bool RecordFailures>
bool BacktrackingMachine::appendCapture(const Instruction& instruction, std::size_t position, ProgramCounter pc)
{
    const VariableIndex list = instruction.target;
    const std::size_t groupStart = captures[2 * instruction.operand];
    const std::size_t groupEnd = captures[2 * instruction.operand + 1];
    const std::string_view captured = groupEnd >= groupStart ? subject.substr(groupStart, groupEnd - groupStart) : std::string_view{};
    const auto conversion = static_cast<CaptureConversion>(instruction.mode);
    if (!listHasRoom<RecordFailures>(list, position, pc)) {
        return false;
    }
    if (conversion == CaptureConversion::Text) {
        bindings.appendText(list, captured);
        return true;
    }
    Integer narrowValue = 0;
    const EvaluationStatus narrowStatus = conversion == CaptureConversion::Hexadecimal
        ? Arithmetic::parseHexadecimal(captured, narrowValue)
        : Arithmetic::parseDecimal(captured, conversion == CaptureConversion::SignedDecimal, narrowValue);
    if (narrowStatus == EvaluationStatus::Valid) {
        bindings.append(list, narrowValue);
        return true;
    }
    BigInteger value;
    const EvaluationStatus parsed = narrowStatus == EvaluationStatus::Overflow ? readCapturedInteger(instruction.operand, conversion, value) : narrowStatus;
    if (parsed != EvaluationStatus::Valid) {
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::CaptureNotANumber, .position = position, .pc = pc, .variable = list, .status = parsed, .observedText = std::string(captured)});
        }
        return false;
    }
    bindings.append(list, std::move(value));
    return true;
}

template <bool RecordFailures>
bool BacktrackingMachine::enterSubroutine(const Instruction& instruction, ProgramCounter& pc, std::size_t position)
{
    const auto refuse = [&](FailureKind kind) {
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = kind, .position = position, .pc = pc});
        }
        return false;
    };
    for (std::size_t frame = currentFrame; frame != noFrame && callFrames[frame].entryPosition == position; frame = callFrames[frame].parent) {
        if (callFrames[frame].group == instruction.operand) {
            return refuse(FailureKind::RecursionWithoutProgress);
        }
    }
    const std::size_t depth = currentFrame == noFrame ? 1 : callFrames[currentFrame].depth + 1;
    if (depth > maximumCallDepth) {
        return refuse(FailureKind::RecursionTooDeep);
    }
    callFrames.push_back(CallFrame{instruction.operand, pc + 1, position, currentFrame, depth, savedFrameRegisters.size()});
    savedFrameRegisters.insert(savedFrameRegisters.end(), captures.begin(), captures.end());
    savedFrameRegisters.insert(savedFrameRegisters.end(), openCaptureStarts.begin(), openCaptureStarts.end());
    savedFrameRegisters.insert(savedFrameRegisters.end(), loopCounters.begin(), loopCounters.end());
    savedFrameRegisters.insert(savedFrameRegisters.end(), loopIterationStarts.begin(), loopIterationStarts.end());
    savedFrameRegisters.insert(savedFrameRegisters.end(), progressMarks.begin(), progressMarks.end());
    savedFrameRegisters.insert(savedFrameRegisters.end(), idleWitnessSerials.begin(), idleWitnessSerials.end());
    registerTrail.push_back(RegisterUndo{RegisterKind::FramePush, 0, 0});
    saveRegister(RegisterKind::CurrentFrame, 0);
    currentFrame = callFrames.size() - 1;
    pc = instruction.target;
    return true;
}

bool BacktrackingMachine::returnFromSubroutine(const Instruction& instruction, ProgramCounter& pc)
{
    if (currentFrame == noFrame || callFrames[currentFrame].group != instruction.operand) {
        return false;
    }
    const CallFrame frame = callFrames[currentFrame];
    const std::uint64_t* saved = savedFrameRegisters.data() + frame.savedRegistersOffset;
    const auto restore = [&](RegisterKind kind, auto& registers) {
        for (std::uint32_t index = 0; index < registers.size(); ++index, ++saved) {
            using Register = std::remove_reference_t<decltype(registers[index])>;
            if (static_cast<std::uint64_t>(registers[index]) != *saved) {
                saveRegister(kind, index);
                registers[index] = static_cast<Register>(*saved);
            }
        }
    };
    restore(RegisterKind::CaptureSlot, captures);
    restore(RegisterKind::OpenCaptureStart, openCaptureStarts);
    restore(RegisterKind::LoopCounter, loopCounters);
    restore(RegisterKind::IterationStart, loopIterationStarts);
    restore(RegisterKind::ProgressMark, progressMarks);
    restore(RegisterKind::IdleWitness, idleWitnessSerials);
    saveRegister(RegisterKind::CurrentFrame, 0);
    currentFrame = frame.parent;
    pc = frame.returnPc;
    return true;
}

template <bool RecordFailures>
bool BacktrackingMachine::countWindowIsKnown(const CountWindow& window, std::size_t position, ProgramCounter pc)
{
    if (window.isKnown()) {
        return true;
    }
    if constexpr (RecordFailures) {
        recordFailure(FailureRecord{.kind = FailureKind::CountUnavailable, .position = position, .pc = pc, .status = window.status});
    }
    return false;
}

template <bool RecordFailures>
bool BacktrackingMachine::appendRepetitionCount(const Instruction& instruction, Integer count, std::size_t position, ProgramCounter pc)
{
    const VariableIndex list = program->counts[instruction.countIndex].appendedList;
    if (list == noVariable || bindings.appendUnlessFull(list, count)) {
        return true;
    }
    if constexpr (RecordFailures) {
        recordFailure(FailureRecord{.kind = FailureKind::ListFull, .position = position, .pc = pc, .availableCount = static_cast<Integer>(bindings.lengthOfList(list)), .variable = list});
    }
    return false;
}

template <bool RecordFailures>
bool BacktrackingMachine::listHasRoom(VariableIndex list, std::size_t position, ProgramCounter pc)
{
    if (!bindings.listIsFull(list)) {
        return true;
    }
    if constexpr (RecordFailures) {
        recordFailure(FailureRecord{.kind = FailureKind::ListFull, .position = position, .pc = pc, .availableCount = static_cast<Integer>(bindings.lengthOfList(list)), .variable = list});
    }
    return false;
}

void BacktrackingMachine::chargeStormIteration()
{
    ++emptyIterationsThisCall;
    if (budgetIsExceeded()) {
        throw MatchBudgetExceeded();
    }
}

Integer BacktrackingMachine::completedAfterEmptyIteration(const Instruction& instruction, Integer completed, Integer owedMinimum, std::size_t position)
{
    const std::uint32_t loop = instruction.operand;
    const IdleIterationProfile& profile = program->idleIterationProfiles[loop];
    IdleIterationWitness& witness = idleIterationWitnesses[loop];
    ++witness.iterationEndsSeen;
    const std::span<const std::size_t> bodyCaptures(captures.data() + profile.firstCaptureSlot, profile.captureSlotCount);
    const std::span<std::size_t> rememberedCaptures(witnessedCaptures.data() + witness.capturesOffset, profile.captureSlotCount);
    const bool previousIterationWasWitnessed = witness.serial != 0 && idleWitnessSerials[loop] == witness.serial && witness.completedIterations == completed;
    const bool iterationChangedNothing = previousIterationWasWitnessed && witness.bindingMark == bindings.mark() && std::ranges::equal(bodyCaptures, rememberedCaptures);
    Integer nowCompleted = completed + 1;
    if (iterationChangedNothing) {
        const bool bodyHasNoOtherPath = !memoActive && witness.iterationEndsSeenBefore + 1 == witness.iterationEndsSeen && witness.choiceCount == choices.size();
        const Integer worthRunning = bodyHasNoOtherPath ? 0 : iterationsWorthRunningAfterIdleOne(profile, instruction.countIndex, position);
        if (owedMinimum - nowCompleted > worthRunning) {
            nowCompleted = owedMinimum - worthRunning;
        }
        witness.changingIterationsInARow = 0;
        witness.pauseLength = 0;
    } else if (previousIterationWasWitnessed && ++witness.changingIterationsInARow == changingIterationsBeforePause) {
        witness.changingIterationsInARow = 0;
        witness.pauseLength = std::clamp(2 * witness.pauseLength, shortestWitnessPause, longestWitnessPause);
        witness.pausedIterations = witness.pauseLength;
        saveRegister(RegisterKind::IdleWitness, loop);
        idleWitnessSerials[loop] = 0;
        return nowCompleted;
    }
    witness.serial = ++lastIdleWitnessSerial;
    witness.completedIterations = nowCompleted;
    witness.bindingMark = bindings.mark();
    witness.choiceCount = choices.size();
    witness.iterationEndsSeenBefore = witness.iterationEndsSeen;
    std::ranges::copy(bodyCaptures, rememberedCaptures.begin());
    saveRegister(RegisterKind::IdleWitness, loop);
    idleWitnessSerials[loop] = witness.serial;
    return nowCompleted;
}

Integer BacktrackingMachine::iterationsWorthRunningAfterIdleOne(const IdleIterationProfile& profile, std::uint32_t countIndex, std::size_t position) const
{
    if (!profile.outcomesAreBounded || !program->countWindowIsSettled(countIndex, bindings.boundVariables())) {
        return unboundedCount;
    }
    const std::uint64_t progressSteps = static_cast<std::uint64_t>(subject.size() - position) + pattern->variables.size() + pattern->constraints.size() + 1;
    const std::uint64_t captureStatesPerStep = profile.captureSlotCount / 2 + 1;
    std::uint64_t iterations = 0;
    if (__builtin_mul_overflow(progressSteps, captureStatesPerStep, &iterations) || iterations >= static_cast<std::uint64_t>(unboundedCount)) {
        return unboundedCount;
    }
    return static_cast<Integer>(iterations);
}

void BacktrackingMachine::pushChoice(ChoicePoint choice)
{
    choice.registerMark = registerTrail.size();
    choice.bindingMark = bindings.mark();
    choices.push_back(choice);
}

void BacktrackingMachine::pushAlternative(ProgramCounter target, std::size_t position)
{
    pushChoice(ChoicePoint{.kind = ChoiceKind::Alternative, .pc = target, .position = position});
}

void BacktrackingMachine::saveRegister(RegisterKind kind, std::uint32_t index)
{
    if (choices.empty()) {
        return;
    }
    std::uint64_t previousValue = 0;
    switch (kind) {
    case RegisterKind::CaptureSlot:
        previousValue = captures[index];
        break;
    case RegisterKind::OpenCaptureStart:
        previousValue = openCaptureStarts[index];
        break;
    case RegisterKind::LoopCounter:
        previousValue = static_cast<std::uint64_t>(loopCounters[index]);
        break;
    case RegisterKind::IterationStart:
        previousValue = loopIterationStarts[index];
        break;
    case RegisterKind::ProgressMark:
        previousValue = progressMarks[index];
        break;
    case RegisterKind::IdleWitness:
        previousValue = idleWitnessSerials[index];
        break;
    case RegisterKind::CurrentFrame:
        previousValue = currentFrame;
        break;
    case RegisterKind::FramePush:
        break;
    }
    registerTrail.push_back(RegisterUndo{kind, index, previousValue});
}

void BacktrackingMachine::undoRegistersTo(std::size_t mark)
{
    while (registerTrail.size() > mark) {
        const RegisterUndo undo = registerTrail.back();
        registerTrail.pop_back();
        switch (undo.kind) {
        case RegisterKind::CaptureSlot:
            captures[undo.index] = undo.previousValue;
            break;
        case RegisterKind::OpenCaptureStart:
            openCaptureStarts[undo.index] = undo.previousValue;
            break;
        case RegisterKind::LoopCounter:
            loopCounters[undo.index] = static_cast<Integer>(undo.previousValue);
            break;
        case RegisterKind::IterationStart:
            loopIterationStarts[undo.index] = undo.previousValue;
            break;
        case RegisterKind::ProgressMark:
            progressMarks[undo.index] = undo.previousValue;
            break;
        case RegisterKind::IdleWitness:
            idleWitnessSerials[undo.index] = undo.previousValue;
            break;
        case RegisterKind::CurrentFrame:
            currentFrame = undo.previousValue;
            break;
        case RegisterKind::FramePush:
            savedFrameRegisters.resize(callFrames.back().savedRegistersOffset);
            callFrames.pop_back();
            break;
        }
    }
}

void BacktrackingMachine::setCapture(std::uint32_t slot, std::size_t value)
{
    saveRegister(RegisterKind::CaptureSlot, slot);
    captures[slot] = value;
}

bool BacktrackingMachine::alreadyVisitedAt(ProgramCounter pc, std::uint32_t memoSlot, std::size_t position)
{
    const std::uint32_t context = program->memoContextOfInstruction[pc];
    if (context == 0) {
        return alreadyVisited(memoSlot, position);
    }
    contextualKey.clear();
    contextualKey.push_back(context);
    contextualKey.push_back(memoSlot);
    contextualKey.push_back(position);
    for (const MemoContextElement& element : program->memoContexts[context]) {
        switch (element.kind) {
        case MemoContextKind::LoopCounter:
            contextualKey.push_back(static_cast<std::uint64_t>(std::min(loopCounters[element.index], element.saturation)));
            break;
        case MemoContextKind::IterationProgress:
            contextualKey.push_back(position > loopIterationStarts[element.index] ? 1 : 0);
            break;
        case MemoContextKind::MarkProgress:
            contextualKey.push_back(position > progressMarks[element.index] ? 1 : 0);
            break;
        }
    }
    return contextualMemo.insertOrFind(contextualKey);
}

bool BacktrackingMachine::alreadyVisited(std::uint32_t memoSlot, std::size_t position)
{
    const std::size_t bit = static_cast<std::size_t>(memoSlot) * (subject.size() + 1) + position;
    std::uint64_t& word = memoVisited[bit >> 6];
    const std::uint64_t mask = std::uint64_t{1} << (bit & 63);
    if (word & mask) {
        return true;
    }
    word |= mask;
    return false;
}

void BacktrackingMachine::activateMemoIfWorthwhile()
{
    if (!program->memoizationAllowed) {
        return;
    }
    std::size_t bitCount = 0;
    if (__builtin_mul_overflow(static_cast<std::size_t>(program->memoSlotCount), subject.size() + 1, &bitCount) || bitCount > memoBitBudget) {
        return;
    }
    memoVisited.assign((bitCount + 63) / 64, 0);
    contextualMemo.clear();
    memoActive = true;
    keysPerSkipList = subject.size() + 2;
    skipListsActive = skipListCount > 0 && keysPerSkipList < std::numeric_limits<std::uint32_t>::max() && skipListCount * keysPerSkipList <= skipListEntryBudget;
    if (!skipListsActive) {
        return;
    }
    descendingSkipLinks.resize(skipListCount * keysPerSkipList);
    for (std::size_t list = 0; list < skipListCount; ++list) {
        const auto listBegin = descendingSkipLinks.begin() + static_cast<std::ptrdiff_t>(list * keysPerSkipList);
        std::iota(listBegin, listBegin + static_cast<std::ptrdiff_t>(keysPerSkipList), std::uint32_t{0});
    }
}

std::uint32_t BacktrackingMachine::latestUnvisitedKey(std::size_t listBase, std::uint32_t key)
{
    std::uint32_t* links = descendingSkipLinks.data() + listBase;
    while (links[key] != key) {
        links[key] = links[links[key]];
        key = links[key];
    }
    return key;
}

void BacktrackingMachine::recordFailure(FailureRecord record)
{
    if (!barrierChoiceIndices.empty() || record.position < report.furthestPosition) {
        return;
    }
    if (record.position > report.furthestPosition || report.records.empty()) {
        report.furthestPosition = record.position;
        report.records.clear();
    }
    if (report.records.size() >= maximumRecordedFailures) {
        return;
    }
    const bool alreadyRecorded = std::ranges::any_of(report.records, [&](const FailureRecord& existing) {
        return existing.kind == record.kind && existing.pc == record.pc && existing.constraintFailure.constraint == record.constraintFailure.constraint;
    });
    if (alreadyRecorded) {
        return;
    }
    record.variables = snapshotVariables();
    report.records.push_back(std::move(record));
}

std::vector<VariableSnapshot> BacktrackingMachine::snapshotVariables() const
{
    std::vector<VariableSnapshot> snapshot;
    for (VariableIndex variable = 0; variable < pattern->variables.size(); ++variable) {
        const bool holdsText = pattern->variables.holdsText(variable);
        if (pattern->variables.isList(variable)) {
            VariableSnapshot list{.variable = variable};
            if (holdsText) {
                const std::vector<std::string_view>& texts = bindings.textListOf(variable);
                list.listSize = texts.size();
                list.textListTail.assign(texts.end() - static_cast<std::ptrdiff_t>(std::min(texts.size(), snapshotListTail)), texts.end());
            } else {
                const std::vector<BigInteger>& integers = bindings.integerListOf(variable);
                list.listSize = integers.size();
                list.integerListTail.assign(integers.end() - static_cast<std::ptrdiff_t>(std::min(integers.size(), snapshotListTail)), integers.end());
            }
            snapshot.push_back(std::move(list));
            continue;
        }
        if (!bindings.isBound(variable)) {
            continue;
        }
        snapshot.push_back(VariableSnapshot{variable,
            holdsText ? BigInteger{} : bindings.valueOf(variable),
            holdsText ? std::string(bindings.textOf(variable)) : std::string{},
            bindings.deducingConstraintOf(variable)});
    }
    return snapshot;
}

}
