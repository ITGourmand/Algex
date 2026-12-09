#include "Algex/Algex.hpp"
#include "tools/TestFramework.hpp"

#include <algorithm>

#include <map>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

using VariableMap = std::map<std::string, Integer>;

std::optional<VariableMap> wholeMatchVariables(std::string_view pattern, std::string_view condition, std::string_view text, MatchLimits limits = {})
{
    const auto compiled = Pattern::compile(pattern, condition);
    if (!compiled) {
        TestFramework::reportFailure(compiled.error().describe(pattern, condition), std::source_location::current());
        return std::nullopt;
    }
    const auto match = compiled->matchWhole(text, limits);
    if (!match) {
        return std::nullopt;
    }
    VariableMap variables;
    for (const VariableValue& variable : match->variables()) {
        if (!variable.holdsText()) {
            variables[variable.name] = variable.integer().saturatedInteger();
        }
    }
    return variables;
}

void expectWhole(std::string_view pattern, std::string_view condition, std::string_view text, bool expected, std::source_location location = std::source_location::current())
{
    const bool actual = wholeMatchVariables(pattern, condition, text).has_value();
    if (actual != expected) {
        TestFramework::reportFailure(std::format("/{}/ where `{}` on {}: expected {}", pattern, condition, quoteForDisplay(text), expected ? "a match" : "no match"),
            location);
    }
}

std::string repeated(char character, std::size_t count)
{
    return std::string(count, character);
}

}

ALGEX_TEST(Algebraic, ReadmeExample)
{
    const auto variables = wholeMatchVariables("a{n}b{m}a{p}", "p == n + m", "aaabbbaaaaaa");
    expectTrue(variables.has_value(), "aaabbbaaaaaa matches");
    expectEqual(variables->at("n"), Integer{3});
    expectEqual(variables->at("m"), Integer{3});
    expectEqual(variables->at("p"), Integer{6});
    expectWhole("a{n}b{m}a{p}", "p == n + m", "aaabbbaaaa", false);
}

ALGEX_TEST(Algebraic, OriginalPythonTestSuite)
{
    expectWhole("a{n}b{m}a{p}", "p==n+m", "aaaaaa", true);
    expectWhole("a{n}(bc){k}", "k>=n", "aaabcbcbc", true);
    expectWhole("a{n}b{m}a{p}", "p==n+m", "aaabbbaaaaaa", true);
    expectWhole("a{n}b{m}a{p}", "p==n+1", "aaabbbaaaa", true);
    expectWhole("a{n}b{m}", "n>=m", "aaabb", true);
    expectWhole("a{n}", "n==3", "aaa", true);
    expectWhole("a{n}b{m}", "n==m", "aaabbb", true);
    expectWhole("(ab){n}", "n%2 == 0 or true", "ababab", true);
    expectWhole("a{n}b{m}", "n!=m", "aabb", false);
    expectWhole("(a{n}(bc){i}a{p}){u}", "p!=n and i==2 and u<=2", "aaaabcbcaaaabcbcaaa", false);
    expectWhole("(a{n}(bc){i}a{p}){u}", "p!=n and i==2 and u<=2", "aaaabcbcaaaaabcbcaaa", false);
}

ALGEX_TEST(Algebraic, ConstantCountsAreNotVariables)
{
    expectWhole("a{3}", "", "aaa", true);
    expectWhole("a{3}", "", "aaaaa", false);
    expectWhole("a{2*3}", "", "aaaaaa", true);
    expectWhole("a{1+1,2+1}", "", "aaa", true);
    expectWhole("a{1+1,2+1}", "", "aaaa", false);
}

ALGEX_TEST(Algebraic, ReusedVariableMeansSameCount)
{
    expectWhole("a{n}b{n}", "", "aaabbb", true);
    expectWhole("a{n}b{n}", "", "aaab", false);
    expectWhole("a{n}b{n}c{n}", "", "aaabbbccc", true);
    expectWhole("a{n}b{n}c{n}", "", "aaabbcc", false);
    expectWhole("a{n}b{n}c{n}", "", "", true);
}

ALGEX_TEST(Algebraic, VariableKeepsItsValueAcrossLoopIterations)
{
    const std::string_view csv = R"(((\w+,){c}\w+\n){r})";
    const auto consistent = wholeMatchVariables(csv, "", "a,b,c\nd,e,f\ng,h,i\n");
    expectTrue(consistent.has_value(), "every line has 3 columns");
    expectEqual(consistent->at("c"), Integer{2});
    expectEqual(consistent->at("r"), Integer{3});
    expectWhole(csv, "", "a,b,c\nd,e\n", false);
    expectWhole("(a{n}b){k}", "k == 2", "aabaab", true);
    expectWhole("(a{n}b){k}", "k == 2", "aabab", false);
}

ALGEX_TEST(Algebraic, ExpressionsInsideQuantifiers)
{
    expectWhole("a{2*n}b{n}", "", "aaaabb", true);
    expectWhole("a{2*n}b{n}", "", "aaabb", false);
    expectWhole("a{n}b{2*n+1}", "", "aabbbbb", true);
    expectWhole("a{n}b{2*n+1}", "", "aabbbb", false);
    expectWhole("a{n+1}", "", "", false);
    const auto deduced = wholeMatchVariables("a{n+m}b{n}c{m}", "", "aaaaabbccc");
    expectTrue(deduced.has_value(), "n + m = 5 with n = 2, m = 3");
    expectEqual(deduced->at("m"), Integer{3});
    expectWhole("a{n*n}", "", "aaaa", false);
    expectWhole("b{n}a{n*n}", "", "bbaaaa", true);
}

ALGEX_TEST(Algebraic, RangesWithVariableBounds)
{
    expectWhole("x{n,2*n}y{n}", "", "xxxyy", true);
    expectWhole("x{n,2*n}y{n}", "", "xxxxxyy", false);
    expectWhole("x{n,2*n}y{n}", "", "xyy", false);
    expectWhole("y{n}x{,n}", "", "yyyxx", true);
    expectWhole("y{n}x{,n}", "", "yxx", false);
}

ALGEX_TEST(Algebraic, InlineAndExternalConditionsAreEquivalent)
{
    const std::vector<std::string> texts{"aaabbbaaaaaa", "aaabbbaaaa", "", "ba", "abaa", "abbaaa"};
    for (const std::string& text : texts) {
        const bool external = wholeMatchVariables("a{n}b{m}a{p}", "p == n + m", text).has_value();
        const bool inlined = wholeMatchVariables("a{n}b{m}a{p}(?{ p == n + m })", "", text).has_value();
        const bool inlinedFirst = wholeMatchVariables("(?{ p == n + m })a{n}b{m}a{p}", "", text).has_value();
        expectEqual(inlined, external, std::format("inline condition on {}", quoteForDisplay(text)));
        expectEqual(inlinedFirst, external, std::format("leading condition on {}", quoteForDisplay(text)));
    }
}

ALGEX_TEST(Algebraic, ConditionsInsideAlternativesOnlyApplyWhenReached)
{
    expectWhole("(a{n}(?{ n > 1 })|b{m})", "", "b", true);
    expectWhole("(a{n}(?{ n > 1 })|b{m})", "", "a", false);
    expectWhole("(a{n}(?{ n > 1 })|b{m})", "", "aa", true);
    expectWhole("(a{n}|b{m})(?{ n > 1 })", "", "b", false);
    expectWhole("(?:x(?{ 1 == 2 }))?y", "", "y", true);
    expectWhole("(?:x(?{ 1 == 2 }))?y", "", "xy", false);
}

ALGEX_TEST(Algebraic, NonLinearConditions)
{
    const auto product = wholeMatchVariables("a{n}b{m}", "n*m == 12", "aaabbbb");
    expectTrue(product.has_value(), "3 * 4 = 12");
    expectWhole("a{n}b{m}", "n*m == 12", "aaabbb", false);
    expectWhole("a{n}(?{ isPrime(n) })", "", repeated('a', 7), true);
    expectWhole("a{n}(?{ isPrime(n) })", "", repeated('a', 8), false);
    expectWhole(".{n}", "isPrime(n)", "abcdefghijk", true);
    expectWhole("a{n}b{m}", "max(n, m) == 2 and min(n, m) == 1", "aab", true);
    expectWhole("a{n}b{m}", "gcd(n, m) == 3", "aaaaaabbbbbbbbb", true);
    expectWhole("a{n}b{m}", "(n + m) % 2 == 0", "aab", false);
}

ALGEX_TEST(Algebraic, ConditionsPlacedBetweenElements)
{
    expectWhole("a{n}(?{ n % 2 == 0 })b{m}", "", "aabbb", true);
    expectWhole("a{n}(?{ n % 2 == 0 })b{m}", "", "aaabbb", false);
}

ALGEX_TEST(Algebraic, SearchingWithVariables)
{
    std::vector<std::string> found;
    for (const Match& match : Pattern::compile("a{n}b{n}", "n >= 1")->findAll("aab ab aabb")) {
        found.emplace_back(match.text());
    }
    expectEqual(found.size(), std::size_t{3});
    expectEqual(found[0], std::string("ab"));
    expectEqual(found[2], std::string("aabb"));
    const auto match = Pattern::compile("x{n}-y{2*n}")->findFirst("..xx-yyyy..");
    expectEqual(*match->variable("n"), Integer{2});
    expectTrue(!match->variable("y").has_value(), "no hidden variable is exposed");
    expectEqual(match->variables().size(), std::size_t{1});
}

ALGEX_TEST(Algebraic, VariableErrorsAreReportedAtCompileTime)
{
    const auto unmeasured = Pattern::compile("a{n}", "z > 0");
    expectTrue(!unmeasured.has_value(), "z is measured nowhere");
    expectTrue(unmeasured.error().source() == ErrorSource::Condition, "the error points at the condition");
    expectTrue(!Pattern::compile("a{2-5}").has_value(), "a negative repetition count is rejected");
    expectTrue(!Pattern::compile("(?<=a{n})b").has_value(), "a lookbehind with a variable is rejected");
    expectTrue(!Pattern::compile("a{n}(?{ n + 1 })").has_value(), "a condition must be boolean");
    expectTrue(!Pattern::compile("a{n < 2}").has_value(), "a quantifier must be an integer");
    expectTrue(!Pattern::compile("a{n}", "n = 2").has_value(), "a single = is rejected");
}

ALGEX_TEST(Algebraic, PropagationMakesLongInputsLinear)
{
    const std::size_t size = 200000;
    const std::string text = repeated('a', size) + repeated('b', size) + repeated('a', 2 * size);
    const auto variables = wholeMatchVariables("a{n}b{m}a{p}", "p == n + m", text, MatchLimits{.maximumBacktracks = 16});
    expectTrue(variables.has_value(), "the match is found without backtracking");
    expectEqual(variables->at("p"), static_cast<Integer>(2 * size));
    const std::string counts = repeated('a', size) + repeated('b', size) + repeated('c', size);
    expectTrue(wholeMatchVariables("a{n}b{n}c{n}", "", counts, MatchLimits{.maximumBacktracks = 16}).has_value(), "aⁿbⁿcⁿ in linear time");
}

ALGEX_TEST(Algebraic, BudgetStopsRunawayMatches)
{
    const auto pattern = Pattern::compile("a{n}b{m}a{p}", "p == n + m + 1");
    const std::string text = repeated('a', 3000) + repeated('b', 3000) + repeated('a', 3000);
    bool budgetExceeded = false;
    try {
        static_cast<void>(pattern->matchesWhole(text, MatchLimits{.maximumBacktracks = 1000}));
    } catch (const MatchBudgetExceeded&) {
        budgetExceeded = true;
    }
    expectTrue(budgetExceeded, "the backtracking budget is enforced");
}
