#pragma once

#include <cstddef>
#include <cstdint>

namespace Algex {

// The three texts of a rule.
enum class RulePart : unsigned char {
    Name,
    Expression,
    Condition,
};

// A range of bytes [begin, end) of one text of one rule; the rules are numbered in the order they are compiled.
struct SourceSpan {
    std::size_t begin = 0;
    std::size_t end = 0;
    std::uint32_t rule = 0;
    RulePart part = RulePart::Expression;

    bool operator==(const SourceSpan&) const = default;
};

[[nodiscard]] constexpr SourceSpan spanCovering(SourceSpan first, SourceSpan last)
{
    return {first.begin, last.end, first.rule, first.part};
}

}
