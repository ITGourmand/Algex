#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace Algex {

enum class TextUnit : unsigned char {
    CodePoint,
    Utf16CodeUnit,
};

[[nodiscard]] bool isAsciiText(std::string_view text);
[[nodiscard]] std::size_t countCharacters(std::string_view utf8Text);

class TextOffsets {
public:
    TextOffsets(std::string_view utf8Text, TextUnit unit);
    TextOffsets(std::string_view utf8Text, TextUnit unit, bool textIsAscii);

    [[nodiscard]] bool isIdentity() const { return asciiOnly; }
    [[nodiscard]] std::size_t unitsBefore(std::size_t byteOffset) const;
    [[nodiscard]] std::size_t byteOffsetOf(std::size_t unitIndex) const;
    [[nodiscard]] std::size_t unitCount() const { return unitsBefore(text.size()); }

private:
    static constexpr std::size_t bytesPerBlock = 64;

    [[nodiscard]] std::size_t unitsOfByte(unsigned char byte) const;

    std::string_view text;
    TextUnit unit;
    bool asciiOnly;
    std::vector<std::size_t> unitsBeforeBlock;
};

}
