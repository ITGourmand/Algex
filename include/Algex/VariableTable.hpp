#pragma once

#include "Algex/Base.hpp"
#include "Algex/ExpressionSyntax.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

enum class CaptureConversion : unsigned char {
    Text,
    Decimal,
    SignedDecimal,
    Hexadecimal,
};

enum class VariableShape : unsigned char {
    Single,
    List,
};

class VariableTable {
public:
    VariableIndex declareCount(std::string_view name, VariableShape shape = VariableShape::Single);
    VariableIndex declareCapture(std::string_view name, std::uint32_t captureGroup, CaptureConversion conversion, VariableShape shape = VariableShape::Single);
    VariableIndex declareHidden(std::string description);

    [[nodiscard]] std::optional<VariableIndex> find(std::string_view name) const;
    [[nodiscard]] std::optional<VariableIndex> variableOfCaptureGroup(std::uint32_t captureGroup) const;
    [[nodiscard]] std::size_t size() const { return entries.size(); }
    [[nodiscard]] const std::string& nameOf(VariableIndex variable) const { return entries[variable].name; }
    [[nodiscard]] bool isHidden(VariableIndex variable) const { return entries[variable].hidden; }
    [[nodiscard]] ValueKind kindOf(VariableIndex variable) const;
    [[nodiscard]] bool holdsText(VariableIndex variable) const { return kindOf(variable) == ValueKind::Text; }
    [[nodiscard]] bool isNatural(VariableIndex variable) const { return entries[variable].conversion != CaptureConversion::SignedDecimal && !holdsText(variable); }
    [[nodiscard]] bool isList(VariableIndex variable) const { return entries[variable].shape == VariableShape::List; }
    [[nodiscard]] VariableMask listVariables() const;
    [[nodiscard]] bool isCaptured(VariableIndex variable) const { return entries[variable].captureGroup != 0; }
    [[nodiscard]] std::uint32_t captureGroupOf(VariableIndex variable) const { return entries[variable].captureGroup; }
    [[nodiscard]] CaptureConversion conversionOf(VariableIndex variable) const { return entries[variable].conversion; }

private:
    struct Entry {
        std::string name;
        bool hidden = false;
        std::uint32_t captureGroup = 0;
        CaptureConversion conversion = CaptureConversion::Decimal;
        VariableShape shape = VariableShape::Single;
    };

    VariableIndex add(Entry entry);

    std::vector<Entry> entries;
};

std::string_view describeConversion(CaptureConversion conversion);

}
