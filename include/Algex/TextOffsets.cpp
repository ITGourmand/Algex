#include "Algex/TextOffsets.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace Algex {

namespace {

constexpr bool isContinuationByte(unsigned char byte)
{
    return (byte & 0xC0) == 0x80;
}

}

bool isAsciiText(std::string_view text)
{
    constexpr std::uint64_t highBits = 0x8080808080808080ULL;
    std::size_t position = 0;
    for (; position + 32 <= text.size(); position += 32) {
        std::uint64_t words[4];
        std::memcpy(words, text.data() + position, sizeof(words));
        if (((words[0] | words[1] | words[2] | words[3]) & highBits) != 0) {
            return false;
        }
    }
    for (; position < text.size(); ++position) {
        if (static_cast<unsigned char>(text[position]) >= 0x80) {
            return false;
        }
    }
    return true;
}

std::size_t countCharacters(std::string_view utf8Text)
{
    return static_cast<std::size_t>(std::ranges::count_if(utf8Text, [](char byte) { return !isContinuationByte(static_cast<unsigned char>(byte)); }));
}

TextOffsets::TextOffsets(std::string_view utf8Text, TextUnit textUnit)
    : TextOffsets(utf8Text, textUnit, isAsciiText(utf8Text))
{
}

TextOffsets::TextOffsets(std::string_view utf8Text, TextUnit textUnit, bool textIsAscii)
    : text(utf8Text)
    , unit(textUnit)
    , asciiOnly(textIsAscii)
{
    if (asciiOnly) {
        return;
    }
    unitsBeforeBlock.reserve(text.size() / bytesPerBlock + 1);
    std::size_t units = 0;
    for (std::size_t position = 0; position < text.size(); ++position) {
        if (position % bytesPerBlock == 0) {
            unitsBeforeBlock.push_back(units);
        }
        units += unitsOfByte(static_cast<unsigned char>(text[position]));
    }
    if (text.size() % bytesPerBlock == 0) {
        unitsBeforeBlock.push_back(units);
    }
}

std::size_t TextOffsets::unitsOfByte(unsigned char byte) const
{
    if (byte < 0x80) {
        return 1;
    }
    if (isContinuationByte(byte)) {
        return 0;
    }
    return byte >= 0xF0 && unit == TextUnit::Utf16CodeUnit ? 2 : 1;
}

std::size_t TextOffsets::unitsBefore(std::size_t byteOffset) const
{
    byteOffset = std::min(byteOffset, text.size());
    if (asciiOnly) {
        return byteOffset;
    }
    const std::size_t block = byteOffset / bytesPerBlock;
    std::size_t units = unitsBeforeBlock[block];
    for (std::size_t position = block * bytesPerBlock; position < byteOffset; ++position) {
        units += unitsOfByte(static_cast<unsigned char>(text[position]));
    }
    return units;
}

std::size_t TextOffsets::byteOffsetOf(std::size_t unitIndex) const
{
    if (asciiOnly) {
        return std::min(unitIndex, text.size());
    }
    const auto firstBlockAfter = std::upper_bound(unitsBeforeBlock.begin(), unitsBeforeBlock.end(), unitIndex);
    const std::size_t block = static_cast<std::size_t>(firstBlockAfter - unitsBeforeBlock.begin()) - 1;
    std::size_t units = unitsBeforeBlock[block];
    for (std::size_t position = block * bytesPerBlock; position < text.size(); ++position) {
        const auto byte = static_cast<unsigned char>(text[position]);
        if (isContinuationByte(byte)) {
            continue;
        }
        if (units >= unitIndex) {
            return position;
        }
        units += unitsOfByte(byte);
    }
    return text.size();
}

}
