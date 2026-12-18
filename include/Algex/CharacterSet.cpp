#include "Algex/CharacterSet.hpp"

#include "Algex/Utf8.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <iterator>

namespace Algex {

namespace {

constexpr char32_t lastCharacterBeforeSurrogates = 0xD7FF;
constexpr char32_t firstCharacterAfterSurrogates = 0xE000;
constexpr char32_t lastCharacter = 0x10FFFF;

void appendCharacterOfSet(std::string& text, char32_t character)
{
    if (character == U']' || character == U'[' || character == U'\\' || character == U'^' || character == U'-') {
        text.push_back('\\');
        text.push_back(static_cast<char>(character));
    } else {
        appendCharacterWithEscapes(text, character, U'\0');
    }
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

}

void appendCharacterWithEscapes(std::string& text, char32_t character, char32_t quote)
{
    switch (character) {
    case U'\n': text += "\\n"; return;
    case U'\r': text += "\\r"; return;
    case U'\t': text += "\\t"; return;
    case U'\\': text += "\\\\"; return;
    default: break;
    }
    if (character == quote) {
        text.push_back('\\');
        text.push_back(static_cast<char>(character));
    } else if (character < 0x20 || (character >= 0x7F && character < 0xA0)) {
        text += std::format("\\u{{{:X}}}", static_cast<std::uint32_t>(character));
    } else {
        appendUtf8(text, character);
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
    CharacterSet set;
    last = std::min(last, lastCharacter);
    if (first <= std::min(last, lastCharacterBeforeSurrogates)) {
        set.sortedRanges.push_back({first, std::min(last, lastCharacterBeforeSurrogates)});
    }
    if (std::max(first, firstCharacterAfterSurrogates) <= last) {
        set.sortedRanges.push_back({std::max(first, firstCharacterAfterSurrogates), last});
    }
    return set;
}

void CharacterSet::insertRange(CharacterRange range)
{
    const auto touchesOrFollows = [&](const CharacterRange& existing) { return existing.last + 1 >= range.first; };
    const auto firstMerged = std::ranges::find_if(sortedRanges, touchesOrFollows);
    auto afterLastMerged = firstMerged;
    while (afterLastMerged != sortedRanges.end() && afterLastMerged->first <= range.last + 1) {
        range.first = std::min(range.first, afterLastMerged->first);
        range.last = std::max(range.last, afterLastMerged->last);
        ++afterLastMerged;
    }
    const auto insertionPoint = sortedRanges.erase(firstMerged, afterLastMerged);
    sortedRanges.insert(insertionPoint, range);
}

void CharacterSet::insert(const CharacterSet& other)
{
    for (const CharacterRange& range : other.sortedRanges) {
        insertRange(range);
    }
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

bool CharacterSet::contains(char32_t character) const
{
    const auto firstRangeAfter = std::ranges::upper_bound(sortedRanges, character, {}, &CharacterRange::first);
    return firstRangeAfter != sortedRanges.begin() && character <= std::prev(firstRangeAfter)->last;
}

std::string CharacterSet::describe() const
{
    if (sortedRanges.size() == 1 && sortedRanges.front().first == sortedRanges.front().last) {
        std::string text = "'";
        appendCharacterWithEscapes(text, sortedRanges.front().first, U'\'');
        text.push_back('\'');
        return text;
    }
    if (*this == everyCharacter()) {
        return ".";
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
