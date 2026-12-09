#pragma once

#include "Algex/Base.hpp"

#include <compare>
#include <cstdint>
#include <format>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

inline constexpr std::size_t maximumIntegerBits = 65536;
inline constexpr std::size_t maximumPrimalityTestBits = 4096;

class BigInteger {
public:
    using Limb = std::uint32_t;
    using Magnitude = std::vector<Limb>;

    BigInteger() = default;
    BigInteger(Integer value)
        : smallValue(value)
    {
    }
    BigInteger(const BigInteger& other);
    BigInteger(BigInteger&& other) noexcept = default;
    BigInteger& operator=(const BigInteger& other);
    BigInteger& operator=(BigInteger&& other) noexcept = default;
    BigInteger& operator=(Integer value)
    {
        smallValue = value;
        wide.reset();
        return *this;
    }
    ~BigInteger() = default;

    [[nodiscard]] static BigInteger fromMagnitude(bool negative, Magnitude magnitude);
    [[nodiscard]] static std::optional<BigInteger> parseDecimalDigits(std::string_view digits, bool negative);
    [[nodiscard]] static std::optional<BigInteger> parseHexadecimalDigits(std::string_view digits);

    [[nodiscard]] bool fitsInteger() const { return wide == nullptr; }
    [[nodiscard]] Integer integer() const { return smallValue; }
    [[nodiscard]] Integer saturatedInteger() const { return smallValue; }
    [[nodiscard]] std::optional<Integer> toInteger() const;
    [[nodiscard]] bool isZero() const { return wide == nullptr && smallValue == 0; }
    [[nodiscard]] bool isNegative() const { return wide != nullptr ? wide->negative : smallValue < 0; }
    [[nodiscard]] bool isOdd() const;
    [[nodiscard]] std::size_t bitLength() const;
    [[nodiscard]] Magnitude magnitude() const;
    [[nodiscard]] std::string toDecimal() const;
    [[nodiscard]] std::string toHexadecimal() const;
    void appendDecimal(std::string& output) const;
    void appendHexadecimal(std::string& output) const;

    [[nodiscard]] BigInteger negated() const;
    [[nodiscard]] BigInteger absolute() const;
    [[nodiscard]] static std::optional<BigInteger> sum(const BigInteger& left, const BigInteger& right);
    [[nodiscard]] static std::optional<BigInteger> difference(const BigInteger& left, const BigInteger& right);
    [[nodiscard]] static std::optional<BigInteger> product(const BigInteger& left, const BigInteger& right);
    [[nodiscard]] static std::optional<BigInteger> power(const BigInteger& base, const BigInteger& exponent);
    static void divideFloored(const BigInteger& dividend, const BigInteger& divisor, BigInteger* quotient, BigInteger* remainder);
    [[nodiscard]] static BigInteger greatestCommonDivisor(const BigInteger& left, const BigInteger& right);
    [[nodiscard]] bool isProbablePrime() const;

    friend bool operator==(const BigInteger& left, const BigInteger& right);
    friend std::strong_ordering operator<=>(const BigInteger& left, const BigInteger& right);

private:
    struct WideValue {
        Magnitude magnitude;
        bool negative = false;
    };

    Integer smallValue = 0;
    std::unique_ptr<WideValue> wide;
};

}

template <>
struct std::formatter<Algex::BigInteger> : std::formatter<std::string_view> {
    auto format(const Algex::BigInteger& value, std::format_context& context) const
    {
        return std::formatter<std::string_view>::format(value.toDecimal(), context);
    }
};
