#include "Algex/Pattern.hpp"
#include "tools/TestFramework.hpp"

#include <string>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

std::size_t countMatches(std::string_view pattern, std::string_view text, PatternOptions options = {})
{
    const auto compiled = Pattern::compile(pattern, {}, options);
    if (!compiled) {
        TestFramework::reportFailure(std::format("`{}` does not compile: {}", pattern, compiled.error().message()), std::source_location::current());
        return 0;
    }
    return compiled->findAll(text).size();
}

}

ALGEX_TEST(Prefilter, RequiredLiteralsNeverRejectAMatch)
{
    struct Case {
        std::string_view pattern;
        std::string_view text;
        std::size_t matches;
    };
    const Case cases[] = {
        {R"(\w+@\w+\.com)", "a@b.com x c@d.org e@f.com", 2},
        {R"(\w+(?=@))", "user@host other", 1},
        {"a(?=bc)", "abc ab", 1},
        {"(?:foo|goo)bar", "foobar goobar hoobar", 2},
        {"x{2,}y", "xy xxy xxxxy", 2},
        {"(ab){2}c", "ababc abc", 1},
        {R"(\((?:[^()]|(?R))*\))", "f(a(b)c) (d", 1},
        {"(?<=x)ab", "xab yab", 1},
        {"(?!zz)ab", "ab zzab", 2},
        {"\\u{e9}{2}", "ééé é", 1},
        {"é{2}", "ééé é", 1},
        {"(?-u)é{2}", "ééé é", 0},
        {"(?i)hello", "HeLLo hello", 2},
        {"a|b", "xyz", 0},
        {R"((?<n>\d+)x{n})", "2xx 3xx", 1},
        {"(?:ab)+cd", "ababcd cd abcd", 2},
        {"(?:a(?=b))+b", "aab ab", 2},
    };
    for (const Case& probe : cases) {
        expectEqual(countMatches(probe.pattern, probe.text), probe.matches, std::format("`{}` on {}", probe.pattern, quoteForDisplay(probe.text)));
    }
}

ALGEX_TEST(Prefilter, ExplanationsStillDescribeTextsWithoutTheLiteral)
{
    const auto pattern = Pattern::compile(R"(\w+@\w+\.com)");
    const Explanation explanation = pattern->explain("username");
    expectTrue(!explanation.matched(), "no match");
    expectTrue(!explanation.details().empty() && !explanation.details().front().reason.contains("no path"), explanation.toText());
}
