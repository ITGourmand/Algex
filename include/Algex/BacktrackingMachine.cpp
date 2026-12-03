#include "Algex/BacktrackingMachine.hpp"

#include <algorithm>
#include <cstring>
#include <limits>
#include <numeric>

namespace Algex {

namespace {

constexpr std::size_t maximumRecordedFailures = 6;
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
    captures.assign(program->captureSlotCount, unsetPosition);
    loopCounters.assign(program->loopCount, 0);
    loopIterationStarts.assign(program->loopCount, 0);
    progressMarks.assign(program->progressRegisterCount, 0);
    bindings.prepare(pattern->constraints, pattern->variables.size());
    onlyFirstByte = pattern->analysis.firstBytes ? pattern->analysis.firstBytes->onlyByte() : std::nullopt;
    knownRuns.assign(program->byteSets.size(), KnownRun{});
    skipListIndexOf.assign(program->instructions.size(), noSkipList);
    skipListCount = 0;
    for (std::size_t pc = 0; pc < program->instructions.size(); ++pc) {
        const Instruction& instruction = program->instructions[pc];
        const bool isGreedyByteRepetition = instruction.opcode == Opcode::RepeatByteSet && static_cast<RepetitionMode>(instruction.mode) == RepetitionMode::Greedy;
        if (isGreedyByteRepetition && program->memoSlots[pc] != noMemoSlot) {
            skipListIndexOf[pc] = skipListCount++;
        }
    }
}

bool BacktrackingMachine::matchWhole(std::string_view text)
{
    beginCall(text);
    requireWholeText = true;
    const PatternAnalysis& analysis = pattern->analysis;
    const bool lengthIsImpossible = text.size() < analysis.minimumLength || (analysis.maximumLength && text.size() > *analysis.maximumLength);
    if (lengthIsImpossible && !recordingFailures) {
        return false;
    }
    return attempt(0);
}

bool BacktrackingMachine::searchFrom(std::string_view text, std::size_t from)
{
    beginCall(text);
    requireWholeText = false;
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
    }
    return false;
}

void BacktrackingMachine::beginCall(std::string_view text)
{
    subject = text;
    backtracksThisCall = 0;
    memoActive = false;
    skipListsActive = false;
    std::ranges::fill(knownRuns, KnownRun{});
    memoActivationThreshold = 256 + 4 * (static_cast<std::uint64_t>(text.size()) + 1);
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
    std::ranges::fill(captures, unsetPosition);
    bindings.reset();
    ProgramCounter pc = 0;
    std::size_t position = start;
    for (;;) {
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
    if (memoActive && program->memoSlots[pc] != noMemoSlot && alreadyVisited(program->memoSlots[pc], position)) {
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
    case Opcode::SaveCapture:
        setCapture(instruction.operand, position);
        ++pc;
        return StepOutcome::Continue;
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
        const CountWindow window = program->resolveCountWindow(instruction.countIndex, bindings.boundVariables(), bindings.valueArray());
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
        const CountWindow window = program->resolveCountWindow(instruction.countIndex, bindings.boundVariables(), bindings.valueArray());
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
            const CountWindow window = program->resolveCountWindow(instruction.countIndex, bindings.boundVariables(), bindings.valueArray());
            if (completed >= window.minimum) {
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
        bool accepted = skipListBase != noSkipList || !(memoActive && continuationSlot != noMemoSlot && alreadyVisited(continuationSlot, end));
        if (accepted && bindsVariable && !bindings.bind(variable, count)) {
            accepted = false;
            if constexpr (RecordFailures) {
                recordFailure(FailureRecord{.kind = FailureKind::ConstraintRejected, .position = end, .pc = choice.pc, .constraintFailure = bindings.lastFailure()});
            }
            bindings.undoTo(choice.bindingMark);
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
    case RegisterKind::LoopCounter:
        previousValue = static_cast<std::uint64_t>(loopCounters[index]);
        break;
    case RegisterKind::IterationStart:
        previousValue = loopIterationStarts[index];
        break;
    case RegisterKind::ProgressMark:
        previousValue = progressMarks[index];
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
        case RegisterKind::LoopCounter:
            loopCounters[undo.index] = static_cast<Integer>(undo.previousValue);
            break;
        case RegisterKind::IterationStart:
            loopIterationStarts[undo.index] = undo.previousValue;
            break;
        case RegisterKind::ProgressMark:
            progressMarks[undo.index] = undo.previousValue;
            break;
        }
    }
}

void BacktrackingMachine::setCapture(std::uint32_t slot, std::size_t value)
{
    saveRegister(RegisterKind::CaptureSlot, slot);
    captures[slot] = value;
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
        if (bindings.isBound(variable)) {
            snapshot.push_back(VariableSnapshot{variable, bindings.valueOf(variable), bindings.deducingConstraintOf(variable)});
        }
    }
    return snapshot;
}

}
