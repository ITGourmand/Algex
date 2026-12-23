#include "Algex/Utf8.hpp"

namespace Algex {

namespace {

// What the first byte of a character of several bytes tells: how many bytes the character takes, the bits that this
// byte brings, and the smallest character that needs so many bytes. A smaller one would be written too long.
struct LeadByte {
    std::size_t byteCount = 0;
    char32_t broughtBits = 0;
    char32_t smallestCharacter = 0;
};

constexpr std::optional<LeadByte> leadByteOfSeveral(unsigned char byte)
{
    if ((byte & 0xE0) == 0xC0) {
        return LeadByte{2, static_cast<char32_t>(byte & 0x1F), 0x80};
    }
    if ((byte & 0xF0) == 0xE0) {
        return LeadByte{3, static_cast<char32_t>(byte & 0x0F), 0x800};
    }
    if ((byte & 0xF8) == 0xF0) {
        return LeadByte{4, static_cast<char32_t>(byte & 0x07), 0x10000};
    }
    return std::nullopt;
}

}

std::optional<DecodedCharacter> decodeUtf8CharacterAt(std::string_view text, std::size_t byteOffset)
{
    if (byteOffset >= text.size()) {
        return std::nullopt;
    }
    const unsigned char firstByte = static_cast<unsigned char>(text[byteOffset]);
    if (firstByte < 0x80) {
        return DecodedCharacter{firstByte, 1};
    }
    const std::optional<LeadByte> lead = leadByteOfSeveral(firstByte);
    if (!lead || text.size() - byteOffset < lead->byteCount) {
        return std::nullopt;
    }
    char32_t character = lead->broughtBits;
    for (const char byte : text.substr(byteOffset + 1, lead->byteCount - 1)) {
        if (!isUtf8ContinuationByte(byte)) {
            return std::nullopt;
        }
        character = (character << 6) | (static_cast<unsigned char>(byte) & 0x3F);
    }
    if (character < lead->smallestCharacter || !isUnicodeScalarValue(character)) {
        return std::nullopt;
    }
    return DecodedCharacter{character, lead->byteCount};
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
    for (const char32_t character : characters) {
        appendUtf8(text, character);
    }
    return text;
}

}
