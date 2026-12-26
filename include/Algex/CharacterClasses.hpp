#pragma once

#include "Algex/CharacterSet.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace Algex {

using CharacterClass = std::uint32_t;

// What stands after the last character of a word: no set holds it.
inline constexpr char32_t endOfTheWord = 0x110000;

// The characters between two borders of the sets of a pattern are in the same sets: what is known of one of them is known
// of the whole class. The end of the word is a class of its own, and the last one.
class CharacterClasses {
public:
    CharacterClasses() = default;
    explicit CharacterClasses(const std::vector<CharacterSet>& sets);

    [[nodiscard]] CharacterClass classOf(char32_t character) const { return character < classOfAscii.size() ? classOfAscii[character] : classAmongAll(character); }
    [[nodiscard]] char32_t firstCharacterOf(CharacterClass characterClass) const { return firstCharacters[characterClass]; }

private:
    [[nodiscard]] CharacterClass classAmongAll(char32_t character) const;

    // In increasing order.
    std::vector<char32_t> firstCharacters;
    std::array<CharacterClass, 128> classOfAscii{};
};

}
