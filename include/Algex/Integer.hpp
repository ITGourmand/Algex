#pragma once

#include <cstdint>
#include <optional>

namespace Algex {

using Integer = std::int64_t;

[[nodiscard]] inline std::optional<Integer> sumWithoutOverflow(Integer left, Integer right)
{
    Integer sum = 0;
    if (__builtin_add_overflow(left, right, &sum)) {
        return std::nullopt;
    }
    return sum;
}

[[nodiscard]] inline std::optional<Integer> differenceWithoutOverflow(Integer left, Integer right)
{
    Integer difference = 0;
    if (__builtin_sub_overflow(left, right, &difference)) {
        return std::nullopt;
    }
    return difference;
}

[[nodiscard]] inline std::optional<Integer> productWithoutOverflow(Integer left, Integer right)
{
    Integer product = 0;
    if (__builtin_mul_overflow(left, right, &product)) {
        return std::nullopt;
    }
    return product;
}

// The greatest number that does not exceed the dividend once it is multiplied by the divisor, whatever its sign.
[[nodiscard]] constexpr Integer flooredQuotient(Integer dividend, Integer positiveDivisor)
{
    return dividend / positiveDivisor - (dividend % positiveDivisor < 0 ? 1 : 0);
}

// The remainder that lies between 0 and the divisor, whatever the sign of the dividend.
[[nodiscard]] constexpr Integer flooredRemainder(Integer dividend, Integer positiveDivisor)
{
    const Integer remainder = dividend % positiveDivisor;
    return remainder < 0 ? remainder + positiveDivisor : remainder;
}

}
