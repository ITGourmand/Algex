#include "Algex/Pattern.hpp"
#include "Algex/TextOffsets.hpp"
#include "tools/TestFramework.hpp"

#include <cstdint>
#include <string>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

std::size_t naiveUnitsBefore(std::string_view text, std::size_t byteOffset, TextUnit unit)
{
    std::size_t units = 0;
    for (std::size_t position = 0; position < byteOffset && position < text.size(); ++position) {
        const auto byte = static_cast<unsigned char>(text[position]);
        if ((byte & 0xC0) == 0x80) {
            continue;
        }
        units += byte >= 0xF0 && unit == TextUnit::Utf16CodeUnit ? 2 : 1;
    }
    return units;
}

std::string mixedText(std::size_t characterCount)
{
    static constexpr std::string_view alphabet[] = {"a", "\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x98\x80", "z", "\xCE\xBB"};
    std::string text;
    std::uint64_t state = 0x9E3779B97F4A7C15ULL;
    for (std::size_t index = 0; index < characterCount; ++index) {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        text += alphabet[state % std::size(alphabet)];
    }
    return text;
}

}

ALGEX_TEST(TextOffsets, AsciiTextsAreTheIdentity)
{
    const std::string text(100, 'x');
    const TextOffsets offsets(text, TextUnit::Utf16CodeUnit);
    expectTrue(offsets.isIdentity(), "ASCII text detected");
    expectEqual(offsets.unitsBefore(42), std::size_t{42});
    expectEqual(offsets.byteOffsetOf(42), std::size_t{42});
    expectEqual(offsets.byteOffsetOf(1000), std::size_t{100}, "an index past the end clamps");
    for (std::size_t length = 0; length < 70; ++length) {
        std::string probe(length, 'a');
        expectTrue(isAsciiText(probe), "all-ASCII probe");
        if (length > 0) {
            probe[length - 1] = '\xC3';
            expectTrue(!isAsciiText(probe), std::format("high byte at {} detected", length - 1));
        }
    }
}

ALGEX_TEST(TextOffsets, CodePointsAndUtf16UnitsDiffer)
{
    const std::string_view text = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80" "b";
    const TextOffsets codePoints(text, TextUnit::CodePoint);
    const TextOffsets utf16(text, TextUnit::Utf16CodeUnit);
    const std::size_t boundaries[] = {0, 1, 3, 6, 10, 11};
    const std::size_t codePointIndices[] = {0, 1, 2, 3, 4, 5};
    const std::size_t utf16Indices[] = {0, 1, 2, 3, 5, 6};
    for (std::size_t index = 0; index < std::size(boundaries); ++index) {
        expectEqual(codePoints.unitsBefore(boundaries[index]), codePointIndices[index], "code point index");
        expectEqual(utf16.unitsBefore(boundaries[index]), utf16Indices[index], "UTF-16 index");
        expectEqual(codePoints.byteOffsetOf(codePointIndices[index]), boundaries[index], "byte offset of a code point");
        expectEqual(utf16.byteOffsetOf(utf16Indices[index]), boundaries[index], "byte offset of a UTF-16 unit");
    }
    expectEqual(codePoints.unitsBefore(2), std::size_t{2}, "a byte inside a character rounds after it");
    expectEqual(utf16.unitsBefore(8), std::size_t{5}, "a byte inside an astral character rounds after it");
    expectEqual(utf16.byteOffsetOf(4), std::size_t{10}, "the middle of a surrogate pair rounds after it");
    expectEqual(codePoints.unitCount(), std::size_t{5});
    expectEqual(utf16.unitCount(), std::size_t{6});
}

ALGEX_TEST(TextOffsets, LongTextsAgreeWithANaiveCount)
{
    const std::string text = mixedText(1500);
    for (const TextUnit unit : {TextUnit::CodePoint, TextUnit::Utf16CodeUnit}) {
        const TextOffsets offsets(text, unit);
        expectTrue(!offsets.isIdentity(), "mixed text is not ASCII");
        std::size_t mismatches = 0;
        for (std::size_t byteOffset = 0; byteOffset <= text.size(); ++byteOffset) {
            const std::size_t units = offsets.unitsBefore(byteOffset);
            mismatches += units != naiveUnitsBefore(text, byteOffset, unit);
            const bool atBoundary = byteOffset == text.size() || (static_cast<unsigned char>(text[byteOffset]) & 0xC0) != 0x80;
            if (atBoundary) {
                mismatches += offsets.byteOffsetOf(units) != byteOffset;
            }
        }
        expectEqual(mismatches, std::size_t{0}, "offsets agree with the naive count and round-trip at boundaries");
    }
}

ALGEX_TEST(TextOffsets, HumanReadablePositionsCountCharacters)
{
    expectEqual(countCharacters("a\xC3\xA9\xF0\x9F\x98\x80"), std::size_t{3});
    const auto compiled = Pattern::compile("\xC3\xA9(");
    expectTrue(!compiled.has_value(), "an unclosed group is an error");
    if (!compiled) {
        expectEqual(compiled.error().position(), std::size_t{2}, "the API keeps byte offsets");
        expectEqual(compiled.error().describe("\xC3\xA9(", ""), std::string("Error in the pattern at position 1: missing `)` to close this group\n  \xC3\xA9(\n   ^"));
    }
}
