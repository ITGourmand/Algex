#include "Algex/CharacterSet.hpp"

#include "Algex/InvisibleCharacter.hpp"
#include "Algex/Utf8.hpp"

#include <algorithm>
#include <iterator>
#include <optional>
#include <string_view>
#include <utility>

namespace Algex {

namespace {

constexpr char32_t lastCharacterBeforeSurrogates = 0xD7FF;
constexpr char32_t firstCharacterAfterSurrogates = 0xE000;
constexpr char32_t lastCharacter = 0x10FFFF;

void appendCharacterEscapedWhenIn(std::string& text, char32_t character, std::u32string_view charactersWithAMeaning)
{
    if (appendEscapeUnlessShownAsItself(text, character)) {
        return;
    }
    if (charactersWithAMeaning.contains(character)) {
        text.push_back('\\');
    }
    appendUtf8(text, character);
}

void appendCharacterOfSet(std::string& text, char32_t character)
{
    appendCharacterEscapedWhenIn(text, character, U"[]\\^-");
}

void appendCharacterOfExpression(std::string& text, char32_t character)
{
    appendCharacterEscapedWhenIn(text, character, U"\\.[](){}<>|*+?^$");
}

void appendWithoutSurrogates(std::vector<CharacterRange>& ranges, CharacterRange range)
{
    const char32_t last = std::min(range.last, lastCharacter);
    if (range.first <= std::min(last, lastCharacterBeforeSurrogates)) {
        ranges.push_back({range.first, std::min(last, lastCharacterBeforeSurrogates)});
    }
    if (std::max(range.first, firstCharacterAfterSurrogates) <= last) {
        ranges.push_back({std::max(range.first, firstCharacterAfterSurrogates), last});
    }
}

std::vector<CharacterRange> sortedAndMerged(std::vector<CharacterRange> ranges)
{
    std::ranges::sort(ranges, {}, &CharacterRange::first);
    std::vector<CharacterRange> merged;
    for (const CharacterRange& range : ranges) {
        if (!merged.empty() && range.first <= merged.back().last + 1) {
            merged.back().last = std::max(merged.back().last, range.last);
        } else {
            merged.push_back(range);
        }
    }
    return merged;
}

void appendRanges(std::string& text, std::span<const CharacterRange> ranges)
{
    for (const CharacterRange& range : ranges) {
        appendCharacterOfSet(text, range.first);
        if (range.last != range.first) {
            if (range.last != range.first + 1) {
                text.push_back('-');
            }
            appendCharacterOfSet(text, range.last);
        }
    }
}

// The backslash and the letter that an expression writes for the set, if it has one.
std::optional<std::string> escapeOfOneLetterFor(const CharacterSet& characters)
{
    struct SetWithALetter {
        CharacterSet characters;
        std::string_view escape;
        std::string_view escapeOfTheComplement;
    };
    const SetWithALetter sets[] = {
        {CharacterSet::asciiDigits(), "\\d", "\\D"},
        {CharacterSet::asciiWordCharacters(), "\\w", "\\W"},
        {CharacterSet::asciiSpaces(), "\\s", "\\S"},
    };
    for (const SetWithALetter& set : sets) {
        if (characters == set.characters) {
            return std::string(set.escape);
        }
        if (characters == set.characters.complement()) {
            return std::string(set.escapeOfTheComplement);
        }
    }
    return std::nullopt;
}

}

CharacterSet CharacterSet::none()
{
    return {};
}

CharacterSet CharacterSet::everyCharacter()
{
    return ofRange(0, lastCharacter);
}

CharacterSet CharacterSet::ofCharacter(char32_t character)
{
    return ofRange(character, character);
}

CharacterSet CharacterSet::ofRange(char32_t first, char32_t last)
{
    const CharacterRange range{first, last};
    return ofRanges({&range, 1});
}

CharacterSet CharacterSet::ofRanges(std::span<const CharacterRange> ranges)
{
    std::vector<CharacterRange> rangesOfScalarValues;
    for (const CharacterRange& range : ranges) {
        appendWithoutSurrogates(rangesOfScalarValues, range);
    }
    CharacterSet set;
    set.sortedRanges = sortedAndMerged(std::move(rangesOfScalarValues));
    return set;
}

CharacterSet CharacterSet::asciiDigits()
{
    return ofRange(U'0', U'9');
}

CharacterSet CharacterSet::asciiWordCharacters()
{
    constexpr CharacterRange ranges[] = {{U'a', U'z'}, {U'A', U'Z'}, {U'0', U'9'}, {U'_', U'_'}};
    return ofRanges(ranges);
}

CharacterSet CharacterSet::asciiSpaces()
{
    constexpr CharacterRange ranges[] = {{U'\t', U'\r'}, {U' ', U' '}};
    return ofRanges(ranges);
}

CharacterSet CharacterSet::complement() const
{
    CharacterSet complementSet;
    for (const CharacterRange& alphabetPart : everyCharacter().sortedRanges) {
        char32_t firstMissing = alphabetPart.first;
        bool alphabetPartIsExhausted = false;
        for (const CharacterRange& range : sortedRanges) {
            if (range.last < alphabetPart.first || range.first > alphabetPart.last) {
                continue;
            }
            if (range.first > firstMissing) {
                complementSet.sortedRanges.push_back({firstMissing, range.first - 1});
            }
            if (range.last >= alphabetPart.last) {
                alphabetPartIsExhausted = true;
                break;
            }
            firstMissing = range.last + 1;
        }
        if (!alphabetPartIsExhausted) {
            complementSet.sortedRanges.push_back({firstMissing, alphabetPart.last});
        }
    }
    return complementSet;
}

CharacterSet CharacterSet::joinedWith(const CharacterSet& other) const
{
    std::vector<CharacterRange> ranges = sortedRanges;
    ranges.insert(ranges.end(), other.sortedRanges.begin(), other.sortedRanges.end());
    return ofRanges(ranges);
}

bool CharacterSet::contains(char32_t character) const
{
    const auto firstRangeAfter = std::ranges::upper_bound(sortedRanges, character, {}, &CharacterRange::first);
    return firstRangeAfter != sortedRanges.begin() && character <= std::prev(firstRangeAfter)->last;
}

std::string CharacterSet::describe() const
{
    if (sortedRanges.size() == 1 && sortedRanges.front().first == sortedRanges.front().last) {
        std::string text;
        appendCharacterOfExpression(text, sortedRanges.front().first);
        return text;
    }
    if (*this == everyCharacter()) {
        return ".";
    }
    if (const std::optional<std::string> escape = escapeOfOneLetterFor(*this)) {
        return *escape;
    }
    const CharacterSet complementSet = complement();
    std::string text = "[";
    if (!sortedRanges.empty() && complementSet.sortedRanges.size() < sortedRanges.size()) {
        text.push_back('^');
        appendRanges(text, complementSet.sortedRanges);
    } else {
        appendRanges(text, sortedRanges);
    }
    text.push_back(']');
    return text;
}

}
