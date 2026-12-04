#include "Algex/VariableTable.hpp"

#include <algorithm>

namespace Algex {

VariableIndex VariableTable::declareCount(std::string_view name, VariableShape shape)
{
    if (const auto existing = find(name)) {
        return *existing;
    }
    return add(Entry{std::string(name), false, 0, CaptureConversion::Decimal, shape});
}

VariableIndex VariableTable::declareCapture(std::string_view name, std::uint32_t captureGroup, CaptureConversion conversion, VariableShape shape)
{
    return add(Entry{std::string(name), false, captureGroup, conversion, shape});
}

VariableIndex VariableTable::declareHidden(std::string description)
{
    return add(Entry{std::move(description), true, 0, CaptureConversion::Decimal, VariableShape::Single});
}

VariableMask VariableTable::listVariables() const
{
    VariableMask lists = 0;
    for (VariableIndex variable = 0; variable < entries.size(); ++variable) {
        if (isList(variable)) {
            lists |= maskOf(variable);
        }
    }
    return lists;
}

VariableIndex VariableTable::add(Entry entry)
{
    entries.push_back(std::move(entry));
    return static_cast<VariableIndex>(entries.size() - 1);
}

std::optional<VariableIndex> VariableTable::find(std::string_view name) const
{
    const auto found = std::ranges::find_if(entries, [name](const Entry& entry) { return !entry.hidden && entry.name == name; });
    if (found == entries.end()) {
        return std::nullopt;
    }
    return static_cast<VariableIndex>(found - entries.begin());
}

std::optional<VariableIndex> VariableTable::variableOfCaptureGroup(std::uint32_t captureGroup) const
{
    const auto found = std::ranges::find(entries, captureGroup, &Entry::captureGroup);
    if (captureGroup == 0 || found == entries.end()) {
        return std::nullopt;
    }
    return static_cast<VariableIndex>(found - entries.begin());
}

ValueKind VariableTable::kindOf(VariableIndex variable) const
{
    const Entry& entry = entries[variable];
    return entry.captureGroup != 0 && entry.conversion == CaptureConversion::Text ? ValueKind::Text : ValueKind::Integer;
}

std::string_view describeConversion(CaptureConversion conversion)
{
    switch (conversion) {
    case CaptureConversion::Text:
        return "text";
    case CaptureConversion::Decimal:
        return "natural number";
    case CaptureConversion::SignedDecimal:
        return "integer";
    case CaptureConversion::Hexadecimal:
        return "hexadecimal number";
    }
    return "value";
}

}
