#include "Algex/Algex.hpp"
#include "Algex/Arithmetic.hpp"
#include "tools/TestFramework.hpp"

#include <random>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

std::optional<Pattern> compiled(std::string_view pattern, std::string_view condition = {}, std::source_location location = std::source_location::current())
{
    auto compiledPattern = Pattern::compile(pattern, condition);
    if (!compiledPattern) {
        TestFramework::reportFailure(compiledPattern.error().describe(pattern, condition), location);
        return std::nullopt;
    }
    return std::move(*compiledPattern);
}

void expectWhole(std::string_view pattern, std::string_view condition, std::string_view text, bool expected, std::source_location location = std::source_location::current())
{
    const auto compiledPattern = compiled(pattern, condition, location);
    if (compiledPattern && compiledPattern->matchesWhole(text) != expected) {
        TestFramework::reportFailure(std::format("/{}/ where `{}` on {}: expected {}", pattern, condition, quoteForDisplay(text.substr(0, 80)), expected ? "a match" : "no match"), location);
    }
}

BigInteger decimal(std::string_view digits)
{
    BigInteger value;
    expectTrue(Arithmetic::parseDecimal(digits, true, value) == EvaluationStatus::Valid, std::format("{} is a number", digits));
    return value;
}

std::string decimalSum(std::string_view left, std::string_view right)
{
    std::string sum;
    int carry = 0;
    for (std::size_t index = 0; index < std::max(left.size(), right.size()) || carry != 0; ++index) {
        const int leftDigit = index < left.size() ? left[left.size() - 1 - index] - '0' : 0;
        const int rightDigit = index < right.size() ? right[right.size() - 1 - index] - '0' : 0;
        const int digit = leftDigit + rightDigit + carry;
        sum.push_back(static_cast<char>('0' + digit % 10));
        carry = digit / 10;
    }
    std::ranges::reverse(sum);
    return sum;
}

}

ALGEX_TEST(WideInteger, AdditionOfLongNumbersIsChecked)
{
    const auto addition = compiled(R"((?<a>\d+)\+(?<b>\d+)=(?<c>\d+))", "c == a + b");
    for (const std::size_t digits : {10, 18, 19, 20, 50, 100, 150, 200, 300, 500, 1000, 5000}) {
        const std::string left(digits, '9');
        const std::string right(digits, '8');
        const std::string sum = decimalSum(left, right);
        expectTrue(addition->matchesWhole(std::format("{}+{}={}", left, right, sum)), std::format("{} digits", digits));
        std::string wrong = sum;
        wrong.back() = wrong.back() == '0' ? '1' : '0';
        expectTrue(!addition->matchesWhole(std::format("{}+{}={}", left, right, wrong)), std::format("{} digits, wrong sum", digits));
        expectTrue(!addition->findFirst(std::format("x{}+{}={}", left, right, wrong)).has_value(), std::format("{} digits, search", digits));
    }
    const auto match = addition->matchWhole("99999999999999999999+1=100000000000000000000");
    expectTrue(match.has_value(), "carry beyond 64 bits");
    expectEqual(match->variable("c")->toDecimal(), std::string("100000000000000000000"));
    expectEqual(*match->variable("b"), BigInteger(1));
}

ALGEX_TEST(WideInteger, ArithmeticFollowsPythonIntegers)
{
    expectWhole(R"((?<a>\d+)\*(?<b>\d+)=(?<c>\d+))", "c == a * b",
        "123456789012345678901234567890*98765432109876543210=12193263113702179522496570642237463801111263526900", true);
    expectWhole(R"((?<t:int>-?\d+))", "t / 7 == -14108207415158747 and t % 7 == 1", "-98757451906111228", true);
    expectWhole(R"((?<t:int>-?\d+))", "t / 10**20 == -2 and t % 10**20 == 99999999999999999999", "-100000000000000000001", true);
    expectWhole(R"((?<t:int>-?\d+))", "abs(t) == 2**64 and t < -9223372036854775808", "-18446744073709551616", true);
    expectWhole(R"((?<n>\d+))", "gcd(n, 2**100) == 2**64", "18446744073709551616", true);
    expectWhole(R"((?<n>\d+))", "min(n, 2**70) == 2**70 and max(n, 1) == n", "1180591620717411303425", true);
    expectWhole(R"((?<n>\d+))", "n == 123456789012345678901234567890", "123456789012345678901234567890", true);
    expectWhole(R"((?<n>\d+))", "n == 123456789012345678901234567890", "123456789012345678901234567891", false);
    expectWhole(R"((?<x:hex>[0-9a-f]+)=(?<d>\d+))", "x == d", "ffffffffffffffffffff=1208925819614629174706175", true);
    expectWhole(R"(\k{2**100})", "", "1267650600228229401496703205376", true);
    expectWhole(R"(\k{hex(2**100 - 1)})", "", "fffffffffffffffffffffffff", true);
    expectWhole(R"((?<w:str>\d+))", "int(w) == 10**25 and len(str(int(w) * 3)) == 26", "10000000000000000000000000", true);
    expectWhole(R"((?:(?<n[]>\d+),)*)", "sum(n) == 2**64 and max(n) == 2**63 and n[0] == 2**63", "9223372036854775808,9223372036854775808,", true);
    expectWhole(R"((?<n>\d+))", "\"ab\" * (n - n) == \"\"", "99999999999999999999", true);
}

ALGEX_TEST(WideInteger, PrimalityBeyondSixtyFourBits)
{
    expectWhole(R"((?<n>\d+))", "isPrime(n)", "170141183460469231731687303715884105727", true);
    expectWhole(R"((?<n>\d+))", "isPrime(n)", "170141183460469231731687303715884105729", false);
    expectWhole(R"((?<n>\d+))", "isPrime(n)", "3317044064679887385961981", false);
    expectWhole(R"((?<n>\d+))", "isPrime(n)", "18446744073709551629", true);
    const auto prime = compiled(R"((?<n>\d+))", "isPrime(n)");
    const std::string tooLarge = prime->explain("1" + std::string(1'240, '0')).toText();
    expectTrue(tooLarge.contains("isPrime is limited"), tooLarge);
}

ALGEX_TEST(WideInteger, DeductionAndCountsUseExactValues)
{
    expectWhole(R"((?<a>\d+)-(?<b>\d+)=(?<c>\d+))", "c == a - b", "100000000000000000000-1=99999999999999999999", true);
    expectWhole(R"((?<a>\d+)-(?<b>\d+)=(?<c>\d+))", "c == a - b", "1-100000000000000000000=0", false);
    expectWhole(R"((?<n>\d+):a{n})", "", "99999999999999999999:aaa", false);
    expectWhole(R"((?<n>\d+):a{n,})", "", "99999999999999999999:aaa", false);
    expectWhole(R"((?<n>\d+):a{0,n})", "", "99999999999999999999:aaa", true);
    expectWhole(R"(a{n}b)", "n == 2**70", "aab", false);
    expectWhole(R"(a{2**70})", "", "aa", false);
    const auto negative = compiled(R"((?<a>\d+)-(?<b>\d+)=(?<c>\d+))", "c == a - b");
    const std::string explanation = negative->explain("1-100000000000000000000=0").toText();
    expectTrue(explanation.contains("c = -99999999999999999999"), explanation);
    const auto counted = compiled(R"((?<t:int>-?\d+):a{t})");
    const std::string count = counted->explain("-1:").toText();
    expectTrue(count.contains("the repetition count would be negative (-1)"), count);
}

ALGEX_TEST(WideInteger, LongNumbersAreAbbreviatedInExplanations)
{
    const auto addition = compiled(R"((?<a>\d+)\+(?<b>\d+)=(?<c>\d+))", "c == a + b");
    const std::string explanation = addition->explain(std::format("{}+1=1", std::string(300, '9'))).toText();
    expectTrue(explanation.contains("(301 digits)") && explanation.size() < 1'000, explanation);
}

ALGEX_TEST(WideInteger, RandomArithmeticAgreesWithDigitByDigitSums)
{
    std::mt19937_64 random(7);
    const auto addition = compiled(R"((?<a>\d+)\+(?<b>\d+)=(?<c>\d+))", "c == a + b");
    for (int round = 0; round < 200; ++round) {
        const auto digitsOf = [&](std::size_t length) {
            std::string digits;
            for (std::size_t index = 0; index < length; ++index) {
                digits.push_back(static_cast<char>('0' + random() % 10));
            }
            return digits;
        };
        const std::string left = digitsOf(1 + random() % 120);
        const std::string right = digitsOf(1 + random() % 120);
        const std::string sum = decimalSum(left, right);
        expectTrue(addition->matchesWhole(std::format("{}+{}={}", left, right, sum)), std::format("{} + {}", left, right));
        const std::size_t firstSignificantDigit = std::min(left.find_first_not_of('0'), left.size() - 1);
        expectEqual(decimal(left).toDecimal(), left.substr(firstSignificantDigit), "digits survive parsing and printing");
        const BigInteger wide = decimal("1" + std::string(40, '0'));
        expectTrue(!wide.fitsInteger() && wide.integer() == std::numeric_limits<Integer>::max() && wide.negated().integer() == std::numeric_limits<Integer>::min(), "integer() saturates");
    }
}
