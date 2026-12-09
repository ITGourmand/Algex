#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace Algex {

using Integer = std::int64_t;

inline constexpr std::size_t maximumGroupNesting = 250;
inline constexpr std::size_t maximumExpressionNesting = 100;
inline constexpr std::size_t maximumExpressionDepth = 1000;
using VariableIndex = std::uint32_t;
using ConstraintIndex = std::uint32_t;
using ProgramCounter = std::uint32_t;
using NodeIndex = std::uint32_t;
using VariableMask = std::uint64_t;

inline constexpr std::size_t maximumVariableCount = 64;
inline constexpr Integer unboundedCount = std::numeric_limits<Integer>::max();
inline constexpr VariableIndex noVariable = std::numeric_limits<VariableIndex>::max();
inline constexpr ConstraintIndex noConstraint = std::numeric_limits<ConstraintIndex>::max();
inline constexpr NodeIndex noNode = std::numeric_limits<NodeIndex>::max();
inline constexpr std::size_t unsetPosition = std::numeric_limits<std::size_t>::max();

constexpr VariableMask maskOf(VariableIndex variable)
{
    return VariableMask{1} << variable;
}

constexpr VariableIndex lowestVariableIn(VariableMask mask)
{
    return static_cast<VariableIndex>(std::countr_zero(mask));
}

constexpr bool isWordByte(unsigned char byte)
{
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') || byte == '_';
}

constexpr unsigned char toLowerAscii(unsigned char byte)
{
    return (byte >= 'A' && byte <= 'Z') ? static_cast<unsigned char>(byte + ('a' - 'A')) : byte;
}

struct PatternOptions {
    bool caseInsensitive = false;
    bool multiline = false;
    bool dotMatchesNewline = false;
    bool extendedSyntax = false;
    bool unicode = true;
};

struct MatchLimits {
    std::uint64_t maximumBacktracks = 0;
};

}
