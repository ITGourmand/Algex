#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace Algex {

// The alphabet of Algex: the Unicode scalar values, U+0000..U+10FFFF without the surrogates.
[[nodiscard]] constexpr bool isUnicodeScalarValue(char32_t character)
{
    return character <= 0x10FFFF && (character < 0xD800 || character > 0xDFFF);
}

// What is shown in the place of a byte that is not well-formed UTF-8.
inline constexpr char32_t replacementCharacter = 0xFFFD;

// A byte that goes on with the character that an earlier byte started.
[[nodiscard]] constexpr bool isUtf8ContinuationByte(char byte)
{
    return (static_cast<unsigned char>(byte) & 0xC0) == 0x80;
}

struct DecodedCharacter {
    char32_t character = 0;
    std::size_t byteCount = 0;
};

// The character encoded at byteOffset, or nothing when the bytes there are not well-formed UTF-8.
[[nodiscard]] std::optional<DecodedCharacter> decodeUtf8CharacterAt(std::string_view text, std::size_t byteOffset);

[[nodiscard]] std::optional<std::u32string> decodeUtf8(std::string_view text);

void appendUtf8(std::string& text, char32_t character);
[[nodiscard]] std::string encodeUtf8(std::u32string_view characters);

}
