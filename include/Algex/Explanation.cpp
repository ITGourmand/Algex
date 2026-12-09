#include "Algex/Explanation.hpp"

#include "Algex/BacktrackingMachine.hpp"
#include "Algex/CompiledPattern.hpp"
#include "Algex/TextOffsets.hpp"

#include <algorithm>
#include <format>

namespace Algex {

namespace {

constexpr std::size_t contextRadius = 30;

std::string abbreviatedNumber(std::string_view digits)
{
    constexpr std::size_t keptOnEachSide = 12;
    if (digits.size() <= 3 * keptOnEachSide) {
        return std::string(digits);
    }
    const std::size_t digitCount = digits.size() - (digits.starts_with('-') || digits.starts_with('+') ? 1 : 0);
    return std::format("{}…{} ({} digits)", digits.substr(0, keptOnEachSide), digits.substr(digits.size() - keptOnEachSide), digitCount);
}

std::string abbreviatedNumber(const BigInteger& value)
{
    return abbreviatedNumber(value.toDecimal());
}

std::string countOf(Integer count, std::string_view singular, std::string_view plural)
{
    if (count == unboundedCount) {
        return std::format("more than 9,223,372,036,854,775,806 {}", plural);
    }
    return std::format("{} {}", count, count > 1 ? plural : singular);
}

std::string_view describeAnchorExpectation(AnchorKind anchor)
{
    switch (anchor) {
    case AnchorKind::StartOfText:
        return "the start of the text is expected here";
    case AnchorKind::EndOfText:
        return "the end of the text is expected here";
    case AnchorKind::EndOfTextOrFinalNewline:
        return "the end of the text (or a final \\n) is expected here";
    case AnchorKind::StartOfLine:
        return "a line start is expected here";
    case AnchorKind::EndOfLine:
        return "a line end is expected here";
    case AnchorKind::WordBoundary:
    case AnchorKind::UnicodeWordBoundary:
        return "a word boundary is expected here";
    case AnchorKind::NotWordBoundary:
    case AnchorKind::NotUnicodeWordBoundary:
        return "no word boundary may occur here";
    }
    return "anchor not satisfied";
}

class FailureDescriber {
public:
    FailureDescriber(std::string_view subject, const CompiledPattern& pattern)
        : subject(subject)
        , pattern(pattern)
        , program(pattern.program)
    {
    }

    [[nodiscard]] ExplanationDetail describe(const FailureRecord& record) const
    {
        return ExplanationDetail{reasonFor(record), describeVariables(record.variables)};
    }

private:
    [[nodiscard]] std::string reasonFor(const FailureRecord& record) const
    {
        const Instruction& instruction = program.instructions[record.pc];
        switch (record.kind) {
        case FailureKind::UnexpectedInput:
            return std::format("{} expects {}, found {}", fragmentAt(record.pc), expectedBy(instruction, record.availableCount), foundAt(record.position));
        case FailureKind::MissingRepetitions:
            return std::format("{} needs {} of {}, only {} here",
                fragmentAt(record.pc),
                countOf(record.requiredCount, "repetition", "repetitions"),
                expectedBy(instruction),
                countOf(record.availableCount, "available", "available"));
        case FailureKind::RepetitionCountUnreachable:
            if (record.availableCount < 0) {
                return std::format("{}: the repetition count would be negative ({})", fragmentAt(record.pc), record.availableCount);
            }
            return std::format("{}: at least {} and at most {} repetitions, which is impossible", fragmentAt(record.pc), record.requiredCount, record.availableCount);
        case FailureKind::AnchorNotSatisfied:
            return std::format("{}: {}", fragmentAt(record.pc), describeAnchorExpectation(static_cast<AnchorKind>(instruction.mode)));
        case FailureKind::BackReferenceMismatch:
            return std::format("{}: the text does not repeat what group {} captured", fragmentAt(record.pc), instruction.operand);
        case FailureKind::ConstraintRejected:
            return describeConstraintFailure(record.constraintFailure);
        case FailureKind::UnmeasuredVariables:
            return describeUnmeasured(record);
        case FailureKind::UnconsumedText: {
            const std::string_view rest = subject.substr(record.position);
            return std::format("the pattern ended with {} left: {}",
                countOf(static_cast<Integer>(countCharacters(rest)), "character", "characters"),
                quoteForDisplay(rest.substr(0, contextRadius)));
        }
        case FailureKind::LookAroundRejected:
            return std::format("{}: the assertion does not hold", fragmentAt(record.pc));
        case FailureKind::CaptureNotANumber:
            return describeUnreadableNumber(record, instruction);
        case FailureKind::CaptureConflict:
            return describeCaptureConflict(record);
        case FailureKind::ExpressionUnavailable:
            return std::format("{} uses {}, not read yet on the path taken", fragmentAt(record.pc), unboundVariablesOf(program.valueExpressions[instruction.operand].dependencies(), record));
        case FailureKind::ExpressionError:
            return std::format("{} cannot be computed: {}", fragmentAt(record.pc), Arithmetic::describe(record.status));
        case FailureKind::ExpressionMismatch: {
            const std::string expected = quoteForDisplay(truncatedForDisplay(record.expectedText));
            if (record.availableCount == 0) {
                return std::format("{} expects {}, found {}", fragmentAt(record.pc), expected, foundAt(record.position));
            }
            const auto mismatchByte = static_cast<unsigned char>(record.expectedText[static_cast<std::size_t>(record.availableCount)]);
            return std::format("{} expects {}, found {} instead of '{}'", fragmentAt(record.pc), expected, foundAt(record.position), describeByte(mismatchByte));
        }
        case FailureKind::CountUnavailable:
            return describeUnavailableCount(record, instruction);
        case FailureKind::RecursionWithoutProgress:
            return std::format("{} would enter {} again without consuming anything (left recursion)", fragmentAt(record.pc), describeCalledGroup(instruction.operand));
        case FailureKind::RecursionTooDeep:
            return std::format("{}: recursion deeper than 100000 levels", fragmentAt(record.pc));
        case FailureKind::EmptyListPopped:
            return std::format("{}: the list {} is empty, nothing to pop", fragmentAt(record.pc), pattern.variables.nameOf(record.variable));
        case FailureKind::ListFull:
            return std::format("{}: the list {} already holds {} values, the most a text of this size allows", fragmentAt(record.pc), pattern.variables.nameOf(record.variable), record.availableCount);
        }
        return "failure";
    }

    [[nodiscard]] std::string describeUnavailableCount(const FailureRecord& record, const Instruction& instruction) const
    {
        if (record.status != EvaluationStatus::Valid) {
            return std::format("{}: the count cannot be computed: {}", fragmentAt(record.pc), Arithmetic::describe(record.status));
        }
        const CountSpecification& count = program.counts[instruction.countIndex];
        VariableMask dependencies = 0;
        for (const auto& expression : {count.minimumExpression, count.maximumExpression}) {
            if (expression) {
                dependencies |= program.boundExpressions[*expression].dependencies();
            }
        }
        return std::format("{}: the count uses {}, not known yet when the quantifier is reached", fragmentAt(record.pc), unboundVariablesOf(dependencies, record));
    }

    [[nodiscard]] std::string describeCalledGroup(std::uint32_t group) const
    {
        if (group == 0) {
            return "the whole pattern";
        }
        const std::string& name = pattern.syntax.captureGroupNames[group];
        return name.empty() ? std::format("group {}", group) : std::format("the group `{}`", name);
    }

    [[nodiscard]] std::string describeUnreadableNumber(const FailureRecord& record, const Instruction& instruction) const
    {
        const std::string read = quoteForDisplay(truncatedForDisplay(record.observedText));
        if (record.status == EvaluationStatus::IntegerTooLarge) {
            return std::format("{} read {}, an {}", fragmentAt(record.pc), read, Arithmetic::describe(record.status));
        }
        const std::string_view expected = describeConversion(static_cast<CaptureConversion>(instruction.mode));
        return std::format("{} read {}, which is not {} {}", fragmentAt(record.pc), read, expected.starts_with('i') ? "an" : "a", expected);
    }

    [[nodiscard]] std::string describeCaptureConflict(const FailureRecord& record) const
    {
        const std::string& name = pattern.variables.nameOf(record.variable);
        const bool holdsText = pattern.variables.holdsText(record.variable);
        const std::string read = holdsText ? quoteForDisplay(truncatedForDisplay(record.observedText)) : abbreviatedNumber(record.observedText);
        const auto known = std::ranges::find(record.variables, record.variable, &VariableSnapshot::variable);
        if (known == record.variables.end()) {
            return std::format("{} read {}, which differs from {}", fragmentAt(record.pc), read, name);
        }
        const std::string value = holdsText ? quoteForDisplay(truncatedForDisplay(known->text)) : abbreviatedNumber(known->value);
        const std::string origin = known->deducedBy != noConstraint ? std::format(" (deduced from {})", constraintLabel(known->deducedBy)) : std::string(" already");
        return std::format("{} read {}, but {} = {}{}", fragmentAt(record.pc), read, name, value, origin);
    }

    [[nodiscard]] std::string unboundVariablesOf(VariableMask dependencies, const FailureRecord& record) const
    {
        VariableMask bound = 0;
        for (const VariableSnapshot& snapshot : record.variables) {
            bound |= maskOf(snapshot.variable);
        }
        std::string missing;
        for (VariableIndex variable = 0; variable < pattern.variables.size(); ++variable) {
            if ((dependencies & maskOf(variable)) != 0 && (bound & maskOf(variable)) == 0) {
                missing += std::format("{}{}", missing.empty() ? "" : ", ", pattern.variables.nameOf(variable));
            }
        }
        return missing;
    }

    [[nodiscard]] static std::string describeListTail(const VariableSnapshot& snapshot)
    {
        std::string elements;
        const std::size_t shown = snapshot.integerListTail.size() + snapshot.textListTail.size();
        if (shown < snapshot.listSize) {
            elements = "…";
        }
        for (const BigInteger& element : snapshot.integerListTail) {
            elements += std::format("{}{}", elements.empty() ? "" : ", ", abbreviatedNumber(element));
        }
        for (const std::string& element : snapshot.textListTail) {
            elements += std::format("{}{}", elements.empty() ? "" : ", ", quoteForDisplay(truncatedForDisplay(element)));
        }
        const std::string size = shown < snapshot.listSize ? std::format(" ({} values)", snapshot.listSize) : std::string();
        return std::format("[{}]{}", elements, size);
    }

    [[nodiscard]] static std::string_view truncatedForDisplay(std::string_view text)
    {
        return text.substr(0, contextRadius * 2);
    }

    [[nodiscard]] std::string fragmentAt(ProgramCounter pc) const
    {
        return std::format("`{}`", pattern.textOf(program.sourceNodes[pc]));
    }

    [[nodiscard]] std::string expectedBy(const Instruction& instruction, Integer matchedPrefix = 0) const
    {
        if (instruction.opcode == Opcode::MatchLiteral && matchedPrefix > 0) {
            return std::format("'{}'", describeByte(static_cast<unsigned char>(program.literals[instruction.operand][static_cast<std::size_t>(matchedPrefix)])));
        }
        switch (instruction.opcode) {
        case Opcode::MatchByte:
            return std::format("'{}'", describeByte(static_cast<unsigned char>(instruction.operand)));
        case Opcode::MatchByteSet:
        case Opcode::RepeatByteSet:
            return program.byteSets[instruction.operand].describe();
        case Opcode::MatchCodePointSet:
        case Opcode::RepeatCodePointSet:
            return program.codePointMatchers[instruction.operand].members().describe();
        case Opcode::MatchLiteral:
        case Opcode::RepeatLiteral:
            return quoteForDisplay(program.literals[instruction.operand]);
        case Opcode::MatchLiteralIgnoringCase:
            return std::format("{} (ignoring case)", quoteForDisplay(program.literals[instruction.operand]));
        default:
            return "something else";
        }
    }

    [[nodiscard]] std::string foundAt(std::size_t position) const
    {
        if (position >= subject.size()) {
            return "the end of the text";
        }
        return std::format("'{}'", describeCharacterAt(subject, position));
    }

    [[nodiscard]] std::string constraintLabel(ConstraintIndex index) const
    {
        const Constraint& constraint = pattern.constraints.at(index);
        if (constraint.kind == ConstraintKind::Condition) {
            return std::format("`{}`", constraint.description);
        }
        return std::format("`{}`", pattern.variables.nameOf(constraint.countVariable));
    }

    [[nodiscard]] std::string describeConstraintFailure(const ConstraintFailure& failure) const
    {
        if (failure.constraint == noConstraint) {
            return "a condition failed";
        }
        const Constraint& constraint = pattern.constraints.at(failure.constraint);
        switch (failure.reason) {
        case ConstraintFailureReason::EvaluatedFalse:
            switch (constraint.kind) {
            case ConstraintKind::Condition:
                return std::format("the condition `{}` is false", constraint.description);
            case ConstraintKind::CountDefinition:
                return std::format("{} must repeat exactly {} times", constraintLabel(failure.constraint), constraint.description);
            case ConstraintKind::CountLowerBound:
                return std::format("{} must repeat at least {} times", constraintLabel(failure.constraint), constraint.description);
            case ConstraintKind::CountUpperBound:
                return std::format("{} must repeat at most {} times", constraintLabel(failure.constraint), constraint.description);
            }
            break;
        case ConstraintFailureReason::EvaluationError:
            return std::format("{} cannot be computed: {}", constraintLabel(failure.constraint), Arithmetic::describe(failure.status));
        case ConstraintFailureReason::NoIntegerSolution:
            return std::format("no integer value satisfies {}", constraintLabel(failure.constraint));
        case ConstraintFailureReason::NegativeSolution:
            return std::format("{} would force {} = {}, but variables are natural numbers (≥ 0)",
                constraintLabel(failure.constraint),
                pattern.variables.nameOf(failure.deducedVariable),
                abbreviatedNumber(failure.deducedValue));
        }
        return "a condition failed";
    }

    [[nodiscard]] std::string describeUnmeasured(const FailureRecord& record) const
    {
        const Constraint& constraint = pattern.constraints.at(record.incompleteConstraint);
        return std::format("{} uses {}, never measured or read on the path taken (an alternative branch not taken?)",
            constraintLabel(record.incompleteConstraint),
            unboundVariablesOf(constraint.dependencies, record));
    }

    [[nodiscard]] std::vector<std::string> describeVariables(const std::vector<VariableSnapshot>& snapshots) const
    {
        std::vector<std::string> lines;
        for (const VariableSnapshot& snapshot : snapshots) {
            const std::string& name = pattern.variables.nameOf(snapshot.variable);
            std::string line;
            if (pattern.variables.isList(snapshot.variable)) {
                line = std::format("{} = {}", name, describeListTail(snapshot));
            } else if (pattern.variables.isHidden(snapshot.variable)) {
                line = std::format("`{}` repeated {} times", name, abbreviatedNumber(snapshot.value));
            } else if (pattern.variables.holdsText(snapshot.variable)) {
                line = std::format("{} = {}", name, quoteForDisplay(truncatedForDisplay(snapshot.text)));
            } else {
                line = std::format("{} = {}", name, abbreviatedNumber(snapshot.value));
            }
            if (snapshot.deducedBy != noConstraint) {
                line += std::format(" (deduced from {})", constraintLabel(snapshot.deducedBy));
            }
            lines.push_back(std::move(line));
        }
        return lines;
    }

    std::string_view subject;
    const CompiledPattern& pattern;
    const Program& program;
};

std::size_t characterBoundaryAtOrBefore(std::string_view text, std::size_t position)
{
    for (int step = 0; step < 3 && position > 0 && position < text.size() && (static_cast<unsigned char>(text[position]) & 0xC0) == 0x80; ++step) {
        --position;
    }
    return position;
}

std::string renderContext(std::string_view subject, std::size_t position)
{
    const std::size_t first = characterBoundaryAtOrBefore(subject, position > contextRadius ? position - contextRadius : 0);
    const std::size_t last = characterBoundaryAtOrBefore(subject, std::min(subject.size(), position + contextRadius));
    const std::size_t marker = std::clamp(position, first, std::max(first, last));
    return std::format("{}{}▸{}{}", first > 0 ? "…" : "", displayText(subject.substr(first, marker - first)), displayText(subject.substr(marker, last > marker ? last - marker : 0)),
        last < subject.size() ? "…" : "");
}

}

Explanation Explanation::ofSuccess(std::string_view subject, Match match)
{
    Explanation explanation;
    explanation.subject = std::string(subject);
    explanation.match = std::move(match);
    return explanation;
}

Explanation Explanation::ofFailure(std::string_view subject, const CompiledPattern& pattern, const FailureReport& report)
{
    Explanation explanation;
    explanation.subject = std::string(subject);
    explanation.blockedAt = report.furthestPosition;
    const FailureDescriber describer(subject, pattern);
    for (const FailureRecord& record : report.records) {
        ExplanationDetail detail = describer.describe(record);
        if (std::ranges::none_of(explanation.reasons, [&](const ExplanationDetail& known) { return known.reason == detail.reason && known.variableLines == detail.variableLines; })) {
            explanation.reasons.push_back(std::move(detail));
        }
    }
    if (explanation.reasons.empty()) {
        explanation.reasons.push_back(ExplanationDetail{"no path through the pattern can match", {}});
    }
    return explanation;
}

std::string Explanation::summary() const
{
    if (match) {
        std::string variables;
        for (const VariableValue& variable : match->variables()) {
            variables += std::format("{}{}", variables.empty() ? "" : ", ", variable.describe());
        }
        return variables.empty() ? "matches" : std::format("matches: {}", variables);
    }
    return std::format("no match: {}", reasons.front().reason);
}

std::string Explanation::toText() const
{
    if (match) {
        return std::format("✓ {} {}\n", quoteForDisplay(subject), summary());
    }
    std::string text = std::format("✗ {} does not match — blocked at position {}\n  {}\n", quoteForDisplay(subject.substr(0, characterBoundaryAtOrBefore(subject, std::min<std::size_t>(subject.size(), 80)))), countCharacters(std::string_view(subject).substr(0, blockedAt)), renderContext(subject, blockedAt));
    for (const ExplanationDetail& detail : reasons) {
        text += std::format("  • {}\n", detail.reason);
        if (detail.variableLines.empty()) {
            continue;
        }
        std::string variables;
        for (const std::string& line : detail.variableLines) {
            variables += std::format("{}{}", variables.empty() ? "" : ", ", line);
        }
        text += std::format("    with {}\n", variables);
    }
    return text;
}

}
