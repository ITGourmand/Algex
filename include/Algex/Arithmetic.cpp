#include "Algex/Arithmetic.hpp"

#include <array>
#include <limits>

namespace Algex::Arithmetic {

namespace {

__extension__ typedef unsigned __int128 UnsignedWide;

constexpr Integer smallestInteger = std::numeric_limits<Integer>::min();

std::uint64_t multiplyModulo(std::uint64_t left, std::uint64_t right, std::uint64_t modulus)
{
    return static_cast<std::uint64_t>(static_cast<UnsignedWide>(left) * right % modulus);
}

std::uint64_t powerModulo(std::uint64_t base, std::uint64_t exponent, std::uint64_t modulus)
{
    std::uint64_t result = 1;
    base %= modulus;
    while (exponent > 0) {
        if (exponent & 1) {
            result = multiplyModulo(result, base, modulus);
        }
        base = multiplyModulo(base, base, modulus);
        exponent >>= 1;
    }
    return result;
}

constexpr std::array<std::uint64_t, 12> millerRabinWitnesses{2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37};

}

EvaluationStatus negate(Integer value, Integer& result)
{
    if (value == smallestInteger) {
        return EvaluationStatus::Overflow;
    }
    result = -value;
    return EvaluationStatus::Valid;
}

EvaluationStatus absolute(Integer value, Integer& result)
{
    if (value == smallestInteger) {
        return EvaluationStatus::Overflow;
    }
    result = value < 0 ? -value : value;
    return EvaluationStatus::Valid;
}

EvaluationStatus floorDivide(Integer dividend, Integer divisor, Integer& quotient)
{
    if (divisor == 0) {
        return EvaluationStatus::DivisionByZero;
    }
    if (dividend == smallestInteger && divisor == -1) {
        return EvaluationStatus::Overflow;
    }
    quotient = dividend / divisor;
    if (dividend % divisor != 0 && ((dividend < 0) != (divisor < 0))) {
        --quotient;
    }
    return EvaluationStatus::Valid;
}

EvaluationStatus floorModulo(Integer dividend, Integer divisor, Integer& remainder)
{
    if (divisor == 0) {
        return EvaluationStatus::DivisionByZero;
    }
    if (divisor == -1) {
        remainder = 0;
        return EvaluationStatus::Valid;
    }
    remainder = dividend % divisor;
    if (remainder != 0 && ((remainder < 0) != (divisor < 0))) {
        remainder += divisor;
    }
    return EvaluationStatus::Valid;
}

EvaluationStatus power(Integer base, Integer exponent, Integer& result)
{
    if (exponent < 0) {
        return EvaluationStatus::NegativeExponent;
    }
    Integer accumulated = 1;
    Integer square = base;
    while (exponent > 0) {
        if ((exponent & 1) && !multiplyWithoutOverflow(accumulated, square, accumulated)) {
            return EvaluationStatus::Overflow;
        }
        exponent >>= 1;
        if (exponent > 0 && !multiplyWithoutOverflow(square, square, square)) {
            return EvaluationStatus::Overflow;
        }
    }
    result = accumulated;
    return EvaluationStatus::Valid;
}

EvaluationStatus greatestCommonDivisor(Integer left, Integer right, Integer& result)
{
    std::uint64_t first = left < 0 ? 0 - static_cast<std::uint64_t>(left) : static_cast<std::uint64_t>(left);
    std::uint64_t second = right < 0 ? 0 - static_cast<std::uint64_t>(right) : static_cast<std::uint64_t>(right);
    while (second != 0) {
        const std::uint64_t remainder = first % second;
        first = second;
        second = remainder;
    }
    if (first > static_cast<std::uint64_t>(std::numeric_limits<Integer>::max())) {
        return EvaluationStatus::Overflow;
    }
    result = static_cast<Integer>(first);
    return EvaluationStatus::Valid;
}

bool isPrime(Integer value)
{
    if (value < 2) {
        return false;
    }
    const auto candidate = static_cast<std::uint64_t>(value);
    for (std::uint64_t smallPrime : millerRabinWitnesses) {
        if (candidate % smallPrime == 0) {
            return candidate == smallPrime;
        }
    }
    std::uint64_t oddPart = candidate - 1;
    unsigned int powersOfTwo = 0;
    while ((oddPart & 1) == 0) {
        oddPart >>= 1;
        ++powersOfTwo;
    }
    for (std::uint64_t witness : millerRabinWitnesses) {
        std::uint64_t probe = powerModulo(witness, oddPart, candidate);
        if (probe == 1 || probe == candidate - 1) {
            continue;
        }
        bool witnessesComposite = true;
        for (unsigned int round = 1; round < powersOfTwo; ++round) {
            probe = multiplyModulo(probe, probe, candidate);
            if (probe == candidate - 1) {
                witnessesComposite = false;
                break;
            }
        }
        if (witnessesComposite) {
            return false;
        }
    }
    return true;
}

std::string_view describe(EvaluationStatus status)
{
    switch (status) {
    case EvaluationStatus::Valid:
        return "valid";
    case EvaluationStatus::Overflow:
        return "overflow (64-bit integers)";
    case EvaluationStatus::DivisionByZero:
        return "division by zero";
    case EvaluationStatus::NegativeExponent:
        return "negative exponent";
    }
    return "unknown";
}

}
