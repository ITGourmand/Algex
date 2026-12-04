#pragma once

#include "Algex/Base.hpp"
#include "Algex/ByteSet.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

inline constexpr char32_t maximumCodePoint = 0x10FFFF;

struct CodePointPair {
    char32_t source;
    char32_t target;
};

struct CodePointRange {
    char32_t first;
    char32_t last;

    bool operator==(const CodePointRange&) const = default;
    auto operator<=>(const CodePointRange&) const = default;
};

struct CaseMappingRun {
    char32_t first;
    std::int32_t delta;
    std::uint8_t count;
    std::uint8_t stride;
};

enum class GeneralCategory : std::uint8_t {
    Lu, Ll, Lt, Lm, Lo, Mn, Mc, Me, Nd, Nl, No, Pc, Pd, Ps, Pe,
    Pi, Pf, Po, Sm, Sc, Sk, So, Zs, Zl, Zp, Cc, Cf, Cs, Co, Cn,
};

constexpr bool isUtf8ContinuationByte(unsigned char byte)
{
    return (byte & 0xC0) == 0x80;
}

inline std::size_t decodeWellFormedUtf8(const unsigned char* bytes, std::size_t remaining, char32_t& codePoint)
{
    const unsigned char lead = bytes[0];
    if (lead < 0x80) {
        codePoint = lead;
        return 1;
    }
    if (lead < 0xC2) {
        return 0;
    }
    if (lead < 0xE0) {
        if (remaining < 2 || !isUtf8ContinuationByte(bytes[1])) {
            return 0;
        }
        codePoint = (char32_t{lead} & 0x1F) << 6 | (char32_t{bytes[1]} & 0x3F);
        return 2;
    }
    if (lead < 0xF0) {
        if (remaining < 3) {
            return 0;
        }
        const unsigned char second = bytes[1];
        if (second < (lead == 0xE0 ? 0xA0 : 0x80) || second > (lead == 0xED ? 0x9F : 0xBF) || !isUtf8ContinuationByte(bytes[2])) {
            return 0;
        }
        codePoint = (char32_t{lead} & 0x0F) << 12 | (char32_t{second} & 0x3F) << 6 | (char32_t{bytes[2]} & 0x3F);
        return 3;
    }
    if (lead < 0xF5) {
        if (remaining < 4) {
            return 0;
        }
        const unsigned char second = bytes[1];
        if (second < (lead == 0xF0 ? 0x90 : 0x80) || second > (lead == 0xF4 ? 0x8F : 0xBF) || !isUtf8ContinuationByte(bytes[2]) || !isUtf8ContinuationByte(bytes[3])) {
            return 0;
        }
        codePoint = (char32_t{lead} & 0x07) << 18 | (char32_t{second} & 0x3F) << 12 | (char32_t{bytes[2]} & 0x3F) << 6 | (char32_t{bytes[3]} & 0x3F);
        return 4;
    }
    return 0;
}

[[nodiscard]] std::optional<char32_t> decodeUtf8CodePoint(std::string_view text, std::size_t& position);
void appendUtf8(char32_t codePoint, std::string& output);
[[nodiscard]] std::string encodeUtf8(char32_t codePoint);
[[nodiscard]] std::size_t encodedLengthOf(char32_t codePoint);
[[nodiscard]] bool isScalarValue(char32_t codePoint);

[[nodiscard]] std::span<const CaseMappingRun> simpleUppercaseRuns();
[[nodiscard]] std::span<const CaseMappingRun> simpleLowercaseRuns();
[[nodiscard]] std::span<const CodePointPair> caseOrbitExceptions();
[[nodiscard]] std::span<const std::uint32_t> generalCategoryChanges();
[[nodiscard]] char32_t nextInCaseOrbit(char32_t codePoint);
[[nodiscard]] char32_t simpleUppercase(char32_t codePoint);
[[nodiscard]] char32_t simpleLowercase(char32_t codePoint);
[[nodiscard]] GeneralCategory generalCategoryOf(char32_t codePoint);
[[nodiscard]] bool isUnicodeWordCodePoint(char32_t codePoint);

void appendCodePointsReversed(std::string_view utf8Text, std::string& output);
void appendWithSimpleCase(std::string_view utf8Text, bool toUppercase, std::string& output);
[[nodiscard]] std::string_view codePointSubstring(std::string_view utf8Text, Integer first, Integer length);

class CodePointSet {
public:
    static CodePointSet of(char32_t codePoint);
    static CodePointSet range(char32_t first, char32_t last);
    static CodePointSet everyCodePoint();
    static CodePointSet fromAsciiBytes(const ByteSet& bytes);
    static CodePointSet ofGeneralCategories(std::span<const GeneralCategory> categories);

    void add(char32_t codePoint);
    void addRange(char32_t first, char32_t last);
    void addAll(const CodePointSet& other);

    [[nodiscard]] CodePointSet complemented() const;
    [[nodiscard]] CodePointSet withEveryCase() const;
    [[nodiscard]] bool contains(char32_t codePoint) const;
    [[nodiscard]] bool isEmpty() const { return rangeList.empty(); }
    [[nodiscard]] bool isAscii() const { return rangeList.empty() || rangeList.back().last < 0x80; }
    [[nodiscard]] std::optional<char32_t> onlyCodePoint() const;
    [[nodiscard]] ByteSet asciiBytes() const;
    [[nodiscard]] ByteSet leadBytes() const;
    [[nodiscard]] ByteSet encodedBytes() const;
    [[nodiscard]] std::size_t shortestEncoding() const;
    [[nodiscard]] std::size_t longestEncoding() const;
    [[nodiscard]] const std::vector<CodePointRange>& ranges() const { return rangeList; }
    [[nodiscard]] std::vector<std::vector<ByteSet>> utf8Sequences() const;
    [[nodiscard]] char32_t pickPreferringPrintable(std::uint64_t choice) const;
    [[nodiscard]] std::string describe() const;

    bool operator==(const CodePointSet&) const = default;

private:
    void insertSorted(CodePointRange range);

    std::vector<CodePointRange> rangeList;
};

[[nodiscard]] std::optional<CodePointSet> unicodePropertyNamed(std::string_view name);
[[nodiscard]] const CodePointSet& unicodeWordCodePoints();
[[nodiscard]] const CodePointSet& unicodeWhitespaceCodePoints();

class CodePointMatcher {
public:
    explicit CodePointMatcher(CodePointSet codePoints);

    [[nodiscard]] std::size_t matchLength(const unsigned char* bytes, std::size_t remaining) const
    {
        const unsigned char lead = bytes[0];
        if (lead < 0x80) {
            return asciiMembers.contains(lead) ? 1 : 0;
        }
        char32_t codePoint = 0;
        const std::size_t length = decodeWellFormedUtf8(bytes, remaining, codePoint);
        return length != 0 && containsWide(codePoint) ? length : 0;
    }

    [[nodiscard]] const CodePointSet& members() const { return memberSet; }
    [[nodiscard]] const ByteSet& asciiPart() const { return asciiMembers; }

private:
    [[nodiscard]] bool containsWide(char32_t codePoint) const
    {
        if (everyWideMember) {
            return true;
        }
        if (codePoint < 0x800) {
            const char32_t offset = codePoint - 0x80;
            return (twoByteMembers[offset >> 6] >> (offset & 63)) & 1;
        }
        const auto found = std::upper_bound(longRanges.begin(), longRanges.end(), codePoint, [](char32_t value, const CodePointRange& range) { return value < range.first; });
        return found != longRanges.begin() && std::prev(found)->last >= codePoint;
    }

    CodePointSet memberSet;
    ByteSet asciiMembers;
    std::array<std::uint64_t, 30> twoByteMembers{};
    std::vector<CodePointRange> longRanges;
    bool everyWideMember = false;
};

}
