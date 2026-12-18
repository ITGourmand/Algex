#include "Algex/Diagnostic.hpp"

#include <algorithm>
#include <format>

namespace Algex {

namespace {

constexpr bool startsCharacter(char byte)
{
    return (static_cast<unsigned char>(byte) & 0xC0) != 0x80;
}

std::size_t characterCount(std::string_view text)
{
    return static_cast<std::size_t>(std::ranges::count_if(text, startsCharacter));
}

std::size_t startOfLineContaining(std::string_view patternSource, std::size_t byteOffset)
{
    const std::size_t previousLineBreak = byteOffset == 0 ? std::string_view::npos : patternSource.rfind('\n', byteOffset - 1);
    return previousLineBreak == std::string_view::npos ? 0 : previousLineBreak + 1;
}

}

LineAndColumn lineAndColumnOf(std::string_view patternSource, std::size_t byteOffset)
{
    byteOffset = std::min(byteOffset, patternSource.size());
    const std::size_t lineStart = startOfLineContaining(patternSource, byteOffset);
    const std::size_t precedingLineBreaks = static_cast<std::size_t>(std::ranges::count(patternSource.substr(0, lineStart), '\n'));
    return {precedingLineBreaks + 1, characterCount(patternSource.substr(lineStart, byteOffset - lineStart)) + 1};
}

std::string describeDiagnostic(const Diagnostic& diagnostic, std::string_view patternSource)
{
    const std::size_t spanBegin = std::min(diagnostic.span.begin, patternSource.size());
    const std::size_t lineStart = startOfLineContaining(patternSource, spanBegin);
    std::size_t lineEnd = patternSource.find('\n', spanBegin);
    if (lineEnd == std::string_view::npos) {
        lineEnd = patternSource.size();
    }
    const std::size_t underlinedEnd = std::clamp(diagnostic.span.end, spanBegin, lineEnd);

    std::string sourceLine(patternSource.substr(lineStart, lineEnd - lineStart));
    std::ranges::replace(sourceLine, '\t', ' ');
    std::erase(sourceLine, '\r');

    const LineAndColumn position = lineAndColumnOf(patternSource, spanBegin);
    const std::size_t underlineLength = std::max<std::size_t>(1, characterCount(patternSource.substr(spanBegin, underlinedEnd - spanBegin)));
    return std::format("line {}, column {}: {}\n  {}\n  {}{}", position.line, position.column, diagnostic.message, sourceLine,
        std::string(position.column - 1, ' '), std::string(underlineLength, '^'));
}

}
