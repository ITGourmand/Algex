#include "Algex/Match.hpp"

#include "Algex/CompiledPattern.hpp"

#include <algorithm>

namespace Algex {

Match::Match(std::string_view subject, std::vector<std::size_t> captureSlots, std::vector<VariableValue> variables, std::shared_ptr<const CompiledPattern> pattern)
    : subject(subject)
    , captureSlots(std::move(captureSlots))
    , variableValues(std::move(variables))
    , pattern(std::move(pattern))
{
}

std::optional<std::pair<std::size_t, std::size_t>> Match::groupSpan(std::size_t index) const
{
    if (index > groupCount()) {
        return std::nullopt;
    }
    const std::size_t groupStart = captureSlots[2 * index];
    const std::size_t groupEnd = captureSlots[2 * index + 1];
    if (groupStart == unsetPosition || groupEnd == unsetPosition || groupEnd < groupStart) {
        return std::nullopt;
    }
    return std::pair{groupStart, groupEnd};
}

std::optional<std::string_view> Match::group(std::size_t index) const
{
    const auto span = groupSpan(index);
    if (!span) {
        return std::nullopt;
    }
    return subject.substr(span->first, span->second - span->first);
}

std::optional<std::string_view> Match::group(std::string_view name) const
{
    const std::vector<std::string>& names = pattern->syntax.captureGroupNames;
    const auto found = std::ranges::find(names, name);
    if (name.empty() || found == names.end()) {
        return std::nullopt;
    }
    return group(static_cast<std::size_t>(found - names.begin()));
}

std::optional<Integer> Match::variable(std::string_view name) const
{
    const auto found = std::ranges::find(variableValues, name, &VariableValue::name);
    if (found == variableValues.end()) {
        return std::nullopt;
    }
    return found->value;
}

}
