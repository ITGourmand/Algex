#include "Algex/Algex.hpp"
#include "tools/TestFramework.hpp"

#include <algorithm>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

bool anyReasonContains(const Explanation& explanation, std::string_view fragment)
{
    return std::ranges::any_of(explanation.details(), [&](const ExplanationDetail& detail) { return detail.reason.contains(fragment); });
}

bool anyVariableLineContains(const Explanation& explanation, std::string_view fragment)
{
    return std::ranges::any_of(explanation.details(), [&](const ExplanationDetail& detail) {
        return std::ranges::any_of(detail.variableLines, [&](const std::string& line) { return line.contains(fragment); });
    });
}

}

ALGEX_TEST(Explain, SuccessListsTheMeasuredVariables)
{
    const Explanation explanation = Pattern::compile("a{n}b{m}a{p}", "p == n + m")->explain("aaabbbaaaaaa");
    expectTrue(explanation.matched(), "match");
    expectEqual(explanation.summary(), std::string("matches: n = 3, m = 3, p = 6"));
    expectTrue(explanation.toText().starts_with("✓"), "text rendering");
}

ALGEX_TEST(Explain, MissingRepetitionsShowDeducedValues)
{
    const Explanation explanation = Pattern::compile("a{n}b{m}a{p}", "p == n + m")->explain("aaabbbaaaa");
    expectTrue(!explanation.matched(), "no match");
    expectEqual(explanation.blockedPosition(), std::size_t{6});
    expectTrue(anyReasonContains(explanation, "needs 6 repetitions of 'a', only 4"), "missing repetitions");
    expectTrue(anyVariableLineContains(explanation, "p = 6 (deduced from `p == n + m`)"), "deduced value and its origin");
    expectTrue(explanation.toText().contains("aaabbb▸aaaa"), "the context marks the position");
}

ALGEX_TEST(Explain, FalseConditionNamesTheCondition)
{
    const Explanation explanation = Pattern::compile("a{n}b{m}", "n*m == 12")->explain("aaabb");
    expectTrue(anyReasonContains(explanation, "the condition `n*m == 12` is false"), "false condition");
    expectTrue(anyVariableLineContains(explanation, "m = 2"), "values at the time of the failure");
}

ALGEX_TEST(Explain, StructuralFailures)
{
    const Explanation unexpected = Pattern::compile("abc")->explain("abd");
    expectEqual(unexpected.blockedPosition(), std::size_t{2});
    expectTrue(anyReasonContains(unexpected, "`abc` expects 'c', found 'd'"), "first diverging byte");
    const Explanation missing = Pattern::compile("x\\d")->explain("xy");
    expectTrue(anyReasonContains(missing, "expects a digit \\d, found 'y'"), "expected class");
    const Explanation leftover = Pattern::compile("a+")->explain("aab");
    expectTrue(anyReasonContains(leftover, "1 character left"), "unconsumed text");
    const Explanation counts = Pattern::compile("a{n}b{n}c{n}")->explain("aaabbcc");
    expectEqual(counts.blockedPosition(), std::size_t{3});
    expectTrue(anyReasonContains(counts, "`b{n}` needs 3 repetitions"), "shared count");
    const Explanation anchor = Pattern::compile("a\\bb")->explain("ab");
    expectTrue(anyReasonContains(anchor, "word boundary"), "anchor");
}

ALGEX_TEST(Explain, ImpossibleDeductions)
{
    const Explanation negative = Pattern::compile("a{n}b{m}", "n == m + 3")->explain("ab");
    expectTrue(anyReasonContains(negative, "natural numbers") || anyReasonContains(negative, "is false"), "negative deduction or false condition");
    const Explanation parity = Pattern::compile("a{2*n}")->explain("aaa");
    expectTrue(!parity.matched(), "odd number of a");
}

ALGEX_TEST(Generation, ExamplesAlwaysMatchAndGrowInLength)
{
    const auto pattern = Pattern::compile("a{n}b{n}c{n}");
    const std::vector<std::string> examples = pattern->generateExamples({.count = 4});
    expectEqual(examples.size(), std::size_t{4});
    expectEqual(examples[0], std::string(""));
    expectEqual(examples[1], std::string("abc"));
    expectEqual(examples[2], std::string("aabbcc"));
    expectEqual(examples[3], std::string("aaabbbccc"));
}

ALGEX_TEST(Generation, ExamplesRespectConditionsAndClasses)
{
    const auto pattern = Pattern::compile(R"((?<y>\d{4})-\d\d-\d\d)");
    const std::vector<std::string> dates = pattern->generateExamples({.count = 5});
    expectEqual(dates.size(), std::size_t{5}, "several variants of the same shape");
    for (const std::string& example : dates) {
        expectTrue(pattern->matchesWhole(example), std::format("{} must match", example));
    }
    const auto conditional = Pattern::compile("a{n}b{m}a{p}", "p == n + m");
    const std::vector<std::string> examples = conditional->generateExamples({.count = 12, .maximumLength = 12});
    expectEqual(examples.size(), std::size_t{12});
    std::size_t previousLength = 0;
    for (const std::string& example : examples) {
        expectTrue(conditional->matchesWhole(example), std::format("{} must match", example));
        expectTrue(example.size() >= previousLength, "non-decreasing lengths");
        previousLength = example.size();
    }
}

ALGEX_TEST(Generation, CounterExamplesNeverMatch)
{
    const auto pattern = Pattern::compile("a{n}b{n}");
    const std::vector<std::string> counterExamples = pattern->generateCounterExamples({.count = 6});
    expectEqual(counterExamples.size(), std::size_t{6});
    for (const std::string& counterExample : counterExamples) {
        expectTrue(!pattern->matchesWhole(counterExample), std::format("{} must not match", counterExample));
    }
}

ALGEX_TEST(Generation, SeedChangesCharacterChoices)
{
    const auto pattern = Pattern::compile("[a-z]{8}");
    const auto first = pattern->generateExamples({.count = 1, .seed = 1});
    const auto second = pattern->generateExamples({.count = 1, .seed = 2});
    expectTrue(first != second, "two different seeds give different letters");
    expectTrue(pattern->generateExamples({.count = 1, .seed = 1}) == first, "same seed, same result");
}

ALGEX_TEST(Generation, ImpossiblePatternsYieldNothing)
{
    const auto pattern = Pattern::compile("a{n}", "n > 1000");
    expectTrue(pattern->generateExamples({.count = 3, .maximumLength = 10}).empty(), "no example of length ≤ 10");
}

ALGEX_TEST(Disassembly, PureRegexUsesMemoizationAndAlgebraDoesNot)
{
    expectTrue(Pattern::compile("(a|bc)*d")->disassemble().contains("[memo]"), "memoization points for a pure regex");
    expectTrue(!Pattern::compile("(a|bc){n}d")->disassemble().contains("[memo]"), "no memoization with variables");
    expectTrue(Pattern::compile("a{n}b{n}")->disassemble().contains("RepeatByteSet"), "compact byte repetition");
}
