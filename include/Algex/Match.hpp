#pragma once

#include "Algex/Base.hpp"
#include "Algex/BigInteger.hpp"

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

struct CompiledPattern;

struct VariableValue {
    std::string name;
    std::variant<BigInteger, std::string, std::vector<BigInteger>, std::vector<std::string>> value;

    [[nodiscard]] bool holdsText() const { return std::holds_alternative<std::string>(value); }
    [[nodiscard]] bool holdsIntegerList() const { return std::holds_alternative<std::vector<BigInteger>>(value); }
    [[nodiscard]] bool holdsTextList() const { return std::holds_alternative<std::vector<std::string>>(value); }
    [[nodiscard]] bool holdsInteger() const { return std::holds_alternative<BigInteger>(value); }
    [[nodiscard]] const BigInteger& integer() const { return std::get<BigInteger>(value); }
    [[nodiscard]] const std::string& text() const { return std::get<std::string>(value); }
    [[nodiscard]] const std::vector<BigInteger>& integerList() const { return std::get<std::vector<BigInteger>>(value); }
    [[nodiscard]] const std::vector<std::string>& textList() const { return std::get<std::vector<std::string>>(value); }
    [[nodiscard]] std::string describeValue() const;
    [[nodiscard]] std::string describe() const;
};

class CaptureSlots {
public:
    explicit CaptureSlots(std::span<const std::size_t> slots);
    CaptureSlots(const CaptureSlots& other);
    CaptureSlots(CaptureSlots&& other) noexcept;
    CaptureSlots& operator=(const CaptureSlots& other);
    CaptureSlots& operator=(CaptureSlots&& other) noexcept;
    ~CaptureSlots() { releaseHeapSlots(); }

    [[nodiscard]] std::size_t operator[](std::size_t index) const { return storedSlots()[index]; }
    [[nodiscard]] std::size_t size() const { return slotCount; }

private:
    static constexpr std::size_t inlineCapacity = 2;

    [[nodiscard]] bool storedInline() const { return slotCount <= inlineCapacity; }
    [[nodiscard]] const std::size_t* storedSlots() const { return storedInline() ? inlineSlots.data() : heapSlots; }
    void releaseHeapSlots() noexcept;
    void adopt(CaptureSlots& other) noexcept;

    std::size_t slotCount = 0;
    union {
        std::array<std::size_t, inlineCapacity> inlineSlots;
        std::size_t* heapSlots;
    };
};

class Match {
public:
    Match(std::string_view subject, std::span<const std::size_t> captureSlots, std::vector<VariableValue> variables, std::shared_ptr<const CompiledPattern> pattern);

    [[nodiscard]] std::size_t start() const { return captureSlots[0]; }
    [[nodiscard]] std::size_t end() const { return captureSlots[1]; }
    [[nodiscard]] std::size_t length() const { return end() - start(); }
    [[nodiscard]] std::string_view text() const { return subject.substr(start(), length()); }

    [[nodiscard]] std::size_t groupCount() const { return captureSlots.size() / 2 - 1; }
    [[nodiscard]] std::optional<std::string_view> group(std::size_t index) const;
    [[nodiscard]] std::optional<std::string_view> group(std::string_view name) const;
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> groupSpan(std::size_t index) const;

    [[nodiscard]] std::optional<BigInteger> variable(std::string_view name) const;
    [[nodiscard]] std::optional<std::string_view> textVariable(std::string_view name) const;
    [[nodiscard]] const std::vector<BigInteger>* integerListVariable(std::string_view name) const;
    [[nodiscard]] const std::vector<std::string>* textListVariable(std::string_view name) const;
    [[nodiscard]] const std::vector<VariableValue>& variables() const { return variableValues; }

private:
    std::string_view subject;
    CaptureSlots captureSlots;
    std::vector<VariableValue> variableValues;
    std::shared_ptr<const CompiledPattern> pattern;
};

}
