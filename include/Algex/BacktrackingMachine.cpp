#include "Algex/BacktrackingMachine.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <numeric>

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
constexpr std::size_t maximumCallDepth = 100'000;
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

void BacktrackingMachine::load(std::shared_ptr<const CompiledPattern> compiledPattern, MatchLimits matchLimits)
{
    limits = matchLimits;
    if (pattern.get() == compiledPattern.get()) {
        return;
    }
    pattern = std::move(compiledPattern);
    program = &pattern->program;
    anchoredForwardDfa.reset();
    unanchoredForwardDfa.reset();
    unanchoredReverseDfa.reset();
    matchStartsValid = false;
    preferDfa = false;
    captures.assign(program->captureSlotCount, unsetPosition);
    openCaptureStarts.assign(program->captureSlotCount / 2, unsetPosition);
    loopCounters.assign(program->loopCount, 0);
    loopIterationStarts.assign(program->loopCount, 0);
    progressMarks.assign(program->progressRegisterCount, 0);
    bindings.prepare(pattern->constraints, pattern->variables);
    onlyFirstByte = pattern->analysis.firstBytes ? pattern->analysis.firstBytes->onlyByte() : std::nullopt;
    knownRuns.assign(program->byteSets.size(), KnownRun{});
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
    beginCall(text);
    requireWholeText = true;
    const PatternAnalysis& analysis = pattern->analysis;
    const bool lengthIsImpossible = text.size() < analysis.minimumLength || (analysis.maximumLength && text.size() > *analysis.maximumLength);
    if (lengthIsImpossible && !recordingFailures) {
        return false;
    }
    if (dfaPreferred()) {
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

bool BacktrackingMachine::searchFrom(std::string_view text, std::size_t from, bool needsCaptures, bool continuesPreviousSearch)
{
    beginCall(text);
    requireWholeText = false;
    if (from > text.size()) {
        return false;
    }
    if (dfaPreferred()) {
        if (const std::optional<bool> found = searchWithDfa(text, from, needsCaptures, continuesPreviousSearch)) {
            return *found;
        }
    }
    std::size_t start = from;
    while (start <= text.size()) {
        const auto candidate = nextCandidateStart(start);
        if (!candidate) {
            return false;
        }
        if (attempt(*candidate)) {
            return true;
        }
        start = *candidate + 1;
        if (!dfaPreferred() && vmWorkIsExcessive(start - from) && pattern->forwardNfa() != nullptr) {
            preferDfa = true;
            if (const std::optional<bool> found = searchWithDfa(text, start, needsCaptures, false)) {
                return *found;
            }
        }
    }
    return false;
}

std::optional<bool> BacktrackingMachine::searchWithDfa(std::string_view text, std::size_t from, bool needsCaptures, bool continuesPreviousSearch)
{
    const bool startsKnown = continuesPreviousSearch && matchStartsValid && from >= matchStartsFrom;
    if (!startsKnown) {
        const DfaVerdict verdict = searchDfa().containsMatch(text, from);
        if (verdict == DfaVerdict::GaveUp) {
            return std::nullopt;
        }
        if (verdict == DfaVerdict::Rejected) {
            return false;
        }
        if (!needsCaptures && pattern->forwardNfa()->exactForSearch) {
            return true;
        }
    }
    if (pattern->reverseNfa() == nullptr || pattern->analysis.anchoredAtTextStart) {
        return std::nullopt;
    }
    if (!startsKnown) {
        matchStartsValid = matchStartsDfa().markMatchStarts(text, from, matchStarts);
        matchStartsFrom = from;
    }
    if (!matchStartsValid) {
        return std::nullopt;
    }
    for (auto start = nextMarkedStart(from); start; start = nextMarkedStart(*start + 1)) {
        if (attempt(*start)) {
            return true;
        }
    }
    return false;
}

bool BacktrackingMachine::vmWorkIsExcessive(std::size_t bytesCovered) const
{
    return stepsThisCall + backtracksThisCall > dfaSwitchWorkBase + dfaSwitchWorkPerByte * static_cast<std::uint64_t>(bytesCovered);
}

void BacktrackingMachine::beginCall(std::string_view text)
{
    subject = text;
    backtracksThisCall = 0;
    stepsThisCall = 0;
    memoActive = false;
    skipListsActive = false;
    std::ranges::fill(knownRuns, KnownRun{});
    memoActivationThreshold = memoActivationBase + memoActivationPerByte * (static_cast<std::uint64_t>(text.size()) + 1);
    report = FailureReport{};
}

bool BacktrackingMachine::attempt(std::size_t start)
{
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
    ProgramCounter pc = 0;
    std::size_t position = start;
    for (;;) {
        ++stepsThisCall;
        const StepOutcome outcome = step<RecordFailures>(pc, position);
        if (outcome == StepOutcome::Continue) {
            continue;
        }
        if (outcome == StepOutcome::Accept) {
            captures[0] = start;
            captures[1] = position;
            return true;
        }
        if (!backtrack<RecordFailures>(pc, position)) {
            return false;
        }
    }
}

template <bool RecordFailures>
BacktrackingMachine::StepOutcome BacktrackingMachine::step(ProgramCounter& pc, std::size_t& position)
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
    case Opcode::RepeatLiteral: {
        const CountWindow window = program->resolveCountWindow(instruction.countIndex, bindings.boundVariables(), bindings.values());
        if (!countWindowIsKnown<RecordFailures>(window, position, pc)) {
            return StepOutcome::Fail;
        }
        if (window.minimum > window.maximum) {
            if constexpr (RecordFailures) {
                recordFailure(FailureRecord{.kind = FailureKind::RepetitionCountUnreachable, .position = position, .pc = pc, .requiredCount = window.minimum});
            }
            return StepOutcome::Fail;
        }
        const auto available = static_cast<Integer>(measureRun(instruction, position, window.maximum));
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
        ChoicePoint retry{.kind = ChoiceKind::RetryRepetition, .pc = pc, .position = position};
        switch (static_cast<RepetitionMode>(instruction.mode)) {
        case RepetitionMode::Greedy:
            retry.nextCount = available;
            retry.lastCount = window.minimum;
            retry.countStep = -1;
            break;
        case RepetitionMode::Lazy:
            retry.nextCount = window.minimum;
            retry.lastCount = available;
            retry.countStep = +1;
            break;
        case RepetitionMode::Possessive:
            retry.nextCount = available;
            retry.lastCount = available;
            retry.countStep = -1;
            break;
        }
        pushChoice(retry);
        return advanceRepetition<RecordFailures>(pc, position) ? StepOutcome::Continue : StepOutcome::Fail;
    }
    case Opcode::LoopStart:
        saveRegister(RegisterKind::LoopCounter, instruction.operand);
        loopCounters[instruction.operand] = 0;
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
                .availableCount = completed});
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
        if (position == loopIterationStarts[loop]) {
            const CountWindow window = program->resolveCountWindow(instruction.countIndex, bindings.boundVariables(), bindings.values());
            if (!window.isKnown() || completed >= window.minimum) {
                return StepOutcome::Fail;
            }
        }
        saveRegister(RegisterKind::LoopCounter, loop);
        loopCounters[loop] = completed + 1;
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
        appendRepetitionCount(instruction, loopCounters[instruction.operand]);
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
        if (isLookBehind(kind)) {
            if (position < instruction.countIndex) {
                return StepOutcome::Fail;
            }
            position -= instruction.countIndex;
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
        if (limits.maximumBacktracks != 0 && backtracksThisCall > limits.maximumBacktracks) {
            throw MatchBudgetExceeded();
        }
        if constexpr (!RecordFailures) {
            if (backtracksThisCall == memoActivationThreshold) {
                activateMemoIfWorthwhile();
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
bool BacktrackingMachine::advanceRepetition(ProgramCounter& pc, std::size_t& position)
{
    ChoicePoint& choice = choices.back();
    const Instruction& instruction = program->instructions[choice.pc];
    const VariableIndex variable = program->counts[instruction.countIndex].countVariable;
    const bool bindsVariable = variable != noVariable && !bindings.isBound(variable);
    const std::size_t unitLength = instruction.opcode == Opcode::RepeatLiteral ? program->literals[instruction.operand].size() : 1;
    const std::uint32_t continuationSlot = program->memoSlots[choice.pc] == noMemoSlot ? noMemoSlot : program->memoSlots[choice.pc] + 1;
    const std::size_t skipListIndex = skipListsActive ? skipListIndexOf[choice.pc] : noSkipList;
    const std::size_t skipListBase = skipListIndex == noSkipList ? noSkipList : skipListIndex * keysPerSkipList;
    for (;;) {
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
        const std::size_t end = choice.position + static_cast<std::size_t>(count) * unitLength;
        bool accepted = skipListBase != noSkipList || !(memoActive && continuationSlot != noMemoSlot && alreadyVisitedAt(choice.pc, continuationSlot, end));
        if (accepted && bindsVariable && !bindings.bind(variable, count)) {
            accepted = false;
            if constexpr (RecordFailures) {
                recordFailure(FailureRecord{.kind = FailureKind::ConstraintRejected, .position = end, .pc = choice.pc, .constraintFailure = bindings.lastFailure()});
            }
            bindings.undoTo(choice.bindingMark);
        }
        if (accepted) {
            appendRepetitionCount(instruction, count);
            if (instruction.captureGroup != 0 && count > 0) {
                setCapture(2 * instruction.captureGroup, end - unitLength);
                setCapture(2 * instruction.captureGroup + 1, end);
            }
            pc = choice.pc + 1;
            position = end;
            if (isLastCandidate) {
                choices.pop_back();
            } else {
                choice.nextCount += choice.countStep;
            }
            return true;
        }
        if (isLastCandidate) {
            choices.pop_back();
            return false;
        }
        choice.nextCount += choice.countStep;
    }
}

std::optional<std::size_t> BacktrackingMachine::nextMarkedStart(std::size_t from) const
{
    const std::size_t size = subject.size();
    if (from > size) {
        return std::nullopt;
    }
    std::size_t wordIndex = from / 64;
    std::uint64_t word = matchStarts[wordIndex] & (~std::uint64_t{0} << (from % 64));
    while (word == 0) {
        if (++wordIndex >= matchStarts.size()) {
            return std::nullopt;
        }
        word = matchStarts[wordIndex];
    }
    const std::size_t position = wordIndex * 64 + static_cast<std::size_t>(std::countr_zero(word));
    return position <= size ? std::optional<std::size_t>{position} : std::nullopt;
}

bool BacktrackingMachine::dfaPreferred()
{
    if (recordingFailures) {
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
    if (!analysis.requiredPrefix.empty()) {
        const std::size_t found = subject.find(analysis.requiredPrefix, from);
        return found == std::string_view::npos ? std::nullopt : std::optional<std::size_t>{found};
    }
    if (onlyFirstByte) {
        const void* found = std::memchr(subject.data() + from, *onlyFirstByte, size - from);
        return found ? std::optional<std::size_t>{static_cast<std::size_t>(static_cast<const char*>(found) - subject.data())} : std::nullopt;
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
    std::size_t count = 0;
    while (count < capacity && set.contains(bytes[count])) {
        ++count;
        if (position + count == known.start && known.end > known.start) {
            known.start = position;
            return std::min(capacity, known.end - position);
        }
    }
    const bool reachedTrueEnd = count < capacity || position + count == subject.size();
    if (count > 0 && reachedTrueEnd) {
        known = KnownRun{position, position + count};
    }
    return count;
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
    }
    return false;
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
    Integer value = 0;
    const EvaluationStatus parsed = conversion == CaptureConversion::Hexadecimal
        ? Arithmetic::parseHexadecimal(captured, value)
        : Arithmetic::parseDecimal(captured, conversion == CaptureConversion::SignedDecimal, value);
    if (parsed != EvaluationStatus::Valid) {
        return reportFailure(FailureKind::CaptureNotANumber, parsed);
    }
    if (bindings.isBound(variable)) {
        return bindings.valueOf(variable) == value || reportFailure(FailureKind::CaptureConflict, EvaluationStatus::Valid);
    }
    return bindings.bind(variable, value) || reportFailure(FailureKind::ConstraintRejected, EvaluationStatus::Valid);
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
    if (conversion == CaptureConversion::Text) {
        bindings.appendText(list, captured);
        return true;
    }
    Integer value = 0;
    const EvaluationStatus parsed = conversion == CaptureConversion::Hexadecimal
        ? Arithmetic::parseHexadecimal(captured, value)
        : Arithmetic::parseDecimal(captured, conversion == CaptureConversion::SignedDecimal, value);
    if (parsed != EvaluationStatus::Valid) {
        if constexpr (RecordFailures) {
            recordFailure(FailureRecord{.kind = FailureKind::CaptureNotANumber, .position = position, .pc = pc, .variable = list, .status = parsed, .observedText = std::string(captured)});
        }
        return false;
    }
    bindings.append(list, value);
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

void BacktrackingMachine::appendRepetitionCount(const Instruction& instruction, Integer count)
{
    const VariableIndex list = program->counts[instruction.countIndex].appendedList;
    if (list != noVariable) {
        bindings.append(list, count);
    }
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
                const std::vector<Integer>& integers = bindings.integerListOf(variable);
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
            holdsText ? 0 : bindings.valueOf(variable),
            holdsText ? std::string(bindings.textOf(variable)) : std::string{},
            bindings.deducingConstraintOf(variable)});
    }
    return snapshot;
}

}
