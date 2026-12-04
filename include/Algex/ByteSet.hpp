#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Algex {

class ByteSet {
public:
    constexpr ByteSet() = default;

    static ByteSet of(unsigned char byte);
    static ByteSet range(unsigned char first, unsigned char last);
    static ByteSet everyByte();
    static ByteSet everyByteExceptNewline();
    static ByteSet digits();
    static ByteSet wordCharacters();
    static ByteSet whitespace();

    void add(unsigned char byte);
    void addRange(unsigned char first, unsigned char last);
    void addAll(const ByteSet& other);

    [[nodiscard]] ByteSet complemented() const;
    [[nodiscard]] ByteSet withBothLetterCases() const;

    [[nodiscard]] bool contains(unsigned char byte) const
    {
        return (words[byte >> 6] >> (byte & 63)) & 1;
    }

    [[nodiscard]] bool isEmpty() const;
    [[nodiscard]] bool isEveryByte() const;
    [[nodiscard]] bool intersects(const ByteSet& other) const;
    [[nodiscard]] std::size_t size() const;
    [[nodiscard]] std::optional<unsigned char> onlyByte() const;
    [[nodiscard]] unsigned char pickPreferringPrintable(std::uint64_t choice) const;
    [[nodiscard]] std::string describe() const;

    bool operator==(const ByteSet&) const = default;

private:
    std::array<std::uint64_t, 4> words{};
};

std::string describeByte(unsigned char byte);
std::string displayText(std::string_view bytes);
std::string describeCharacterAt(std::string_view text, std::size_t position);
std::string quoteForDisplay(std::string_view bytes);

}
