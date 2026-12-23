#pragma once

#include <compare>
#include <span>
#include <string>
#include <vector>

namespace Algex {

struct CharacterRange {
    char32_t first = 0;
    char32_t last = 0;

    auto operator<=>(const CharacterRange&) const = default;
};

// A set of Unicode scalar values, kept as sorted ranges that neither overlap nor touch.
class CharacterSet {
public:
    [[nodiscard]] static CharacterSet none();
    [[nodiscard]] static CharacterSet everyCharacter();
    [[nodiscard]] static CharacterSet ofCharacter(char32_t character);
    // The scalar values between first and last, both included; the surrogates in between are left out.
    [[nodiscard]] static CharacterSet ofRange(char32_t first, char32_t last);
    // The same for several ranges at once, in any order, whether they overlap or not.
    [[nodiscard]] static CharacterSet ofRanges(std::span<const CharacterRange> ranges);
    // What an expression writes \d, \w and \s.
    [[nodiscard]] static CharacterSet asciiDigits();
    [[nodiscard]] static CharacterSet asciiWordCharacters();
    [[nodiscard]] static CharacterSet asciiSpaces();

    [[nodiscard]] CharacterSet complement() const;
    [[nodiscard]] CharacterSet joinedWith(const CharacterSet& other) const;

    [[nodiscard]] bool contains(char32_t character) const;
    [[nodiscard]] bool isEmpty() const { return sortedRanges.empty(); }
    [[nodiscard]] std::span<const CharacterRange> ranges() const { return sortedRanges; }

    // As an expression writes it: a for one character, \. when the character has a meaning there, \w or [a-z] otherwise.
    [[nodiscard]] std::string describe() const;

    bool operator==(const CharacterSet&) const = default;

private:
    std::vector<CharacterRange> sortedRanges;
};

}
