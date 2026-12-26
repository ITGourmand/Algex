#include "Algex/KnownRemainders.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"

#include <cstddef>
#include <format>
#include <limits>
#include <string>
#include <vector>

using namespace Algex;
using PatternTesting::kernelOf;
using PatternTesting::RepeatableRandom;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

// The box of a{n}b{m} under the condition, once n and m are known: "n m r q" with every variable that was added, "?" for
// one that is not known.
std::string valuesUnder(const std::string& condition, AllowedValues n, AllowedValues m)
{
    const KernelPattern kernel = kernelOf({"a{n}b{m}", condition});
    ValuationBox box(kernel.rules.front().variableNames.size());
    box[0] = n;
    box[1] = m;
    std::string text;
    for (const AllowedValues& values : withTheKnownRemainders(box, kernel.rules.front())) {
        text += text.empty() ? "" : " ";
        text += values.isExact() ? std::format("{}", values.least) : "?";
    }
    return text;
}

}

TEST_CASE(remaindersAreKnownOnceTheirDividendIs)
{
    constexpr auto exactly = &AllowedValues::exactly;
    expectEqual(valuesUnder("n % 3 == 1", exactly(7), exactly(5)), "7 5 1 2");
    expectEqual(valuesUnder("(n + 2*m) % 5 == 1", exactly(7), exactly(5)), "7 5 2 3");
    expectEqual(valuesUnder("(n + 2*m) % 5 == 1", exactly(7), AllowedValues::atLeast(5)), "7 ? ? ?");
    expectEqual(valuesUnder("(n - m) % 5 == 1", exactly(2), exactly(9)), "2 9 3 0 2");
    expectEqual(valuesUnder("(n - m) % 5 == 1", exactly(9), exactly(2)), "9 2 2 1 0");
    expectEqual(valuesUnder("(n % 4 + m) % 3 == 1", exactly(7), exactly(5)), "7 5 3 1 2 2");
}

TEST_CASE(remaindersOfADividendBeyondTheIntegersStayUnknown)
{
    constexpr Integer greatest = std::numeric_limits<Integer>::max();
    expectEqual(valuesUnder("(n + 2*m) % 5 == 1", AllowedValues::exactly(greatest), AllowedValues::exactly(1)), std::format("{} 1 ? ?", greatest));
    expectEqual(valuesUnder("(0 - n - m) % 1 == 0", AllowedValues::exactly(greatest), AllowedValues::exactly(1)), std::format("{} 1 ? ? ?", greatest));
}

// The condition of the rule holds for the values that are found when, and only when, it holds for some values.
TEST_CASE(knownRemaindersDecideTheConditionAlone)
{
    constexpr const char* comparators[] = {"<", "<=", ">", ">=", "==", "!="};
    RepeatableRandom random(27122026);
    for (int trial = 0; trial < 400; ++trial) {
        const auto term = [&] { return std::format("{}*n {} {}*m + {}", random.between(0, 3), random.oneTimeIn(2) ? "-" : "+", random.between(0, 3), random.between(0, 9)); };
        const std::string condition = std::format("({}) % {} {} {} {} ({}) % {} {} m", term(), random.between(1, 7), comparators[random.below(6)], random.between(0, 6), random.oneTimeIn(2) ? "and" : "or", term(),
            random.between(1, 7), comparators[random.below(6)]);
        const KernelPattern kernel = kernelOf({"a{n}b{m}", condition});
        const KernelRule& rule = kernel.rules.front();
        for (int question = 0; question < 10; ++question) {
            ValuationBox box(rule.variableNames.size());
            box[0] = AllowedValues::exactly(random.between(0, 30));
            box[1] = AllowedValues::exactly(random.between(0, 30));
            std::vector<Integer> values;
            for (const AllowedValues& known : withTheKnownRemainders(box, rule)) {
                values.push_back(known.isExact() ? known.least : 0);
            }
            expectTrue(LanguageEnumeration::conditionHolds(kernel, rule.condition, values) == conditionHasSolution(kernel, rule.condition, box), std::format("{} for n = {} and m = {}", condition, values[0], values[1]));
        }
    }
}
