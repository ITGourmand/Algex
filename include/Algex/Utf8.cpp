#include "Algex/Utf8.hpp"

namespace Algex {

namespace {

constexpr bool isContinuationByte(unsigned char byte)
{
    return (byte & 0xC0) == 0x80;
}

}

std::optional<DecodedCharacter> decodeUtf8CharacterAt(std::string_view text, std::size_t byteOffset)
{
    if (byteOffset >= text.size()) {
        return std::nullopt;
    }
    const auto byteAt = [&](std::size_t index) { return static_cast<unsigned char>(text[byteOffset + index]); };
    const unsigned char leadByte = byteAt(0);
    if (leadByte < 0x80) {
        return DecodedCharacter{leadByte, 1};
    }

    std::size_t byteCount = 0;
    char32_t character = 0;
    char32_t smallestCharacterOfThisLength = 0;
    if ((leadByte & 0xE0) == 0xC0) {
        byteCount = 2;
        character = leadByte & 0x1F;
        smallestCharacterOfThisLength = 0x80;
    } else if ((leadByte & 0xF0) == 0xE0) {
        byteCount = 3;
        character = leadByte & 0x0F;
        smallestCharacterOfThisLength = 0x800;
    } else if ((leadByte & 0xF8) == 0xF0) {
        byteCount = 4;
        character = leadByte & 0x07;
        smallestCharacterOfThisLength = 0x10000;
    } else {
        return std::nullopt;
    }
    if (text.size() - byteOffset < byteCount) {
        return std::nullopt;
    }
    for (std::size_t index = 1; index < byteCount; ++index) {
        if (!isContinuationByte(byteAt(index))) {
            return std::nullopt;
        }
        character = (character << 6) | (byteAt(index) & 0x3F);
    }
    if (character < smallestCharacterOfThisLength || !isUnicodeScalarValue(character)) {
        return std::nullopt;
    }
    return DecodedCharacter{character, byteCount};
}

std::optional<std::u32string> decodeUtf8(std::string_view text)
{
    std::u32string characters;
    characters.reserve(text.size());
    std::size_t byteOffset = 0;
    while (byteOffset < text.size()) {
        const std::optional<DecodedCharacter> decoded = decodeUtf8CharacterAt(text, byteOffset);
        if (!decoded) {
            return std::nullopt;
        }
        characters.push_back(decoded->character);
        byteOffset += decoded->byteCount;
    }
    return characters;
}

void appendUtf8(std::string& text, char32_t character)
{
    if (character < 0x80) {
        text.push_back(static_cast<char>(character));
    } else if (character < 0x800) {
        text.push_back(static_cast<char>(0xC0 | (character >> 6)));
        text.push_back(static_cast<char>(0x80 | (character & 0x3F)));
    } else if (character < 0x10000) {
        text.push_back(static_cast<char>(0xE0 | (character >> 12)));
        text.push_back(static_cast<char>(0x80 | ((character >> 6) & 0x3F)));
        text.push_back(static_cast<char>(0x80 | (character & 0x3F)));
    } else {
        text.push_back(static_cast<char>(0xF0 | (character >> 18)));
        text.push_back(static_cast<char>(0x80 | ((character >> 12) & 0x3F)));
        text.push_back(static_cast<char>(0x80 | ((character >> 6) & 0x3F)));
        text.push_back(static_cast<char>(0x80 | (character & 0x3F)));
    }
}

std::string encodeUtf8(std::u32string_view characters)
{
    std::string text;
    text.reserve(characters.size());
    for (const char32_t character : characters) {
        appendUtf8(text, character);
    }
    return text;
}

}
