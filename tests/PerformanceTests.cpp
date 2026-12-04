#include "Algex/Algex.hpp"
#include "tools/TestFramework.hpp"

#include <algorithm>

using namespace Algex;
using TestFramework::expectTrue;

namespace {

constexpr MatchLimits catastrophicGuard{.maximumBacktracks = 50'000'000};

bool searchWithinBudget(std::string_view patternText, std::string_view text, bool& found)
{
    try {
        found = Pattern::compile(patternText)->containsMatch(text, catastrophicGuard);
        return true;
    } catch (const MatchBudgetExceeded&) {
        return false;
    }
}

}

ALGEX_TEST(Performance, NestedQuantifiersDoNotExplode)
{
    const std::string attack = std::string(5000, 'a') + "!";
    for (const std::string_view patternText : {"(a+)+b", "(a|aa)*b", "(a*)*b", "^(\\w+\\s?)*$", "(x+x+)+y", "(?:a|a)*c"}) {
        bool found = true;
        const bool finished = searchWithinBudget(patternText, patternText == "(x+x+)+y" ? std::string(5000, 'x') : attack, found);
        expectTrue(finished, std::format("/{}/ stays within budget thanks to memoization", patternText));
        expectTrue(!found, std::format("/{}/ does not match", patternText));
    }
}

ALGEX_TEST(Performance, LongLiteralSearchUsesThePrefix)
{
    std::string haystack(1'000'000, 'x');
    haystack.replace(900'000, 6, "needle");
    const auto match = Pattern::compile("needle\\d*")->findFirst(haystack, 0, MatchLimits{.maximumBacktracks = 10});
    expectTrue(match && match->start() == 900'000, "needle found without backtracking");
}

ALGEX_TEST(Performance, GreedyDotStarIsASingleChoicePoint)
{
    const std::string line = std::string(500'000, 'y') + "=end";
    const auto match = Pattern::compile("^(.*)=(\\w+)$")->matchWhole(line, MatchLimits{.maximumBacktracks = 16});
    expectTrue(match.has_value() && match->group(2) == "end", "`.*` backs off in one step thanks to the byte count");
}

ALGEX_TEST(Performance, CountedLoopsOverEmptyableBodiesAreMemoized)
{
    const std::string text = "abbbaaba" + std::string(3000, 'a');
    for (const std::string_view patternText : {"(?:(?:a{0,2}b*|[ab]?){1,2}|b)+c", "(?:(?:(?:a|bb){0,2}(?:a{0,2}b*|[ab]?){1,2}|b)+)c", "(?:(?:a|b?){2,3})*c"}) {
        bool found = true;
        const bool finished = searchWithinBudget(patternText, text, found);
        expectTrue(finished, std::format("/{}/ stays within budget: memo keys include the loop counters", patternText));
        expectTrue(!found, std::format("/{}/ does not match", patternText));
    }
}
