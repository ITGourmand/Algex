#pragma once

#include "Algex/Base.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

class VariableTable {
public:
    VariableIndex declareNamed(std::string_view name);
    VariableIndex declareHidden(std::string description);

    [[nodiscard]] std::optional<VariableIndex> find(std::string_view name) const;
    [[nodiscard]] std::size_t size() const { return entries.size(); }
    [[nodiscard]] const std::string& nameOf(VariableIndex variable) const { return entries[variable].name; }
    [[nodiscard]] bool isHidden(VariableIndex variable) const { return entries[variable].hidden; }

private:
    struct Entry {
        std::string name;
        bool hidden = false;
    };

    std::vector<Entry> entries;
};

}
