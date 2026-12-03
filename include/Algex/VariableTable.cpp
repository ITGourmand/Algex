#include "Algex/VariableTable.hpp"

#include <algorithm>

namespace Algex {

VariableIndex VariableTable::declareNamed(std::string_view name)
{
    if (const auto existing = find(name)) {
        return *existing;
    }
    entries.push_back(Entry{std::string(name), false});
    return static_cast<VariableIndex>(entries.size() - 1);
}

VariableIndex VariableTable::declareHidden(std::string description)
{
    entries.push_back(Entry{std::move(description), true});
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

}
