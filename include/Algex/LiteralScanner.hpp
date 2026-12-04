#pragma once

#include "Algex/ByteSet.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace Algex {

[[nodiscard]] std::uint8_t rarityOf(unsigned char byte);

struct LiteralCursor {
    std::size_t nextAnchor = std::string_view::npos;
    std::size_t nextOtherCase = std::string_view::npos;
};

class LiteralScanner {
public:
    LiteralScanner() = default;
    LiteralScanner(std::string literalText, bool ignoringAsciiCase);

    [[nodiscard]] bool isEmpty() const { return literal.empty(); }
    [[nodiscard]] std::size_t size() const { return literal.size(); }
    [[nodiscard]] const std::string& text() const { return literal; }
    [[nodiscard]] bool ignoresCase() const { return ignoringCase; }
    [[nodiscard]] std::uint8_t rarity() const { return anchorRarity; }
    [[nodiscard]] ByteSet firstBytes() const;
    [[nodiscard]] std::size_t find(std::string_view text, std::size_t from, LiteralCursor& cursor) const;
    [[nodiscard]] std::size_t find(std::string_view text, std::size_t from) const
    {
        LiteralCursor cursor;
        return find(text, from, cursor);
    }
    [[nodiscard]] bool occursAt(std::string_view text, std::size_t position) const;

private:
    std::string literal;
    bool ignoringCase = false;
    std::size_t anchorIndex = 0;
    unsigned char anchorByte = 0;
    unsigned char anchorOtherCase = 0;
    std::uint8_t anchorRarity = 0;
};

}
