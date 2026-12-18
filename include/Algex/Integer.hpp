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

}
