#include "Algex/ReadingSteps.hpp"
#include "Algex/RuleFollowers.hpp"
#include "tools/PatternTesting.hpp"

#include <string>

using namespace Algex;
using PatternTesting::kernelOf;
using PatternTesting::TestedRules;
using Testing::expectEqual;

namespace {

// For each rule that is called, what may come after it: "S [)] or the end".
std::string whatFollowsIn(const TestedRules& rules)
{
    const KernelPattern kernel = kernelOf(rules);
    const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
    std::string text;
    for (const CalledRule& called : steps.calledRules) {
        text += text.empty() ? "" : ", ";
        text += steps.pattern.rules[called.rule].name + " " + called.follows.characters.characterSet().describe();
        text += called.follows.mayBeTheEndOfTheWord ? " or the end" : "";
    }
    return text;
}

}

TEST_CASE(followersOfARuleThatNobodyCallsAreTheEnd)
{
    expectEqual(whatFollowsIn({{"Line", "[a-z]+;"}}), "Line [] or the end");
}

TEST_CASE(followersOfARuleAreWhatComesAfterItsCalls)
{
    expectEqual(whatFollowsIn({{"S", R"((\(<S>\))*)"}}), R"(S \) or the end)");
    expectEqual(whatFollowsIn({{"S", "a<S>b?c|x"}}), "S [bc] or the end");
    expectEqual(whatFollowsIn({{"S", "a<S>(b*|c)d{n}!|x"}}), "S [!b-d] or the end");
}

// What follows a rule follows those that it calls last.
TEST_CASE(followersOfTheCallerFollowTheRuleThatIsCalledLast)
{
    expectEqual(whatFollowsIn({{"A", "a<B>|x"}, {"B", "b<B>y|<A>!"}}), "A ! or the end, B [!y] or the end");
    expectEqual(whatFollowsIn({{"Top", "<A>1"}, {"A", "a<B>c*|x"}, {"B", "b<A>|y<B>z"}}), "Top [] or the end, A [1cz], B [1cz]");
}
