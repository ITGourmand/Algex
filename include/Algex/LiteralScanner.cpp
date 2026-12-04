#include "Algex/LiteralScanner.hpp"

#include "Algex/Base.hpp"

#include <array>
#include <cstring>

namespace Algex {

namespace {

constexpr std::string_view bytesFromMostCommon = " etaoinsrhldcum\nfpgwyb,.vk0123456789-_/:\"'=()ETASIONRCDLMPBHFGWUVKYxjqzJXQZ;\t\r><[]{}*#!?+&%@$|\\^~`";

constexpr std::array<std::uint8_t, 256> rarityTable = [] {
    std::array<std::uint8_t, 256> rarity{};
    for (unsigned byte = 0; byte < 256; ++byte) {
        if (byte >= 0x80 && byte <= 0xBF) {
            rarity[byte] = 100;
        } else if (byte == 0xC3 || byte == 0xC2 || byte == 0xE2) {
            rarity[byte] = 110;
        } else if (byte >= 0xC4) {
            rarity[byte] = 160;
        } else {
            rarity[byte] = 250;
        }
    }
    for (std::size_t rank = 0; rank < bytesFromMostCommon.size(); ++rank) {
        rarity[static_cast<unsigned char>(bytesFromMostCommon[rank])] = static_cast<std::uint8_t>(rank);
    }
    return rarity;
}();

unsigned char otherAsciiCase(unsigned char byte)
{
    if (byte >= 'a' && byte <= 'z') {
        return static_cast<unsigned char>(byte - ('a' - 'A'));
    }
    if (byte >= 'A' && byte <= 'Z') {
        return static_cast<unsigned char>(byte + ('a' - 'A'));
    }
    return byte;
}

}

std::uint8_t rarityOf(unsigned char byte)
{
    return rarityTable[byte];
}

LiteralScanner::LiteralScanner(std::string literalText, bool ignoringAsciiCase)
    : literal(std::move(literalText))
    , ignoringCase(ignoringAsciiCase)
{
    if (ignoringCase) {
        for (char& character : literal) {
            character = static_cast<char>(toLowerAscii(static_cast<unsigned char>(character)));
        }
    }
    for (std::size_t index = 0; index < literal.size(); ++index) {
        const auto byte = static_cast<unsigned char>(literal[index]);
        const unsigned char other = ignoringCase ? otherAsciiCase(byte) : byte;
        const std::uint8_t rarity = std::min(rarityOf(byte), rarityOf(other));
        if (index == 0 || rarity > anchorRarity) {
            anchorIndex = index;
            anchorByte = byte;
            anchorOtherCase = other;
            anchorRarity = rarity;
        }
    }
}

ByteSet LiteralScanner::firstBytes() const
{
    if (literal.empty()) {
        return ByteSet::everyByte();
    }
    const auto first = static_cast<unsigned char>(literal.front());
    ByteSet bytes = ByteSet::of(first);
    if (ignoringCase) {
        bytes.add(otherAsciiCase(first));
    }
    return bytes;
}

bool LiteralScanner::occursAt(std::string_view text, std::size_t position) const
{
    if (position > text.size() || text.size() - position < literal.size()) {
        return false;
    }
    if (!ignoringCase) {
        return std::memcmp(text.data() + position, literal.data(), literal.size()) == 0;
    }
    for (std::size_t index = 0; index < literal.size(); ++index) {
        if (toLowerAscii(static_cast<unsigned char>(text[position + index])) != static_cast<unsigned char>(literal[index])) {
            return false;
        }
    }
    return true;
}

std::size_t LiteralScanner::find(std::string_view text, std::size_t from, LiteralCursor& cursor) const
{
    if (from > text.size() || text.size() - from < literal.size()) {
        return std::string_view::npos;
    }
    if (literal.empty()) {
        return from;
    }
    const char* data = text.data();
    const std::size_t lastAnchor = text.size() - literal.size() + anchorIndex;
    const auto locate = [&](unsigned char byte, std::size_t position) {
        const void* found = std::memchr(data + position, byte, lastAnchor - position + 1);
        return found ? static_cast<std::size_t>(static_cast<const char*>(found) - data) : text.size();
    };
    std::size_t searchFrom = from + anchorIndex;
    while (searchFrom <= lastAnchor) {
        if (cursor.nextAnchor == std::string_view::npos || cursor.nextAnchor < searchFrom) {
            cursor.nextAnchor = locate(anchorByte, searchFrom);
        }
        std::size_t anchor = cursor.nextAnchor;
        if (anchorOtherCase != anchorByte) {
            if (cursor.nextOtherCase == std::string_view::npos || cursor.nextOtherCase < searchFrom) {
                cursor.nextOtherCase = locate(anchorOtherCase, searchFrom);
            }
            anchor = std::min(anchor, cursor.nextOtherCase);
        }
        if (anchor > lastAnchor) {
            return std::string_view::npos;
        }
        if (occursAt(text, anchor - anchorIndex)) {
            return anchor - anchorIndex;
        }
        searchFrom = anchor + 1;
    }
    return std::string_view::npos;
}

}
