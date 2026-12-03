#pragma once

#include "Algex/Base.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Algex {

struct CompiledPattern;

struct VariableValue {
    std::string name;
    Integer value = 0;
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
    [[nodiscard]] const std::vector<VariableValue>& variables() const { return variableValues; }

private:
    std::string_view subject;
    std::vector<std::size_t> captureSlots;
    std::vector<VariableValue> variableValues;
    std::shared_ptr<const CompiledPattern> pattern;
};

}
