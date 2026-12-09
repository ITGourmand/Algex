#pragma once

#include "Algex/Base.hpp"
#include "Algex/BigInteger.hpp"

#include <string>
#include <string_view>

namespace Algex {

enum class EvaluationStatus : unsigned char {
    Valid,
    Overflow,
    IntegerTooLarge,
    PrimalityTestTooLarge,
    DivisionByZero,
    NegativeExponent,
    NotANumber,
    NegativeRepetition,
    TextTooLong,
    EmptyList,
    IndexOutOfRange,
};

inline constexpr std::size_t maximumTextLength = std::size_t{1} << 24;

struct EvaluationResult {
    EvaluationStatus status = EvaluationStatus::Valid;
    BigInteger value;

    [[nodiscard]] bool isValid() const { return status == EvaluationStatus::Valid; }
    [[nodiscard]] bool isTrue() const { return isValid() && !value.isZero(); }
};

namespace Arithmetic {

inline bool addWithoutOverflow(Integer left, Integer right, Integer& result)
{
    return !__builtin_add_overflow(left, right, &result);
}

inline bool subtractWithoutOverflow(Integer left, Integer right, Integer& result)
{
    return !__builtin_sub_overflow(left, right, &result);
}

inline bool multiplyWithoutOverflow(Integer left, Integer right, Integer& result)
{
    return !__builtin_mul_overflow(left, right, &result);
}

inline EvaluationStatus add(Integer left, Integer right, Integer& result)
{
    return addWithoutOverflow(left, right, result) ? EvaluationStatus::Valid : EvaluationStatus::Overflow;
}

inline EvaluationStatus subtract(Integer left, Integer right, Integer& result)
{
    return subtractWithoutOverflow(left, right, result) ? EvaluationStatus::Valid : EvaluationStatus::Overflow;
}

inline EvaluationStatus multiply(Integer left, Integer right, Integer& result)
{
    return multiplyWithoutOverflow(left, right, result) ? EvaluationStatus::Valid : EvaluationStatus::Overflow;
}

EvaluationStatus negate(Integer value, Integer& result);
EvaluationStatus absolute(Integer value, Integer& result);
EvaluationStatus floorDivide(Integer dividend, Integer divisor, Integer& quotient);
EvaluationStatus floorModulo(Integer dividend, Integer divisor, Integer& remainder);
EvaluationStatus power(Integer base, Integer exponent, Integer& result);
EvaluationStatus greatestCommonDivisor(Integer left, Integer right, Integer& result);
bool isPrime(Integer value);
EvaluationStatus testPrimality(Integer value, Integer& result);

EvaluationStatus parseDecimal(std::string_view text, bool allowSign, Integer& result);
EvaluationStatus parseHexadecimal(std::string_view text, Integer& result);
void appendDecimal(Integer value, std::string& output);
void appendHexadecimal(Integer value, std::string& output);

EvaluationStatus add(const BigInteger& left, const BigInteger& right, BigInteger& result);
EvaluationStatus subtract(const BigInteger& left, const BigInteger& right, BigInteger& result);
EvaluationStatus multiply(const BigInteger& left, const BigInteger& right, BigInteger& result);
EvaluationStatus negate(const BigInteger& value, BigInteger& result);
EvaluationStatus absolute(const BigInteger& value, BigInteger& result);
EvaluationStatus floorDivide(const BigInteger& dividend, const BigInteger& divisor, BigInteger& quotient);
EvaluationStatus floorModulo(const BigInteger& dividend, const BigInteger& divisor, BigInteger& remainder);
EvaluationStatus power(const BigInteger& base, const BigInteger& exponent, BigInteger& result);
EvaluationStatus greatestCommonDivisor(const BigInteger& left, const BigInteger& right, BigInteger& result);
EvaluationStatus testPrimality(const BigInteger& value, BigInteger& result);

EvaluationStatus parseDecimal(std::string_view text, bool allowSign, BigInteger& result);
EvaluationStatus parseHexadecimal(std::string_view text, BigInteger& result);
void appendDecimal(const BigInteger& value, std::string& output);
void appendHexadecimal(const BigInteger& value, std::string& output);

std::string_view describe(EvaluationStatus status);

}

}
