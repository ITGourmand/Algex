#pragma once

#include "Algex/Diagnostic.hpp"
#include "Algex/PatternSyntax.hpp"

#include <cstddef>
#include <expected>
#include <string_view>

namespace Algex {

// How deep a pattern may nest: parentheses, prefix operators, suffixes stacked on one item and chains of arithmetic
// operators all count. Deeper patterns are refused, so that reading and translating one never exhausts the stack.
inline constexpr std::size_t maximumNestingOfAPattern = 256;

// The grammar is in docs/syntax.md. Stops at the first syntax error.
[[nodiscard]] std::expected<PatternSyntax, Diagnostic> parsePattern(std::string_view patternSource);

}
