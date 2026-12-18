#pragma once

#include "Algex/SourceSpan.hpp"

#include <cstddef>
#include <string>
#include <string_view>

namespace Algex {

// Why a pattern is refused, and where.
struct Diagnostic {
    SourceSpan span;
    std::string message;

    bool operator==(const Diagnostic&) const = default;
};

// Both start at 1; the column counts characters, not bytes.
struct LineAndColumn {
    std::size_t line = 1;
    std::size_t column = 1;

    bool operator==(const LineAndColumn&) const = default;
};

[[nodiscard]] LineAndColumn lineAndColumnOf(std::string_view patternSource, std::size_t byteOffset);

// The message, then the source line with the span underlined:
//   line 1, column 7: rule T is not defined
//     S = 'a' T
//             ^
[[nodiscard]] std::string describeDiagnostic(const Diagnostic& diagnostic, std::string_view patternSource);

}
