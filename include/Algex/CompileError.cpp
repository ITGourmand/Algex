#include "Algex/CompileError.hpp"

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
    const bool inPattern = errorSource == ErrorSource::Pattern;
    const std::string_view sourceText = inPattern ? patternText : conditionText;
    const std::size_t clampedPosition = std::min(errorPosition, sourceText.size());
    std::size_t lineStart = 0;
    if (clampedPosition > 0) {
        const std::size_t previousNewline = sourceText.rfind('\n', clampedPosition - 1);
        lineStart = previousNewline == std::string_view::npos ? 0 : previousNewline + 1;
    }
    const std::size_t lineEnd = std::min(sourceText.find('\n', clampedPosition), sourceText.size());
    std::string caretLine;
    for (std::size_t index = lineStart; index < clampedPosition; ++index) {
        caretLine += sourceText[index] == '\t' ? '\t' : ' ';
    }
    return std::format("Error in {} at position {}: {}\n  {}\n  {}^",
        inPattern ? "the pattern" : "the condition",
        errorPosition,
        errorMessage,
        sourceText.substr(lineStart, lineEnd - lineStart),
        caretLine);
}

}
