#include "Algex/Pattern.hpp"

#include "Algex/BacktrackingMachine.hpp"
#include "Algex/CompiledPattern.hpp"

namespace Algex {

namespace {

BacktrackingMachine& machineFor(const std::shared_ptr<const CompiledPattern>& compiled, MatchLimits limits)
{
    thread_local BacktrackingMachine machine;
    machine.load(compiled, limits);
    machine.setFailureRecording(false);
    return machine;
}

Match matchFrom(std::string_view text, const BacktrackingMachine& machine, const std::shared_ptr<const CompiledPattern>& compiled)
{
    const VariableBindings& bindings = machine.variableBindings();
    std::vector<VariableValue> variables;
    for (VariableIndex variable = 0; variable < compiled->variables.size(); ++variable) {
        const std::string& name = compiled->variables.nameOf(variable);
        if (compiled->variables.isList(variable)) {
            if (compiled->variables.holdsText(variable)) {
                const std::vector<std::string_view>& texts = bindings.textListOf(variable);
                variables.push_back(VariableValue{name, std::vector<std::string>(texts.begin(), texts.end())});
            } else {
                variables.push_back(VariableValue{name, bindings.integerListOf(variable)});
            }
            continue;
        }
        if (compiled->variables.isHidden(variable) || !bindings.isBound(variable)) {
            continue;
        }
        if (compiled->variables.holdsText(variable)) {
            variables.push_back(VariableValue{name, std::string(bindings.textOf(variable))});
        } else {
            variables.push_back(VariableValue{name, bindings.valueOf(variable)});
        }
    }
    return Match(text, machine.captureSlots(), std::move(variables), compiled);
}

}

Pattern::Pattern(std::shared_ptr<const CompiledPattern> compiledPattern)
    : compiled(std::move(compiledPattern))
{
}

std::expected<Pattern, CompileError> Pattern::compile(std::string_view patternText, std::string_view conditionText, PatternOptions options)
{
    auto compiledPattern = compilePattern(patternText, conditionText, options);
    if (!compiledPattern) {
        return std::unexpected(compiledPattern.error());
    }
    return Pattern(std::move(*compiledPattern));
}

bool Pattern::matchesWhole(std::string_view text, MatchLimits limits) const
{
    return machineFor(compiled, limits).matchWhole(text, false);
}

bool Pattern::containsMatch(std::string_view text, MatchLimits limits) const
{
    return machineFor(compiled, limits).searchFrom(text, 0, false);
}

std::optional<Match> Pattern::matchWhole(std::string_view text, MatchLimits limits) const
{
    BacktrackingMachine& machine = machineFor(compiled, limits);
    if (!machine.matchWhole(text)) {
        return std::nullopt;
    }
    return matchFrom(text, machine, compiled);
}

std::optional<Match> Pattern::matchPrefix(std::string_view text, std::size_t from, MatchLimits limits) const
{
    BacktrackingMachine& machine = machineFor(compiled, limits);
    if (!machine.matchPrefix(text, from)) {
        return std::nullopt;
    }
    return matchFrom(text, machine, compiled);
}

std::optional<Match> Pattern::findFirst(std::string_view text, std::size_t from, MatchLimits limits) const
{
    BacktrackingMachine& machine = machineFor(compiled, limits);
    if (!machine.searchFrom(text, from)) {
        return std::nullopt;
    }
    return matchFrom(text, machine, compiled);
}

std::vector<Match> Pattern::findAll(std::string_view text, MatchLimits limits, EmptyMatchContinuation continuation) const
{
    std::vector<Match> matches;
    MatchCursor cursor = findEach(text, 0, limits, continuation);
    while (std::optional<Match> match = cursor.next()) {
        matches.push_back(std::move(*match));
    }
    return matches;
}

MatchCursor Pattern::findEach(std::string_view text, std::size_t from, MatchLimits limits, EmptyMatchContinuation continuation) const
{
    return MatchCursor(compiled, text, from, limits, continuation);
}

MatchCursor::MatchCursor(std::shared_ptr<const CompiledPattern> compiledPattern, std::string_view text, std::size_t from, MatchLimits matchLimits, EmptyMatchContinuation emptyMatchContinuation)
    : compiled(std::move(compiledPattern))
    , subject(text)
    , position(from)
    , limits(matchLimits)
    , continuation(emptyMatchContinuation)
{
}

std::optional<Match> MatchCursor::next()
{
    if (position > subject.size()) {
        return std::nullopt;
    }
    BacktrackingMachine& machine = machineFor(compiled, limits);
    const SearchContinuation searchContinuation = started ? SearchContinuation::ContinuesEnumeration : SearchContinuation::StartsEnumeration;
    started = true;
    if (!machine.searchFrom(subject, position, true, searchContinuation, emptyMatchForbiddenAt)) {
        position = subject.size() + 1;
        return std::nullopt;
    }
    const bool empty = machine.matchEnd() == machine.matchStart();
    position = empty && continuation == EmptyMatchContinuation::NextCharacter ? machine.matchEnd() + 1 : machine.matchEnd();
    emptyMatchForbiddenAt = empty && continuation == EmptyMatchContinuation::SamePositionNonEmpty ? machine.matchEnd() : unsetPosition;
    return matchFrom(subject, machine, compiled);
}

Explanation Pattern::explain(std::string_view text, MatchLimits limits) const
{
    BacktrackingMachine machine;
    machine.load(compiled, limits);
    machine.setFailureRecording(true);
    if (machine.matchWhole(text)) {
        return Explanation::ofSuccess(text, matchFrom(text, machine, compiled));
    }
    return Explanation::ofFailure(text, *compiled, machine.failureReport());
}

std::vector<std::string> Pattern::generateExamples(GenerationOptions options) const
{
    return ExampleGenerator(compiled, options).generateExamples();
}

std::vector<std::string> Pattern::generateCounterExamples(GenerationOptions options) const
{
    return ExampleGenerator(compiled, options).generateCounterExamples();
}

std::string_view Pattern::patternText() const
{
    return compiled->patternText;
}

std::string_view Pattern::conditionText() const
{
    return compiled->conditionText;
}

std::vector<std::string> Pattern::variableNames() const
{
    std::vector<std::string> names;
    for (VariableIndex variable = 0; variable < compiled->variables.size(); ++variable) {
        if (!compiled->variables.isHidden(variable)) {
            names.push_back(compiled->variables.nameOf(variable));
        }
    }
    return names;
}

std::size_t Pattern::captureGroupCount() const
{
    return compiled->syntax.captureGroupCount;
}

const std::vector<std::string>& Pattern::captureGroupNames() const
{
    return compiled->syntax.captureGroupNames;
}

PatternOptions Pattern::options() const
{
    return compiled->options;
}

const std::vector<Diagnostic>& Pattern::diagnostics() const
{
    return compiled->diagnostics;
}

std::string Pattern::disassemble() const
{
    return Algex::disassemble(compiled->program, compiled->variables, compiled->constraints);
}

}
