#include "Algex/Explanation.hpp"

#include "Algex/BacktrackingMachine.hpp"
#include "Algex/CompiledPattern.hpp"

#include <format>

namespace Algex {

namespace {

constexpr std::size_t contextRadius = 30;

std::string countOf(Integer count, std::string_view singular, std::string_view plural)
{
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
        return "a word boundary is expected here";
    case AnchorKind::NotWordBoundary:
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
            return std::format("{}: the required repetition count ({}) cannot be reached", fragmentAt(record.pc), record.requiredCount);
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
                countOf(static_cast<Integer>(rest.size()), "character", "characters"),
                quoteForDisplay(rest.substr(0, contextRadius)));
        }
        case FailureKind::LookAroundRejected:
            return std::format("{}: the assertion does not hold", fragmentAt(record.pc));
        }
        return "failure";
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
        return std::format("'{}'", describeByte(static_cast<unsigned char>(subject[position])));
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
                failure.deducedValue);
        }
        return "a condition failed";
    }

    [[nodiscard]] std::string describeUnmeasured(const FailureRecord& record) const
    {
        const Constraint& constraint = pattern.constraints.at(record.incompleteConstraint);
        VariableMask bound = 0;
        for (const VariableSnapshot& snapshot : record.variables) {
            bound |= maskOf(snapshot.variable);
        }
        std::string missing;
        for (VariableIndex variable = 0; variable < pattern.variables.size(); ++variable) {
            if ((constraint.dependencies & maskOf(variable)) != 0 && (bound & maskOf(variable)) == 0) {
                missing += std::format("{}{}", missing.empty() ? "" : ", ", pattern.variables.nameOf(variable));
            }
        }
        return std::format("{} uses {}, never measured on the path taken (an alternative branch not taken?)", constraintLabel(record.incompleteConstraint), missing);
    }

    [[nodiscard]] std::vector<std::string> describeVariables(const std::vector<VariableSnapshot>& snapshots) const
    {
        std::vector<std::string> lines;
        for (const VariableSnapshot& snapshot : snapshots) {
            const std::string& name = pattern.variables.nameOf(snapshot.variable);
            std::string line = pattern.variables.isHidden(snapshot.variable)
                ? std::format("`{}` repeated {} times", name, snapshot.value)
                : std::format("{} = {}", name, snapshot.value);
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

std::string renderContext(std::string_view subject, std::size_t position)
{
    const std::size_t first = position > contextRadius ? position - contextRadius : 0;
    const std::size_t last = std::min(subject.size(), position + contextRadius);
    std::string rendered = first > 0 ? "…" : "";
    for (std::size_t index = first; index < last; ++index) {
        if (index == position) {
            rendered += "▸";
        }
        rendered += describeByte(static_cast<unsigned char>(subject[index]));
    }
    if (position >= last) {
        rendered += "▸";
    }
    if (last < subject.size()) {
        rendered += "…";
    }
    return rendered;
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
        explanation.reasons.push_back(describer.describe(record));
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
            variables += std::format("{}{} = {}", variables.empty() ? "" : ", ", variable.name, variable.value);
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
    std::string text = std::format("✗ {} does not match — blocked at position {}\n  {}\n", quoteForDisplay(subject.substr(0, 80)), blockedAt, renderContext(subject, blockedAt));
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
