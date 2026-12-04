#include "Algex/CompileError.hpp"

#include "Algex/TextOffsets.hpp"

#include <algorithm>
#include <format>

namespace Algex {

CompileError::CompileError(ErrorSource source, std::size_t position, std::string message)
    : errorSource(source)
    , errorPosition(position)
    , errorMessage(std::move(message))
{
}

std::string CompileError::describe(std::string_view patternText, std::string_view conditionText) const
{
    return describeAtPosition("Error", errorSource, errorPosition, errorMessage, patternText, conditionText);
}

std::string describeAtPosition(std::string_view heading, ErrorSource source, std::size_t position, std::string_view message, std::string_view patternText, std::string_view conditionText)
{
    const bool inPattern = source == ErrorSource::Pattern;
    const std::string_view sourceText = inPattern ? patternText : conditionText;
    const std::size_t clampedPosition = std::min(position, sourceText.size());
    std::size_t lineStart = 0;
    if (clampedPosition > 0) {
        const std::size_t previousNewline = sourceText.rfind('\n', clampedPosition - 1);
        lineStart = previousNewline == std::string_view::npos ? 0 : previousNewline + 1;
    }
    const std::size_t lineEnd = std::min(sourceText.find('\n', clampedPosition), sourceText.size());
    std::string caretLine;
    for (std::size_t index = lineStart; index < clampedPosition; ++index) {
        const auto byte = static_cast<unsigned char>(sourceText[index]);
        if ((byte & 0xC0) != 0x80) {
            caretLine += byte == '\t' ? '\t' : ' ';
        }
    }
    return std::format("{} in {} at position {}: {}\n  {}\n  {}^",
        heading,
        inPattern ? "the pattern" : "the condition",
        countCharacters(sourceText.substr(0, clampedPosition)) + (position - clampedPosition),
        message,
        sourceText.substr(lineStart, lineEnd - lineStart),
        caretLine);
}

}
