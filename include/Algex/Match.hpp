#pragma once

#include "Algex/Base.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

struct CompiledPattern;

struct VariableValue {
    std::string name;
    std::variant<Integer, std::string, std::vector<Integer>, std::vector<std::string>> value;

    [[nodiscard]] bool holdsText() const { return std::holds_alternative<std::string>(value); }
    [[nodiscard]] bool holdsIntegerList() const { return std::holds_alternative<std::vector<Integer>>(value); }
    [[nodiscard]] bool holdsTextList() const { return std::holds_alternative<std::vector<std::string>>(value); }
    [[nodiscard]] bool holdsInteger() const { return std::holds_alternative<Integer>(value); }
    [[nodiscard]] Integer integer() const { return std::get<Integer>(value); }
    [[nodiscard]] const std::string& text() const { return std::get<std::string>(value); }
    [[nodiscard]] const std::vector<Integer>& integerList() const { return std::get<std::vector<Integer>>(value); }
    [[nodiscard]] const std::vector<std::string>& textList() const { return std::get<std::vector<std::string>>(value); }
    [[nodiscard]] std::string describeValue() const;
    [[nodiscard]] std::string describe() const;
};

class Match {
public:
    Match(std::string_view subject, std::vector<std::size_t> captureSlots, std::vector<VariableValue> variables, std::shared_ptr<const CompiledPattern> pattern);

    [[nodiscard]] std::size_t start() const { return captureSlots[0]; }
    [[nodiscard]] std::size_t end() const { return captureSlots[1]; }
    [[nodiscard]] std::size_t length() const { return end() - start(); }
    [[nodiscard]] std::string_view text() const { return subject.substr(start(), length()); }

    [[nodiscard]] std::size_t groupCount() const { return captureSlots.size() / 2 - 1; }
    [[nodiscard]] std::optional<std::string_view> group(std::size_t index) const;
    [[nodiscard]] std::optional<std::string_view> group(std::string_view name) const;
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> groupSpan(std::size_t index) const;

    [[nodiscard]] std::optional<Integer> variable(std::string_view name) const;
    [[nodiscard]] std::optional<std::string_view> textVariable(std::string_view name) const;
    [[nodiscard]] const std::vector<Integer>* integerListVariable(std::string_view name) const;
    [[nodiscard]] const std::vector<std::string>* textListVariable(std::string_view name) const;
    [[nodiscard]] const std::vector<VariableValue>& variables() const { return variableValues; }

private:
    std::string_view subject;
    std::vector<std::size_t> captureSlots;
    std::vector<VariableValue> variableValues;
    std::shared_ptr<const CompiledPattern> pattern;
};

}
