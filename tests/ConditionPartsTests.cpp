#include "Algex/ConditionParts.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <format>
#include <string>

using namespace Algex;
using PatternTesting::kernelOf;
using Testing::expectEqual;

namespace {

// How many parts speak of each written variable alone, then of several and of none: "n 2, m 0, several 1, none 0", with a
// star after the variables that are among several.
std::string partsOf(const std::string& expression, const std::string& condition)
{
    const KernelPattern kernel = kernelOf({expression, condition});
    const KernelRule& rule = kernel.rules.front();
    const ConditionParts parts = partsOfTheConditionOf(rule, kernel);
    std::string text;
    for (std::size_t variable = 0; variable < rule.variableNames.size(); ++variable) {
        if (!rule.variableNames[variable].starts_with('#')) {
            text += std::format("{}{} {}, ", rule.variableNames[variable], parts.isAmongSeveral[variable] ? "*" : "", parts.aboutOneVariable[variable].size());
        }
    }
    return text + std::format("several {}, none {}", parts.aboutSeveral.size(), parts.aboutNone.size());
}

}

TEST_CASE(conditionIsCutWhereEveryPartHasToHold)
{
    expectEqual(partsOf("a{n}b{m}", "n > 1 and m < 3"), "n 1, m 1, several 0, none 0");
    expectEqual(partsOf("a{n}b{m}", "n > 1 or m < 3"), "n* 0, m* 0, several 1, none 0");
    expectEqual(partsOf("a{n}b{m}", "(n > 1 and n < 5) and (m < 3 or m > 7)"), "n 2, m 1, several 0, none 0");
    expectEqual(partsOf("a{n}b{m}c{p}", "n < m and p > 2 and n > 0"), "n* 1, m* 0, p 1, several 1, none 0");
    expectEqual(partsOf("a{n}b{m}", "not (n > 1 and m > 1) and 1 < 2"), "n* 0, m* 0, several 1, none 1");
    expectEqual(partsOf("a{n}", ""), "n 0, several 0, none 0");
}

// Each remainder brings a bound, which speaks of the dividend too.
TEST_CASE(partAboutARemainderIsAboutTheVariablesOfTheDividend)
{
    expectEqual(partsOf("a{n}b{m}", "n % 2 == 1"), "n 3, m 0, several 0, none 0");
    expectEqual(partsOf("a{n}b{m}", "n % 2 == m % 3"), "n* 1, m* 1, several 2, none 0");
    expectEqual(partsOf("a{n}b{m}", "(n + m) % 2 == 1"), "n* 0, m* 0, several 3, none 0");
    expectEqual(partsOf("a{n}b{m}", "(n % 5 + 3) % 2 == 1 and m == 2"), "n 4, m 2, several 0, none 0");
    expectEqual(partsOf("a{n}b{m}", "(n % 5 + m) % 2 == 1"), "n* 1, m* 0, several 3, none 0");
}
