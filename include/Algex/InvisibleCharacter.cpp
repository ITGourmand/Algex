#include "Algex/InvisibleCharacter.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <iterator>
#include <string_view>

namespace Algex {

namespace {

struct InvisibleCharacters {
    char32_t first = 0;
    char32_t last = 0;
    std::string_view name;
};

constexpr InvisibleCharacters everyInvisibleCharacter[] = {
    {0x00A0, 0x00A0, "a no-break space"},
    {0x00AD, 0x00AD, "a soft hyphen"},
    {0x061C, 0x061C, "a mark of text direction"},
    {0x2000, 0x200A, "a space of another width"},
    {0x200B, 0x200B, "a zero-width space"},
    {0x200E, 0x200F, "a mark of text direction"},
    {0x2028, 0x2028, "a line separator"},
    {0x2029, 0x2029, "a paragraph separator"},
    {0x202A, 0x202E, "a mark of text direction"},
    {0x202F, 0x202F, "a narrow no-break space"},
    {0x205F, 0x205F, "a space of another width"},
    {0x2060, 0x2060, "a word joiner"},
    {0x2066, 0x2069, "a mark of text direction"},
    {0x3000, 0x3000, "an ideographic space"},
    {0xFEFF, 0xFEFF, "a byte order mark"},
};

const InvisibleCharacters* invisibleCharactersThatHold(char32_t character)
{
    const auto found = std::ranges::lower_bound(everyInvisibleCharacter, character, {}, &InvisibleCharacters::last);
    return found != std::end(everyInvisibleCharacter) && found->first <= character ? found : nullptr;
}

}

bool isInvisibleCharacter(char32_t character)
{
    return invisibleCharactersThatHold(character) != nullptr;
}

std::string describeInvisibleCharacter(char32_t character)
{
    return std::format("{} (U+{:04X})", invisibleCharactersThatHold(character)->name, static_cast<std::uint32_t>(character));
}

bool isShownAsItself(char32_t character)
{
    return !isControlCharacter(character) && !isInvisibleCharacter(character);
}

bool appendEscapeUnlessShownAsItself(std::string& text, char32_t character)
{
    if (isShownAsItself(character)) {
        return false;
    }
    switch (character) {
    case U'\n': text += "\\n"; break;
    case U'\r': text += "\\r"; break;
    case U'\t': text += "\\t"; break;
    default: text += std::format("\\u{{{:X}}}", static_cast<std::uint32_t>(character)); break;
    }
    return true;
}

}
