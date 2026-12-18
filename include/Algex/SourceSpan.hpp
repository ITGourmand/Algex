#pragma once

#include <cstddef>

namespace Algex {

// A range of bytes of the pattern source: [begin, end).
struct SourceSpan {
    std::size_t begin = 0;
    std::size_t end = 0;

    bool operator==(const SourceSpan&) const = default;
};

[[nodiscard]] constexpr SourceSpan spanCovering(SourceSpan first, SourceSpan last)
{
    return {first.begin, last.end};
}

}
