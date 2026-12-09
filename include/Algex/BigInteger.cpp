#include "Algex/BigInteger.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <utility>

namespace Algex {

namespace {

using Limb = BigInteger::Limb;
using Magnitude = BigInteger::Magnitude;
using DoubleLimb = std::uint64_t;
using MagnitudeView = std::span<const Limb>;

constexpr unsigned int limbBits = 32;
constexpr DoubleLimb limbBase = DoubleLimb{1} << limbBits;
constexpr Limb decimalChunkBase = 1'000'000'000;
constexpr std::size_t decimalChunkDigits = 9;
constexpr std::uint64_t largestIntegerMagnitude = std::uint64_t{1} << 63;

void trim(Magnitude& magnitude)
{
    while (!magnitude.empty() && magnitude.back() == 0) {
        magnitude.pop_back();
    }
}

std::size_t bitLengthOf(MagnitudeView magnitude)
{
    return magnitude.empty() ? 0 : (magnitude.size() - 1) * limbBits + (limbBits - static_cast<unsigned int>(std::countl_zero(magnitude.back())));
}

int compareMagnitudes(MagnitudeView left, MagnitudeView right)
{
    if (left.size() != right.size()) {
        return left.size() < right.size() ? -1 : 1;
    }
    for (std::size_t index = left.size(); index-- > 0;) {
        if (left[index] != right[index]) {
            return left[index] < right[index] ? -1 : 1;
        }
    }
    return 0;
}

Magnitude addMagnitudes(MagnitudeView left, MagnitudeView right)
{
    if (left.size() < right.size()) {
        std::swap(left, right);
    }
    Magnitude total(left.size() + 1, 0);
    DoubleLimb carry = 0;
    for (std::size_t index = 0; index < left.size(); ++index) {
        carry += DoubleLimb{left[index]} + (index < right.size() ? right[index] : 0);
        total[index] = static_cast<Limb>(carry);
        carry >>= limbBits;
    }
    total[left.size()] = static_cast<Limb>(carry);
    trim(total);
    return total;
}

Magnitude subtractMagnitudes(MagnitudeView larger, MagnitudeView smaller)
{
    Magnitude difference(larger.size(), 0);
    DoubleLimb borrow = 0;
    for (std::size_t index = 0; index < larger.size(); ++index) {
        const DoubleLimb subtracted = DoubleLimb{index < smaller.size() ? smaller[index] : 0} + borrow;
        const DoubleLimb minuend = larger[index];
        difference[index] = static_cast<Limb>(minuend - subtracted);
        borrow = minuend < subtracted ? 1 : 0;
    }
    trim(difference);
    return difference;
}

Magnitude multiplyMagnitudes(MagnitudeView left, MagnitudeView right)
{
    if (left.empty() || right.empty()) {
        return {};
    }
    Magnitude product(left.size() + right.size(), 0);
    for (std::size_t leftIndex = 0; leftIndex < left.size(); ++leftIndex) {
        const DoubleLimb factor = left[leftIndex];
        if (factor == 0) {
            continue;
        }
        DoubleLimb carry = 0;
        for (std::size_t rightIndex = 0; rightIndex < right.size(); ++rightIndex) {
            carry += factor * right[rightIndex] + product[leftIndex + rightIndex];
            product[leftIndex + rightIndex] = static_cast<Limb>(carry);
            carry >>= limbBits;
        }
        product[leftIndex + right.size()] = static_cast<Limb>(carry);
    }
    trim(product);
    return product;
}

void multiplyAddSmall(Magnitude& magnitude, Limb factor, Limb addend)
{
    DoubleLimb carry = addend;
    for (Limb& limb : magnitude) {
        carry += DoubleLimb{limb} * factor;
        limb = static_cast<Limb>(carry);
        carry >>= limbBits;
    }
    if (carry != 0) {
        magnitude.push_back(static_cast<Limb>(carry));
    }
}

Limb divideBySmall(Magnitude& magnitude, Limb divisor)
{
    DoubleLimb remainder = 0;
    for (std::size_t index = magnitude.size(); index-- > 0;) {
        remainder = (remainder << limbBits) | magnitude[index];
        magnitude[index] = static_cast<Limb>(remainder / divisor);
        remainder %= divisor;
    }
    trim(magnitude);
    return static_cast<Limb>(remainder);
}

Magnitude shiftedLeft(MagnitudeView magnitude, unsigned int shift, std::size_t extraLimbs)
{
    Magnitude shifted(magnitude.size() + extraLimbs, 0);
    if (shift == 0) {
        std::ranges::copy(magnitude, shifted.begin());
        return shifted;
    }
    Limb carried = 0;
    for (std::size_t index = 0; index < magnitude.size(); ++index) {
        shifted[index] = (magnitude[index] << shift) | carried;
        carried = magnitude[index] >> (limbBits - shift);
    }
    if (extraLimbs > 0) {
        shifted[magnitude.size()] = carried;
    }
    return shifted;
}

Magnitude shiftedRight(MagnitudeView magnitude, unsigned int shift)
{
    Magnitude shifted(magnitude.begin(), magnitude.end());
    if (shift != 0) {
        for (std::size_t index = 0; index < shifted.size(); ++index) {
            const Limb next = index + 1 < shifted.size() ? shifted[index + 1] : 0;
            shifted[index] = (shifted[index] >> shift) | (next << (limbBits - shift));
        }
    }
    trim(shifted);
    return shifted;
}

void divideMagnitudes(MagnitudeView dividend, MagnitudeView divisor, Magnitude* quotient, Magnitude* remainder)
{
    if (compareMagnitudes(dividend, divisor) < 0) {
        if (quotient != nullptr) {
            quotient->clear();
        }
        if (remainder != nullptr) {
            remainder->assign(dividend.begin(), dividend.end());
        }
        return;
    }
    if (divisor.size() == 1) {
        Magnitude dividedCopy(dividend.begin(), dividend.end());
        const Limb rest = divideBySmall(dividedCopy, divisor[0]);
        if (quotient != nullptr) {
            *quotient = std::move(dividedCopy);
        }
        if (remainder != nullptr) {
            remainder->clear();
            if (rest != 0) {
                remainder->push_back(rest);
            }
        }
        return;
    }
    const std::size_t divisorSize = divisor.size();
    const std::size_t quotientSize = dividend.size() - divisorSize + 1;
    const auto shift = static_cast<unsigned int>(std::countl_zero(divisor.back()));
    const Magnitude normalizedDivisor = shiftedLeft(divisor, shift, 0);
    Magnitude normalizedDividend = shiftedLeft(dividend, shift, 1);
    Magnitude quotientLimbs(quotientSize, 0);
    const DoubleLimb leadingDivisorLimb = normalizedDivisor[divisorSize - 1];
    const DoubleLimb secondDivisorLimb = normalizedDivisor[divisorSize - 2];
    for (std::size_t step = quotientSize; step-- > 0;) {
        const DoubleLimb numerator = (DoubleLimb{normalizedDividend[step + divisorSize]} << limbBits) | normalizedDividend[step + divisorSize - 1];
        DoubleLimb estimate = numerator / leadingDivisorLimb;
        DoubleLimb estimateRemainder = numerator % leadingDivisorLimb;
        while (estimate >= limbBase || estimate * secondDivisorLimb > ((estimateRemainder << limbBits) | normalizedDividend[step + divisorSize - 2])) {
            --estimate;
            estimateRemainder += leadingDivisorLimb;
            if (estimateRemainder >= limbBase) {
                break;
            }
        }
        std::int64_t borrow = 0;
        for (std::size_t index = 0; index < divisorSize; ++index) {
            const DoubleLimb product = estimate * normalizedDivisor[index];
            const std::int64_t subtracted = static_cast<std::int64_t>(normalizedDividend[index + step]) - borrow - static_cast<std::int64_t>(product & 0xFFFF'FFFFu);
            normalizedDividend[index + step] = static_cast<Limb>(subtracted);
            borrow = static_cast<std::int64_t>(product >> limbBits) - (subtracted >> limbBits);
        }
        const std::int64_t top = static_cast<std::int64_t>(normalizedDividend[step + divisorSize]) - borrow;
        normalizedDividend[step + divisorSize] = static_cast<Limb>(top);
        if (top < 0) {
            --estimate;
            DoubleLimb carry = 0;
            for (std::size_t index = 0; index < divisorSize; ++index) {
                carry += DoubleLimb{normalizedDividend[index + step]} + normalizedDivisor[index];
                normalizedDividend[index + step] = static_cast<Limb>(carry);
                carry >>= limbBits;
            }
            normalizedDividend[step + divisorSize] = static_cast<Limb>(normalizedDividend[step + divisorSize] + carry);
        }
        quotientLimbs[step] = static_cast<Limb>(estimate);
    }
    if (quotient != nullptr) {
        trim(quotientLimbs);
        *quotient = std::move(quotientLimbs);
    }
    if (remainder != nullptr) {
        normalizedDividend.resize(divisorSize);
        *remainder = shiftedRight(normalizedDividend, shift);
    }
}

Magnitude magnitudeOfUnsigned(std::uint64_t value)
{
    Magnitude magnitude;
    while (value != 0) {
        magnitude.push_back(static_cast<Limb>(value));
        value >>= limbBits;
    }
    return magnitude;
}

std::uint64_t unsignedMagnitudeOf(Integer value)
{
    return value < 0 ? 0 - static_cast<std::uint64_t>(value) : static_cast<std::uint64_t>(value);
}

struct SignedMagnitude {
    bool negative = false;
    Magnitude magnitude;
};

SignedMagnitude decompose(const BigInteger& value)
{
    return SignedMagnitude{value.isNegative(), value.magnitude()};
}

bool withinLimit(const Magnitude& magnitude)
{
    return bitLengthOf(magnitude) <= maximumIntegerBits;
}

Magnitude remainderOf(MagnitudeView dividend, MagnitudeView modulus)
{
    Magnitude remainder;
    divideMagnitudes(dividend, modulus, nullptr, &remainder);
    return remainder;
}

class ModularArithmetic {
public:
    explicit ModularArithmetic(Magnitude modulusMagnitude)
        : modulus(std::move(modulusMagnitude))
    {
    }

    [[nodiscard]] const Magnitude& value() const { return modulus; }
    [[nodiscard]] Magnitude reduce(MagnitudeView operand) const { return remainderOf(operand, modulus); }
    [[nodiscard]] Magnitude multiply(MagnitudeView left, MagnitudeView right) const { return reduce(multiplyMagnitudes(left, right)); }

    [[nodiscard]] Magnitude add(MagnitudeView left, MagnitudeView right) const
    {
        Magnitude total = addMagnitudes(left, right);
        if (compareMagnitudes(total, modulus) >= 0) {
            total = subtractMagnitudes(total, modulus);
        }
        return total;
    }

    [[nodiscard]] Magnitude subtract(MagnitudeView left, MagnitudeView right) const
    {
        if (compareMagnitudes(left, right) >= 0) {
            return subtractMagnitudes(left, right);
        }
        return subtractMagnitudes(modulus, subtractMagnitudes(right, left));
    }

    [[nodiscard]] Magnitude half(MagnitudeView operand) const
    {
        Magnitude doubled = (operand.empty() || (operand[0] & 1) == 0) ? Magnitude(operand.begin(), operand.end()) : addMagnitudes(operand, modulus);
        return shiftedRight(doubled, 1);
    }

    [[nodiscard]] Magnitude power(MagnitudeView base, MagnitudeView exponent) const
    {
        Magnitude result{1};
        const Magnitude reducedBase = reduce(base);
        for (std::size_t bit = bitLengthOf(exponent); bit-- > 0;) {
            result = multiply(result, result);
            if ((exponent[bit / limbBits] >> (bit % limbBits)) & 1) {
                result = multiply(result, reducedBase);
            }
        }
        return result;
    }

private:
    Magnitude modulus;
};

bool isOne(MagnitudeView magnitude)
{
    return magnitude.size() == 1 && magnitude[0] == 1;
}

bool passesStrongProbablePrimeTestBaseTwo(const ModularArithmetic& modular)
{
    const Magnitude predecessor = subtractMagnitudes(modular.value(), Magnitude{1});
    std::size_t powersOfTwo = 0;
    while (((predecessor[powersOfTwo / limbBits] >> (powersOfTwo % limbBits)) & 1) == 0) {
        ++powersOfTwo;
    }
    const Magnitude oddPart = shiftedRight(Magnitude(predecessor.begin() + static_cast<std::ptrdiff_t>(powersOfTwo / limbBits), predecessor.end()), static_cast<unsigned int>(powersOfTwo % limbBits));
    Magnitude probe = modular.power(Magnitude{2}, oddPart);
    if (isOne(probe) || compareMagnitudes(probe, predecessor) == 0) {
        return true;
    }
    for (std::size_t round = 1; round < powersOfTwo; ++round) {
        probe = modular.multiply(probe, probe);
        if (compareMagnitudes(probe, predecessor) == 0) {
            return true;
        }
        if (isOne(probe)) {
            return false;
        }
    }
    return false;
}

int jacobiSymbol(Integer numerator, Magnitude denominator)
{
    Magnitude top = magnitudeOfUnsigned(unsignedMagnitudeOf(numerator));
    int result = 1;
    if (numerator < 0 && (denominator[0] & 3) == 3) {
        result = -result;
    }
    top = remainderOf(top, denominator);
    while (!top.empty()) {
        while ((top[0] & 1) == 0) {
            top = shiftedRight(top, 1);
            const Limb residue = denominator[0] & 7;
            if (residue == 3 || residue == 5) {
                result = -result;
            }
        }
        std::swap(top, denominator);
        if ((top[0] & 3) == 3 && (denominator[0] & 3) == 3) {
            result = -result;
        }
        top = remainderOf(top, denominator);
    }
    return isOne(denominator) ? result : 0;
}

bool isPerfectSquare(MagnitudeView value)
{
    const std::size_t halfBits = (bitLengthOf(value) + 1) / 2;
    Magnitude estimate(halfBits / limbBits + 1, 0);
    estimate.back() = Limb{1} << (halfBits % limbBits);
    for (;;) {
        Magnitude quotient;
        divideMagnitudes(value, estimate, &quotient, nullptr);
        const Magnitude next = shiftedRight(addMagnitudes(estimate, quotient), 1);
        if (compareMagnitudes(next, estimate) >= 0) {
            break;
        }
        estimate = next;
    }
    return compareMagnitudes(multiplyMagnitudes(estimate, estimate), value) == 0;
}

bool passesStrongLucasProbablePrimeTest(const ModularArithmetic& modular)
{
    const Magnitude& modulus = modular.value();
    Integer discriminant = 5;
    for (;;) {
        const int symbol = jacobiSymbol(discriminant, modulus);
        if (symbol == -1) {
            break;
        }
        if (symbol == 0 && compareMagnitudes(magnitudeOfUnsigned(unsignedMagnitudeOf(discriminant)), modulus) != 0) {
            return false;
        }
        discriminant = discriminant > 0 ? -(discriminant + 2) : -(discriminant - 2);
    }
    const Integer parameterQ = (1 - discriminant) / 4;
    const auto residueOf = [&](Integer value) {
        const Magnitude magnitude = modular.reduce(magnitudeOfUnsigned(unsignedMagnitudeOf(value)));
        return value < 0 && !magnitude.empty() ? subtractMagnitudes(modulus, magnitude) : magnitude;
    };
    const Magnitude residueD = residueOf(discriminant);
    const Magnitude residueQ = residueOf(parameterQ);
    const Magnitude successor = addMagnitudes(modulus, Magnitude{1});
    std::size_t powersOfTwo = 0;
    while (((successor[powersOfTwo / limbBits] >> (powersOfTwo % limbBits)) & 1) == 0) {
        ++powersOfTwo;
    }
    const Magnitude oddPart = shiftedRight(Magnitude(successor.begin() + static_cast<std::ptrdiff_t>(powersOfTwo / limbBits), successor.end()), static_cast<unsigned int>(powersOfTwo % limbBits));
    Magnitude sequenceU{1};
    Magnitude sequenceV{1};
    Magnitude powerQ = residueQ;
    for (std::size_t bit = bitLengthOf(oddPart) - 1; bit-- > 0;) {
        sequenceU = modular.multiply(sequenceU, sequenceV);
        sequenceV = modular.subtract(modular.multiply(sequenceV, sequenceV), modular.add(powerQ, powerQ));
        powerQ = modular.multiply(powerQ, powerQ);
        if ((oddPart[bit / limbBits] >> (bit % limbBits)) & 1) {
            const Magnitude nextU = modular.half(modular.add(sequenceU, sequenceV));
            const Magnitude nextV = modular.half(modular.add(sequenceV, modular.multiply(sequenceU, residueD)));
            sequenceU = nextU;
            sequenceV = nextV;
            powerQ = modular.multiply(powerQ, residueQ);
        }
    }
    if (sequenceU.empty() || sequenceV.empty()) {
        return true;
    }
    for (std::size_t round = 1; round < powersOfTwo; ++round) {
        sequenceV = modular.subtract(modular.multiply(sequenceV, sequenceV), modular.add(powerQ, powerQ));
        if (sequenceV.empty()) {
            return true;
        }
        powerQ = modular.multiply(powerQ, powerQ);
    }
    return false;
}

constexpr std::array<Limb, 25> smallPrimes{2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61, 67, 71, 73, 79, 83, 89, 97};

}

BigInteger::BigInteger(const BigInteger& other)
    : smallValue(other.smallValue)
    , wide(other.wide != nullptr ? std::make_unique<WideValue>(*other.wide) : nullptr)
{
}

BigInteger& BigInteger::operator=(const BigInteger& other)
{
    if (this == &other) {
        return *this;
    }
    smallValue = other.smallValue;
    if (other.wide == nullptr) {
        wide.reset();
    } else if (wide != nullptr) {
        *wide = *other.wide;
    } else {
        wide = std::make_unique<WideValue>(*other.wide);
    }
    return *this;
}

BigInteger BigInteger::fromMagnitude(bool negative, Magnitude magnitude)
{
    trim(magnitude);
    BigInteger result;
    if (magnitude.size() <= 2) {
        std::uint64_t value = 0;
        for (std::size_t index = magnitude.size(); index-- > 0;) {
            value = (value << limbBits) | magnitude[index];
        }
        if (value < largestIntegerMagnitude || (negative && value == largestIntegerMagnitude)) {
            result.smallValue = negative ? static_cast<Integer>(0 - value) : static_cast<Integer>(value);
            return result;
        }
    }
    result.smallValue = negative ? -1 : 1;
    result.wide = std::make_unique<WideValue>(WideValue{std::move(magnitude), negative});
    return result;
}

std::optional<BigInteger> BigInteger::parseDecimalDigits(std::string_view digits, bool negative)
{
    if (digits.empty()) {
        return std::nullopt;
    }
    const std::size_t firstSignificant = digits.find_first_not_of('0');
    const std::string_view significant = firstSignificant == std::string_view::npos ? std::string_view{} : digits.substr(firstSignificant);
    if ((significant.size() > 1 ? (std::uint64_t{significant.size()} - 1) * 33219 / 10000 : 0) > maximumIntegerBits) {
        return std::nullopt;
    }
    Magnitude magnitude;
    magnitude.reserve(significant.size() / decimalChunkDigits + 1);
    std::size_t chunkLength = significant.size() % decimalChunkDigits;
    if (chunkLength == 0) {
        chunkLength = decimalChunkDigits;
    }
    for (std::size_t start = 0; start < significant.size(); start += chunkLength, chunkLength = decimalChunkDigits) {
        Limb chunk = 0;
        Limb chunkScale = 1;
        for (const char digit : significant.substr(start, chunkLength)) {
            chunk = chunk * 10 + static_cast<Limb>(digit - '0');
            chunkScale *= 10;
        }
        multiplyAddSmall(magnitude, chunkScale, chunk);
    }
    if (!withinLimit(magnitude)) {
        return std::nullopt;
    }
    return fromMagnitude(negative, std::move(magnitude));
}

std::optional<BigInteger> BigInteger::parseHexadecimalDigits(std::string_view digits)
{
    if (digits.empty()) {
        return std::nullopt;
    }
    const std::size_t firstSignificant = digits.find_first_not_of('0');
    const std::string_view significant = firstSignificant == std::string_view::npos ? std::string_view{} : digits.substr(firstSignificant);
    if ((significant.size() > 1 ? (std::uint64_t{significant.size()} - 1) * 4 : 0) > maximumIntegerBits) {
        return std::nullopt;
    }
    Magnitude magnitude((significant.size() + 7) / 8, 0);
    for (std::size_t index = 0; index < significant.size(); ++index) {
        const char digit = significant[significant.size() - 1 - index];
        const Limb value = digit <= '9' ? static_cast<Limb>(digit - '0') : static_cast<Limb>((digit | 0x20) - 'a' + 10);
        magnitude[index / 8] |= value << (4 * (index % 8));
    }
    trim(magnitude);
    if (!withinLimit(magnitude)) {
        return std::nullopt;
    }
    return fromMagnitude(false, std::move(magnitude));
}

std::optional<Integer> BigInteger::toInteger() const
{
    return wide == nullptr ? std::optional<Integer>{smallValue} : std::nullopt;
}

Integer BigInteger::saturatedInteger() const
{
    if (wide == nullptr) {
        return smallValue;
    }
    return wide->negative ? std::numeric_limits<Integer>::min() : std::numeric_limits<Integer>::max();
}

bool BigInteger::isOdd() const
{
    return wide != nullptr ? (wide->magnitude.front() & 1) != 0 : (smallValue & 1) != 0;
}

std::size_t BigInteger::bitLength() const
{
    if (wide != nullptr) {
        return bitLengthOf(wide->magnitude);
    }
    const std::uint64_t magnitudeValue = unsignedMagnitudeOf(smallValue);
    return 64 - static_cast<std::size_t>(std::countl_zero(magnitudeValue));
}

BigInteger::Magnitude BigInteger::magnitude() const
{
    return wide != nullptr ? wide->magnitude : magnitudeOfUnsigned(unsignedMagnitudeOf(smallValue));
}

void BigInteger::appendDecimal(std::string& output) const
{
    if (wide == nullptr) {
        std::array<char, 24> digits{};
        const auto converted = std::to_chars(digits.data(), digits.data() + digits.size(), smallValue);
        output.append(digits.data(), converted.ptr);
        return;
    }
    Magnitude remaining = wide->magnitude;
    std::vector<Limb> chunks;
    while (!remaining.empty()) {
        chunks.push_back(divideBySmall(remaining, decimalChunkBase));
    }
    if (wide->negative) {
        output.push_back('-');
    }
    output += std::to_string(chunks.back());
    for (std::size_t index = chunks.size() - 1; index-- > 0;) {
        std::array<char, decimalChunkDigits> digits{};
        Limb chunk = chunks[index];
        for (std::size_t position = decimalChunkDigits; position-- > 0;) {
            digits[position] = static_cast<char>('0' + chunk % 10);
            chunk /= 10;
        }
        output.append(digits.data(), digits.size());
    }
}

void BigInteger::appendHexadecimal(std::string& output) const
{
    if (wide == nullptr) {
        std::array<char, 24> digits{};
        const auto converted = std::to_chars(digits.data(), digits.data() + digits.size(), smallValue, 16);
        output.append(digits.data(), converted.ptr);
        return;
    }
    if (wide->negative) {
        output.push_back('-');
    }
    constexpr std::string_view hexadecimalDigits = "0123456789abcdef";
    bool leading = true;
    for (std::size_t index = wide->magnitude.size(); index-- > 0;) {
        for (int nibble = 7; nibble >= 0; --nibble) {
            const Limb digit = (wide->magnitude[index] >> (4 * nibble)) & 0xF;
            if (leading && digit == 0) {
                continue;
            }
            leading = false;
            output.push_back(hexadecimalDigits[digit]);
        }
    }
}

std::string BigInteger::toDecimal() const
{
    std::string output;
    appendDecimal(output);
    return output;
}

std::string BigInteger::toHexadecimal() const
{
    std::string output;
    appendHexadecimal(output);
    return output;
}

BigInteger BigInteger::negated() const
{
    if (wide == nullptr && smallValue != std::numeric_limits<Integer>::min()) {
        return BigInteger(-smallValue);
    }
    return fromMagnitude(!isNegative(), magnitude());
}

BigInteger BigInteger::absolute() const
{
    return isNegative() ? negated() : *this;
}

std::optional<BigInteger> BigInteger::sum(const BigInteger& left, const BigInteger& right)
{
    Integer small = 0;
    if (left.wide == nullptr && right.wide == nullptr && !__builtin_add_overflow(left.smallValue, right.smallValue, &small)) {
        return BigInteger(small);
    }
    const SignedMagnitude first = decompose(left);
    const SignedMagnitude second = decompose(right);
    if (first.negative == second.negative) {
        Magnitude total = addMagnitudes(first.magnitude, second.magnitude);
        if (!withinLimit(total)) {
            return std::nullopt;
        }
        return fromMagnitude(first.negative, std::move(total));
    }
    const int order = compareMagnitudes(first.magnitude, second.magnitude);
    if (order == 0) {
        return BigInteger(0);
    }
    return order > 0 ? fromMagnitude(first.negative, subtractMagnitudes(first.magnitude, second.magnitude))
                     : fromMagnitude(second.negative, subtractMagnitudes(second.magnitude, first.magnitude));
}

std::optional<BigInteger> BigInteger::difference(const BigInteger& left, const BigInteger& right)
{
    Integer small = 0;
    if (left.wide == nullptr && right.wide == nullptr && !__builtin_sub_overflow(left.smallValue, right.smallValue, &small)) {
        return BigInteger(small);
    }
    return sum(left, right.negated());
}

std::optional<BigInteger> BigInteger::product(const BigInteger& left, const BigInteger& right)
{
    Integer small = 0;
    if (left.wide == nullptr && right.wide == nullptr && !__builtin_mul_overflow(left.smallValue, right.smallValue, &small)) {
        return BigInteger(small);
    }
    if (left.isZero() || right.isZero()) {
        return BigInteger(0);
    }
    if (left.bitLength() + right.bitLength() > maximumIntegerBits + 1) {
        return std::nullopt;
    }
    Magnitude result = multiplyMagnitudes(left.magnitude(), right.magnitude());
    if (!withinLimit(result)) {
        return std::nullopt;
    }
    return fromMagnitude(left.isNegative() != right.isNegative(), std::move(result));
}

std::optional<BigInteger> BigInteger::power(const BigInteger& base, const BigInteger& exponent)
{
    if (base.isZero()) {
        return BigInteger(exponent.isZero() ? 1 : 0);
    }
    const BigInteger magnitudeOfBase = base.absolute();
    if (magnitudeOfBase == BigInteger(1)) {
        return BigInteger(base.isNegative() && exponent.isOdd() ? -1 : 1);
    }
    if (exponent.wide != nullptr) {
        return std::nullopt;
    }
    const auto count = static_cast<std::uint64_t>(exponent.smallValue);
    if (count >= maximumIntegerBits || (base.bitLength() - 1) * count >= maximumIntegerBits) {
        return std::nullopt;
    }
    BigInteger accumulated(1);
    BigInteger square = base;
    for (std::uint64_t remaining = count; remaining > 0; remaining >>= 1) {
        if ((remaining & 1) != 0) {
            auto multiplied = product(accumulated, square);
            if (!multiplied) {
                return std::nullopt;
            }
            accumulated = std::move(*multiplied);
        }
        if (remaining > 1) {
            auto squared = product(square, square);
            if (!squared) {
                return std::nullopt;
            }
            square = std::move(*squared);
        }
    }
    return accumulated;
}

void BigInteger::divideFloored(const BigInteger& dividend, const BigInteger& divisor, BigInteger* quotient, BigInteger* remainder)
{
    if (dividend.wide == nullptr && divisor.wide == nullptr && !(dividend.smallValue == std::numeric_limits<Integer>::min() && divisor.smallValue == -1)) {
        Integer smallQuotient = dividend.smallValue / divisor.smallValue;
        Integer smallRemainder = dividend.smallValue % divisor.smallValue;
        if (smallRemainder != 0 && ((smallRemainder < 0) != (divisor.smallValue < 0))) {
            --smallQuotient;
            smallRemainder += divisor.smallValue;
        }
        if (quotient != nullptr) {
            *quotient = smallQuotient;
        }
        if (remainder != nullptr) {
            *remainder = smallRemainder;
        }
        return;
    }
    const bool dividendNegative = dividend.isNegative();
    const bool divisorNegative = divisor.isNegative();
    const Magnitude divisorMagnitude = divisor.magnitude();
    Magnitude quotientMagnitude;
    Magnitude remainderMagnitude;
    divideMagnitudes(dividend.magnitude(), divisorMagnitude, &quotientMagnitude, &remainderMagnitude);
    if (dividendNegative != divisorNegative && !remainderMagnitude.empty()) {
        multiplyAddSmall(quotientMagnitude, 1, 1);
        remainderMagnitude = subtractMagnitudes(divisorMagnitude, remainderMagnitude);
    }
    if (quotient != nullptr) {
        *quotient = fromMagnitude(dividendNegative != divisorNegative, std::move(quotientMagnitude));
    }
    if (remainder != nullptr) {
        *remainder = fromMagnitude(divisorNegative, std::move(remainderMagnitude));
    }
}

BigInteger BigInteger::greatestCommonDivisor(const BigInteger& left, const BigInteger& right)
{
    Magnitude first = left.magnitude();
    Magnitude second = right.magnitude();
    while (!second.empty()) {
        Magnitude rest;
        divideMagnitudes(first, second, nullptr, &rest);
        first = std::move(second);
        second = std::move(rest);
    }
    return fromMagnitude(false, std::move(first));
}

bool BigInteger::isProbablePrime() const
{
    if (isNegative() || bitLength() < 2) {
        return false;
    }
    Magnitude candidate = magnitude();
    for (const Limb prime : smallPrimes) {
        Magnitude copy = candidate;
        if (divideBySmall(copy, prime) == 0) {
            return compareMagnitudes(candidate, Magnitude{prime}) == 0;
        }
    }
    if (bitLengthOf(candidate) <= 13) {
        return true;
    }
    const ModularArithmetic modular(std::move(candidate));
    return passesStrongProbablePrimeTestBaseTwo(modular) && !isPerfectSquare(modular.value()) && passesStrongLucasProbablePrimeTest(modular);
}

bool operator==(const BigInteger& left, const BigInteger& right)
{
    if (left.wide == nullptr || right.wide == nullptr) {
        return left.wide == nullptr && right.wide == nullptr && left.smallValue == right.smallValue;
    }
    return left.wide->negative == right.wide->negative && left.wide->magnitude == right.wide->magnitude;
}

std::strong_ordering operator<=>(const BigInteger& left, const BigInteger& right)
{
    if (left.wide == nullptr && right.wide == nullptr) {
        return left.smallValue <=> right.smallValue;
    }
    if (left.isNegative() != right.isNegative()) {
        return left.isNegative() ? std::strong_ordering::less : std::strong_ordering::greater;
    }
    int order = 0;
    if (left.wide == nullptr || right.wide == nullptr) {
        order = left.wide == nullptr ? -1 : 1;
    } else {
        order = compareMagnitudes(left.wide->magnitude, right.wide->magnitude);
    }
    if (left.isNegative()) {
        order = -order;
    }
    return order < 0 ? std::strong_ordering::less : (order > 0 ? std::strong_ordering::greater : std::strong_ordering::equal);
}

}
