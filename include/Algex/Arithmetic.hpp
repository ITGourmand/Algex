#pragma once

#include "Algex/Base.hpp"

#include <string>
#include <string_view>

namespace Algex {

enum class EvaluationStatus : unsigned char {
    Valid,
    Overflow,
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
    Integer value = 0;

    [[nodiscard]] bool isValid() const { return status == EvaluationStatus::Valid; }
    [[nodiscard]] bool isTrue() const { return isValid() && value != 0; }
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

EvaluationStatus negate(Integer value, Integer& result);
EvaluationStatus absolute(Integer value, Integer& result);
EvaluationStatus floorDivide(Integer dividend, Integer divisor, Integer& quotient);
EvaluationStatus floorModulo(Integer dividend, Integer divisor, Integer& remainder);
EvaluationStatus power(Integer base, Integer exponent, Integer& result);
EvaluationStatus greatestCommonDivisor(Integer left, Integer right, Integer& result);
bool isPrime(Integer value);

EvaluationStatus parseDecimal(std::string_view text, bool allowSign, Integer& result);
EvaluationStatus parseHexadecimal(std::string_view text, Integer& result);
void appendDecimal(Integer value, std::string& output);
void appendHexadecimal(Integer value, std::string& output);

std::string_view describe(EvaluationStatus status);

}

}
