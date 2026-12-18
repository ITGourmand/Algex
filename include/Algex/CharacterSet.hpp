#pragma once

#include <span>
#include <string>
#include <vector>

namespace Algex {

struct CharacterRange {
    char32_t first = 0;
    char32_t last = 0;

    bool operator==(const CharacterRange&) const = default;
};

// A set of Unicode scalar values, kept as sorted ranges that neither overlap nor touch.
class CharacterSet {
public:
    [[nodiscard]] static CharacterSet none();
    [[nodiscard]] static CharacterSet everyCharacter();
    [[nodiscard]] static CharacterSet ofCharacter(char32_t character);
    // The scalar values between first and last, both included; the surrogates in between are left out.
    [[nodiscard]] static CharacterSet ofRange(char32_t first, char32_t last);

    void insert(const CharacterSet& other);
    [[nodiscard]] CharacterSet complement() const;

    [[nodiscard]] bool contains(char32_t character) const;
    [[nodiscard]] bool isEmpty() const { return sortedRanges.empty(); }
    [[nodiscard]] std::span<const CharacterRange> ranges() const { return sortedRanges; }

    // 'a' for one character, [a-z0-9] otherwise, with the escapes of the pattern syntax.
    [[nodiscard]] std::string describe() const;

    bool operator==(const CharacterSet&) const = default;

private:
    void insertRange(CharacterRange range);

    std::vector<CharacterRange> sortedRanges;
};

// Appends the character as the pattern syntax writes it: \n, \\, \u{1F} for a control character, and the quote escaped.
void appendCharacterWithEscapes(std::string& text, char32_t character, char32_t quote);

}
