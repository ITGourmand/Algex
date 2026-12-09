#include "Algex/Arithmetic.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <optional>
#include <utility>

namespace Algex::Arithmetic {

namespace {

constexpr Integer smallestInteger = std::numeric_limits<Integer>::min();

#if defined(__SIZEOF_INT128__) && !defined(_MSC_VER)
__extension__ typedef unsigned __int128 UnsignedWide;

std::uint64_t multiplyModulo(std::uint64_t left, std::uint64_t right, std::uint64_t modulus)
{
    return static_cast<std::uint64_t>(static_cast<UnsignedWide>(left) * right % modulus);
}
#else
std::uint64_t addModulo(std::uint64_t left, std::uint64_t right, std::uint64_t modulus)
{
    return left >= modulus - right ? left - (modulus - right) : left + right;
}

std::uint64_t multiplyModulo(std::uint64_t left, std::uint64_t right, std::uint64_t modulus)
{
    std::uint64_t product = 0;
    left %= modulus;
    for (; right > 0; right >>= 1) {
        if (right & 1) {
            product = addModulo(product, left, modulus);
        }
        left = addModulo(left, left, modulus);
    }
    return product;
}
#endif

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

EvaluationStatus parseDecimal(std::string_view text, bool allowSign, Integer& result)
{
    bool negative = false;
    if (allowSign && !text.empty() && (text.front() == '-' || text.front() == '+')) {
        negative = text.front() == '-';
        text.remove_prefix(1);
    }
    if (text.empty()) {
        return EvaluationStatus::NotANumber;
    }
    Integer magnitude = 0;
    for (const char character : text) {
        if (character < '0' || character > '9') {
            return EvaluationStatus::NotANumber;
        }
        const Integer digit = character - '0';
        if (__builtin_mul_overflow(magnitude, Integer{10}, &magnitude) || __builtin_sub_overflow(magnitude, digit, &magnitude)) {
            return EvaluationStatus::Overflow;
        }
    }
    if (negative) {
        result = magnitude;
        return EvaluationStatus::Valid;
    }
    return negate(magnitude, result);
}

EvaluationStatus parseHexadecimal(std::string_view text, Integer& result)
{
    if (text.empty()) {
        return EvaluationStatus::NotANumber;
    }
    Integer value = 0;
    for (const char character : text) {
        Integer digit = 0;
        if (character >= '0' && character <= '9') {
            digit = character - '0';
        } else if (character >= 'a' && character <= 'f') {
            digit = character - 'a' + 10;
        } else if (character >= 'A' && character <= 'F') {
            digit = character - 'A' + 10;
        } else {
            return EvaluationStatus::NotANumber;
        }
        if (__builtin_mul_overflow(value, Integer{16}, &value) || __builtin_add_overflow(value, digit, &value)) {
            return EvaluationStatus::Overflow;
        }
    }
    result = value;
    return EvaluationStatus::Valid;
}

void appendDecimal(Integer value, std::string& output)
{
    std::array<char, 24> digits{};
    const auto converted = std::to_chars(digits.data(), digits.data() + digits.size(), value);
    output.append(digits.data(), converted.ptr);
}

void appendHexadecimal(Integer value, std::string& output)
{
    std::array<char, 24> digits{};
    const auto converted = std::to_chars(digits.data(), digits.data() + digits.size(), value, 16);
    output.append(digits.data(), converted.ptr);
}

EvaluationStatus testPrimality(Integer value, Integer& result)
{
    result = isPrime(value) ? 1 : 0;
    return EvaluationStatus::Valid;
}

namespace {

EvaluationStatus adopt(std::optional<BigInteger> computed, BigInteger& result)
{
    if (!computed) {
        return EvaluationStatus::IntegerTooLarge;
    }
    result = std::move(*computed);
    return EvaluationStatus::Valid;
}

bool consistsOfDecimalDigits(std::string_view text)
{
    return std::ranges::all_of(text, [](char character) { return character >= '0' && character <= '9'; });
}

bool consistsOfHexadecimalDigits(std::string_view text)
{
    return std::ranges::all_of(text, [](char character) {
        return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'f') || (character >= 'A' && character <= 'F');
    });
}

}

EvaluationStatus add(const BigInteger& left, const BigInteger& right, BigInteger& result)
{
    return adopt(BigInteger::sum(left, right), result);
}

EvaluationStatus subtract(const BigInteger& left, const BigInteger& right, BigInteger& result)
{
    return adopt(BigInteger::difference(left, right), result);
}

EvaluationStatus multiply(const BigInteger& left, const BigInteger& right, BigInteger& result)
{
    return adopt(BigInteger::product(left, right), result);
}

EvaluationStatus negate(const BigInteger& value, BigInteger& result)
{
    result = value.negated();
    return EvaluationStatus::Valid;
}

EvaluationStatus absolute(const BigInteger& value, BigInteger& result)
{
    result = value.absolute();
    return EvaluationStatus::Valid;
}

EvaluationStatus floorDivide(const BigInteger& dividend, const BigInteger& divisor, BigInteger& quotient)
{
    if (divisor.isZero()) {
        return EvaluationStatus::DivisionByZero;
    }
    BigInteger computed;
    BigInteger::divideFloored(dividend, divisor, &computed, nullptr);
    quotient = std::move(computed);
    return EvaluationStatus::Valid;
}

EvaluationStatus floorModulo(const BigInteger& dividend, const BigInteger& divisor, BigInteger& remainder)
{
    if (divisor.isZero()) {
        return EvaluationStatus::DivisionByZero;
    }
    BigInteger computed;
    BigInteger::divideFloored(dividend, divisor, nullptr, &computed);
    remainder = std::move(computed);
    return EvaluationStatus::Valid;
}

EvaluationStatus power(const BigInteger& base, const BigInteger& exponent, BigInteger& result)
{
    if (exponent.isNegative()) {
        return EvaluationStatus::NegativeExponent;
    }
    return adopt(BigInteger::power(base, exponent), result);
}

EvaluationStatus greatestCommonDivisor(const BigInteger& left, const BigInteger& right, BigInteger& result)
{
    result = BigInteger::greatestCommonDivisor(left, right);
    return EvaluationStatus::Valid;
}

EvaluationStatus testPrimality(const BigInteger& value, BigInteger& result)
{
    if (value.fitsInteger()) {
        result = isPrime(value.integer()) ? 1 : 0;
        return EvaluationStatus::Valid;
    }
    if (value.isNegative()) {
        result = 0;
        return EvaluationStatus::Valid;
    }
    if (value.bitLength() > maximumPrimalityTestBits) {
        return EvaluationStatus::PrimalityTestTooLarge;
    }
    result = value.isProbablePrime() ? 1 : 0;
    return EvaluationStatus::Valid;
}

EvaluationStatus parseDecimal(std::string_view text, bool allowSign, BigInteger& result)
{
    Integer small = 0;
    const EvaluationStatus status = parseDecimal(text, allowSign, small);
    if (status != EvaluationStatus::Overflow) {
        if (status == EvaluationStatus::Valid) {
            result = small;
        }
        return status;
    }
    bool negative = false;
    if (allowSign && (text.front() == '-' || text.front() == '+')) {
        negative = text.front() == '-';
        text.remove_prefix(1);
    }
    if (!consistsOfDecimalDigits(text)) {
        return EvaluationStatus::NotANumber;
    }
    return adopt(BigInteger::parseDecimalDigits(text, negative), result);
}

EvaluationStatus parseHexadecimal(std::string_view text, BigInteger& result)
{
    Integer small = 0;
    const EvaluationStatus status = parseHexadecimal(text, small);
    if (status != EvaluationStatus::Overflow) {
        if (status == EvaluationStatus::Valid) {
            result = small;
        }
        return status;
    }
    if (!consistsOfHexadecimalDigits(text)) {
        return EvaluationStatus::NotANumber;
    }
    return adopt(BigInteger::parseHexadecimalDigits(text), result);
}

void appendDecimal(const BigInteger& value, std::string& output)
{
    value.appendDecimal(output);
}

void appendHexadecimal(const BigInteger& value, std::string& output)
{
    value.appendHexadecimal(output);
}

std::string_view describe(EvaluationStatus status)
{
    static_assert(maximumIntegerBits == 65536 && maximumPrimalityTestBits == 4096, "update the messages below");
    switch (status) {
    case EvaluationStatus::Valid:
        return "valid";
    case EvaluationStatus::Overflow:
        return "overflow (64-bit integers)";
    case EvaluationStatus::IntegerTooLarge:
        return "integer too large (65,536 bits at most, about 19,700 digits)";
    case EvaluationStatus::PrimalityTestTooLarge:
        return "isPrime is limited to numbers of 4,096 bits (about 1,230 digits)";
    case EvaluationStatus::DivisionByZero:
        return "division by zero";
    case EvaluationStatus::NegativeExponent:
        return "negative exponent";
    case EvaluationStatus::NotANumber:
        return "not a number";
    case EvaluationStatus::NegativeRepetition:
        return "a text cannot be repeated a negative number of times";
    case EvaluationStatus::TextTooLong:
        return "text too long (16 MiB at most)";
    case EvaluationStatus::EmptyList:
        return "the list is empty";
    case EvaluationStatus::IndexOutOfRange:
        return "index out of the list";
    }
    return "unknown";
}

}
