#pragma once

#include "Algex/Diagnostic.hpp"
#include "Algex/PatternSyntax.hpp"

#include <cstddef>
#include <expected>
#include <span>
#include <vector>

namespace Algex {

// How deep a rule may nest: parentheses, suffixes, prefix operators and chains of arithmetic operators all count.
// Deeper rules are refused, so that reading and translating one never exhausts the stack.
inline constexpr std::size_t maximumNestingOfARule = 256;

// Reads the name, the expression and the condition of each rule; the grammar is in docs/syntax.md.
// The first rule is the one that is compiled, and there is at least one. When texts hold mistakes, answers the first
// mistake of each of them.
[[nodiscard]] std::expected<PatternSyntax, std::vector<Diagnostic>> parseRules(std::span<const RuleSource> rules);

}
