#pragma once

#include "Algex/Base.hpp"

#include <string_view>

namespace Algex {

enum class EvaluationStatus : unsigned char {
    Valid,
    Overflow,
    DivisionByZero,
    NegativeExponent,
};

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

std::string_view describe(EvaluationStatus status);

}

}
