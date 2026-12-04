#include "Algex/ByteSet.hpp"

#include "Algex/Unicode.hpp"

#include <bit>
#include <format>

namespace Algex {

namespace {

bool isPrintable(unsigned char byte)
{
    return byte >= 0x20 && byte <= 0x7E;
}

std::string describeByteInsideClass(unsigned char byte)
{
    switch (byte) {
    case ']':
    case '\\':
    case '^':
    case '-':
        return std::string{'\\', static_cast<char>(byte)};
    default:
        return describeByte(byte);
    }
}

}

ByteSet ByteSet::of(unsigned char byte)
{
    ByteSet set;
    set.add(byte);
    return set;
}

ByteSet ByteSet::range(unsigned char first, unsigned char last)
{
    ByteSet set;
    set.addRange(first, last);
    return set;
}

ByteSet ByteSet::everyByte()
{
    return ByteSet{}.complemented();
}

ByteSet ByteSet::everyByteExceptNewline()
{
    return ByteSet::of('\n').complemented();
}

ByteSet ByteSet::digits()
{
    return ByteSet::range('0', '9');
}

ByteSet ByteSet::wordCharacters()
{
    ByteSet set = ByteSet::range('a', 'z');
    set.addRange('A', 'Z');
    set.addRange('0', '9');
    set.add('_');
    return set;
}

ByteSet ByteSet::whitespace()
{
    ByteSet set = ByteSet::range('\t', '\r');
    set.add(' ');
    return set;
}

void ByteSet::add(unsigned char byte)
{
    words[byte >> 6] |= std::uint64_t{1} << (byte & 63);
}

void ByteSet::addRange(unsigned char first, unsigned char last)
{
    for (unsigned int byte = first; byte <= last; ++byte) {
        add(static_cast<unsigned char>(byte));
    }
}

void ByteSet::addAll(const ByteSet& other)
{
    for (std::size_t word = 0; word < words.size(); ++word) {
        words[word] |= other.words[word];
    }
}

ByteSet ByteSet::complemented() const
{
    ByteSet result;
    for (std::size_t word = 0; word < words.size(); ++word) {
        result.words[word] = ~words[word];
    }
    return result;
}

ByteSet ByteSet::withBothLetterCases() const
{
    ByteSet result = *this;
    for (unsigned char letter = 'a'; letter <= 'z'; ++letter) {
        const auto upper = static_cast<unsigned char>(letter - ('a' - 'A'));
        if (contains(letter) || contains(upper)) {
            result.add(letter);
            result.add(upper);
        }
    }
    return result;
}

bool ByteSet::isEmpty() const
{
    return (words[0] | words[1] | words[2] | words[3]) == 0;
}

bool ByteSet::isEveryByte() const
{
    return (words[0] & words[1] & words[2] & words[3]) == ~std::uint64_t{0};
}

bool ByteSet::intersects(const ByteSet& other) const
{
    for (std::size_t word = 0; word < words.size(); ++word) {
        if (words[word] & other.words[word]) {
            return true;
        }
    }
    return false;
}

std::size_t ByteSet::size() const
{
    std::size_t total = 0;
    for (std::uint64_t word : words) {
        total += static_cast<std::size_t>(std::popcount(word));
    }
    return total;
}

std::optional<unsigned char> ByteSet::onlyByte() const
{
    if (size() != 1) {
        return std::nullopt;
    }
    for (std::size_t word = 0; word < words.size(); ++word) {
        if (words[word]) {
            return static_cast<unsigned char>(word * 64 + static_cast<std::size_t>(std::countr_zero(words[word])));
        }
    }
    return std::nullopt;
}

unsigned char ByteSet::pickPreferringPrintable(std::uint64_t choice) const
{
    std::size_t printableCount = 0;
    for (unsigned int byte = 0x20; byte <= 0x7E; ++byte) {
        printableCount += contains(static_cast<unsigned char>(byte)) ? 1 : 0;
    }
    const bool restrictToPrintable = printableCount > 0;
    const std::size_t candidateCount = restrictToPrintable ? printableCount : size();
    if (candidateCount == 0) {
        return 0;
    }
    std::size_t remaining = static_cast<std::size_t>(choice % candidateCount);
    for (unsigned int byte = 0; byte < 256; ++byte) {
        const auto candidate = static_cast<unsigned char>(byte);
        if (!contains(candidate) || (restrictToPrintable && !isPrintable(candidate))) {
            continue;
        }
        if (remaining == 0) {
            return candidate;
        }
        --remaining;
    }
    return 0;
}

std::string ByteSet::describe() const
{
    if (isEveryByte()) {
        return "any byte";
    }
    if (*this == everyByteExceptNewline()) {
        return "any character except \\n";
    }
    if (const auto single = onlyByte()) {
        return std::format("'{}'", describeByte(*single));
    }
    if (*this == digits()) {
        return "a digit \\d";
    }
    if (*this == wordCharacters()) {
        return "a word character \\w";
    }
    if (*this == whitespace()) {
        return "a whitespace \\s";
    }
    const bool showComplement = size() > 128;
    const ByteSet shown = showComplement ? complemented() : *this;
    std::string description = showComplement ? "[^" : "[";
    unsigned int byte = 0;
    while (byte < 256) {
        if (!shown.contains(static_cast<unsigned char>(byte))) {
            ++byte;
            continue;
        }
        unsigned int runEnd = byte;
        while (runEnd + 1 < 256 && shown.contains(static_cast<unsigned char>(runEnd + 1))) {
            ++runEnd;
        }
        description += describeByteInsideClass(static_cast<unsigned char>(byte));
        if (runEnd >= byte + 2) {
            description += '-';
            description += describeByteInsideClass(static_cast<unsigned char>(runEnd));
        } else if (runEnd == byte + 1) {
            description += describeByteInsideClass(static_cast<unsigned char>(runEnd));
        }
        byte = runEnd + 1;
    }
    description += ']';
    return description;
}

std::string describeByte(unsigned char byte)
{
    switch (byte) {
    case '\n':
        return "\\n";
    case '\r':
        return "\\r";
    case '\t':
        return "\\t";
    case '\0':
        return "\\0";
    default:
        break;
    }
    if (isPrintable(byte)) {
        return std::string(1, static_cast<char>(byte));
    }
    return std::format("\\x{:02X}", static_cast<unsigned int>(byte));
}

std::string displayText(std::string_view bytes)
{
    std::string shown;
    for (std::size_t position = 0; position < bytes.size();) {
        const std::size_t start = position;
        if (static_cast<unsigned char>(bytes[start]) >= 0x80) {
            const auto codePoint = decodeUtf8CodePoint(bytes, position);
            if (codePoint && *codePoint >= 0xA0) {
                shown.append(bytes.substr(start, position - start));
                continue;
            }
            position = start;
        }
        shown += describeByte(static_cast<unsigned char>(bytes[position++]));
    }
    return shown;
}

std::string describeCharacterAt(std::string_view text, std::size_t position)
{
    std::size_t end = position;
    if (decodeUtf8CodePoint(text, end)) {
        return displayText(text.substr(position, end - position));
    }
    return describeByte(static_cast<unsigned char>(text[position]));
}

std::string quoteForDisplay(std::string_view bytes)
{
    return std::format("\"{}\"", displayText(bytes));
}

}
