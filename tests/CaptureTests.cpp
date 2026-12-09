#include "Algex/Algex.hpp"
#include "tools/TestFramework.hpp"

#include <algorithm>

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
        TestFramework::reportFailure(std::format("/{}/ where `{}` on {}: expected {}", pattern, condition, quoteForDisplay(text), expected ? "a match" : "no match"), location);
    }
}

std::string compileErrorOf(std::string_view pattern, std::string_view condition = {})
{
    const auto compiledPattern = Pattern::compile(pattern, condition);
    return compiledPattern ? std::string() : compiledPattern.error().message();
}

std::string explanationOf(std::string_view pattern, std::string_view condition, std::string_view text)
{
    const auto compiledPattern = compiled(pattern, condition);
    return compiledPattern ? compiledPattern->explain(text).toText() : std::string();
}

}

ALGEX_TEST(Capture, NetstringsReadTheirOwnLength)
{
    constexpr std::string_view netstring = R"((?<n>\d+):(?<data>.{n}),)";
    expectWhole(netstring, "", "5:hello,", true);
    expectWhole(netstring, "", "12:hello, world,", true);
    expectWhole(netstring, "", "0:,", true);
    expectWhole(netstring, "", "007:bond007,", true);
    expectWhole(netstring, "", "5:hell,", false);
    expectWhole(netstring, "", "3:hello,", false);
    std::vector<std::string> payloads;
    for (const Match& match : compiled(netstring)->findAll("5:hello,3:abc,1:x")) {
        payloads.emplace_back(*match.group("data"));
    }
    expectEqual(payloads.size(), std::size_t{2});
    expectEqual(payloads[1], std::string("abc"));
}

ALGEX_TEST(Capture, IntegerCapturesFeedConditions)
{
    constexpr std::string_view address = R"((?<a>\d{1,3})\.(?<b>\d{1,3})\.(?<c>\d{1,3})\.(?<d>\d{1,3}))";
    expectWhole(address, "max(a, b, c, d) <= 255", "192.168.0.1", true);
    expectWhole(address, "max(a, b, c, d) <= 255", "255.255.255.255", true);
    expectWhole(address, "max(a, b, c, d) <= 255", "256.1.1.1", false);
    expectWhole(address, "max(a, b, c, d) <= 255", "1.2.3.999", false);
    constexpr std::string_view date = R"((?<y>\d{4})-(?<m>\d\d)-(?<d>\d\d))";
    constexpr std::string_view validDay = "1 <= m <= 12 and 1 <= d <= 28 + (m + m / 8) % 2 + 2 % m + 2 * (1 / m)";
    expectWhole(date, validDay, "2023-01-31", true);
    expectWhole(date, validDay, "2023-02-28", true);
    expectWhole(date, validDay, "2023-02-29", false);
    expectWhole(date, validDay, "2023-04-31", false);
    expectWhole(date, validDay, "2023-08-31", true);
    expectWhole(date, validDay, "2023-12-31", true);
    expectWhole(date, validDay, "2023-13-01", false);
    expectWhole(date, validDay, "2023-00-10", false);
}

ALGEX_TEST(Capture, CapturesAreDeducedThenChecked)
{
    constexpr std::string_view sum = R"((?<a>\d+)\+(?<b>\d+)=(?<c>\d+))";
    expectWhole(sum, "c == a + b", "12+30=42", true);
    expectWhole(sum, "c == a + b", "12+30=43", false);
    expectWhole(sum, "c == a + b", "0+0=0", true);
    expectWhole(R"((?<a>\d+)\*(?<b>\d+)=(?<c>\d+))", "c == a * b", "6*7=42", true);
    expectWhole(R"((?<a>\d+)\*(?<b>\d+)=(?<c>\d+))", "c == a * b", "6*7=41", false);
    expectWhole(R"((?<a>\d+)-(?<b>\d+)=(?<c>\d+))", "c == a - b", "3-5=0", false);
    const std::string explanation = explanationOf(sum, "c == a + b", "12+30=43");
    expectTrue(explanation.contains("read 43, but c = 42 (deduced from `c == a + b`)"), explanation);
}

ALGEX_TEST(Capture, CountsAndCapturesShareVariables)
{
    expectWhole(R"(a{n}:(?<n>\d+))", "", "aaa:3", true);
    expectWhole(R"(a{n}:(?<n>\d+))", "", "aaa:4", false);
    expectWhole(R"((?<n>\d+)x{2*n})", "", "2xxxx", true);
    expectWhole(R"((?<n>\d+)x{2*n})", "", "2xxx", false);
    expectWhole(R"((?:(?<n>\d),)+)", "n > 0", "3,3,3,", true);
    expectWhole(R"((?:(?<n>\d),)+)", "n > 0", "3,4,", false);
}

ALGEX_TEST(Capture, TypesAreInferredOrDeclared)
{
    const auto integers = compiled(R"((?<n>\d+)-(?<m>[0-9]{2})-(?<w>\w+)-(?<x>\d|x))", "n >= 0 and m >= 0 and len(w) > 0 and len(x) == 1");
    const auto match = integers->matchWhole("42-07-abc-x");
    expectTrue(match.has_value(), "the typed captures match");
    expectEqual(*match->variable("n"), Integer{42});
    expectEqual(*match->variable("m"), Integer{7});
    expectEqual(*match->textVariable("w"), std::string_view("abc"));
    expectEqual(*match->textVariable("x"), std::string_view("x"));
    expectTrue(!match->variable("w").has_value(), "a text variable is not an integer");
    expectTrue(!match->textVariable("n").has_value(), "an integer variable is not a text");
    expectWhole(R"((?<x:hex>[0-9a-fA-F]+)=(?<y>\d+))", "x == y", "ff=255", true);
    expectWhole(R"((?<x:hex>[0-9a-fA-F]+)=(?<y>\d+))", "x == y", "10=16", true);
    expectWhole(R"((?<x:hex>[0-9a-fA-F]+)=(?<y>\d+))", "x == y", "10=10", false);
    expectWhole(R"((?<t:int>[+-]?\d+)C)", "t < 0", "-5C", true);
    expectWhole(R"((?<t:int>[+-]?\d+)C)", "t < 0", "+3C", false);
    expectWhole(R"((?<n:str>\d+)=\k{n + "!"})", "", "12=12!", true);
    expectWhole(R"((?<t:int>\w+))", "t == 12", "12", true);
    expectWhole(R"((?<t:int>\w+))", "t == 12", "1a", false);
}

ALGEX_TEST(Capture, NonNumbersAndTooLargeNumbersFailTheBinding)
{
    expectWhole(R"((?<n>\d*)x)", "n >= 0", "x", false);
    expectWhole(R"((?<n>\d+))", "n > 0", "99999999999999999999", true);
    expectWhole(R"((?<n>\d+))", "n > 0", "9223372036854775807", true);
    const std::string empty = explanationOf(R"((?<n>\d*)x)", "n >= 0", "x");
    expectTrue(empty.contains(R"(read "", which is not a natural number)"), empty);
    const std::string tooLarge(20'000, '9');
    expectWhole(R"((?<n>\d+))", "n > 0", tooLarge, false);
    const std::string explanation = explanationOf(R"((?<n>\d+))", "n > 0", tooLarge);
    expectTrue(explanation.contains("integer too large"), explanation);
}

ALGEX_TEST(Capture, UnreferencedNamedGroupsStayPlainCaptures)
{
    const auto plain = compiled(R"((?<word>\w+) (?<n>\d*)x)");
    const auto match = plain->matchWhole("hello x");
    expectTrue(match.has_value(), "an empty unreferenced group does not need to be a number");
    expectTrue(match->variables().empty(), "unreferenced groups are not variables");
    expectEqual(*match->group("word"), std::string_view("hello"));
}

ALGEX_TEST(Capture, ExpressionReferencesMatchComputedText)
{
    expectWhole(R"((?<w>[a-z]+)-\k{reverse(w)})", "", "abc-cba", true);
    expectWhole(R"((?<w>[a-z]+)-\k{reverse(w)})", "", "abc-abc", false);
    expectWhole(R"((?<w>[a-z]+)-\k{reverse(w)})", "", "a-a", true);
    expectWhole(R"((?i)(?<w>[a-z]+)=\k{upper(w)})", "", "abc=ABC", true);
    expectWhole(R"((?i)(?<w>[a-z]+)=\k{upper(w)})", "", "abc=aBc", true);
    expectWhole(R"((?<w>[a-z]+)=\k{upper(w)})", "", "abc=aBc", false);
    expectWhole(R"((?<n>\d+)\+1=\k{n + 1})", "", "41+1=42", true);
    expectWhole(R"((?<n>\d+)\+1=\k{n + 1})", "", "007+1=8", true);
    expectWhole(R"((?<n>\d+)\+1=\k{n + 1})", "", "41+1=43", false);
    expectWhole(R"((?<n>\d+):\k{"x" * n})", "", "3:xxx", true);
    expectWhole(R"((?<n>\d+):\k{"x" * n})", "", "3:xx", false);
    expectWhole(R"(\k{"}"}\k{ "a" + "b" }{2})", "", "}abab", true);
    const std::string mismatch = explanationOf(R"((?<w>[a-z]+)-\k{reverse(w)})", "", "hello-ollex");
    expectTrue(mismatch.contains(R"(`\k{reverse(w)}` expects "olleh", found 'x' instead of 'h')"), mismatch);
    const std::string unavailable = explanationOf(R"(\k{w}(?<w>a))", "", "aa");
    expectTrue(unavailable.contains("uses w, not read yet"), unavailable);
}

ALGEX_TEST(Capture, TextVariablesAreDeduced)
{
    constexpr std::string_view mirrored = R"((?<a>[a-z]+)\|(?<b>[a-z]+))";
    expectWhole(mirrored, "b == reverse(a)", "abc|cba", true);
    expectWhole(mirrored, "b == reverse(a)", "abc|cbx", false);
    const std::string explanation = explanationOf(mirrored, "b == reverse(a)", "abc|cbx");
    expectTrue(explanation.contains(R"(read "cbx", but b = "cba" (deduced from `b == reverse(a)`))"), explanation);
    expectWhole(R"((?<a>[a-z]+)=(?<b>[a-z]+))", R"(a == b and startsWith(a, "x"))", "xy=xy", true);
    expectWhole(R"((?<a>[a-z]+)=(?<b>[a-z]+))", R"(a == b and startsWith(a, "x"))", "yy=yy", false);
}

ALGEX_TEST(Capture, TypeErrorsAreReportedAtCompileTime)
{
    expectTrue(compileErrorOf(R"((?<w>[a-z]+)a{w})").contains("integer expression is expected"), "a text cannot count repetitions");
    expectTrue(compileErrorOf(R"((?<n>\d+)\k{n > 1})").contains("a text or an integer"), "\\k{} needs a value");
    expectTrue(compileErrorOf(R"((?<n:float>\d+))").contains("unknown capture type"), "unknown capture type");
    expectTrue(compileErrorOf(R"((?<w>[a-z]+))", "w == 1").contains("on both sides"), "text compared with an integer");
    expectTrue(compileErrorOf(R"(\k{x})").contains("read by no named group"), "unknown variable in \\k{}");
    expectTrue(compileErrorOf(R"(\k{1)").contains("`}` expected"), "unclosed \\k{");
    expectTrue(compileErrorOf(R"(\k)").contains("`<` or `{` expected"), "bare \\k");
}

ALGEX_TEST(Capture, MatchExposesTypedValues)
{
    const auto match = compiled(R"((?<w>[a-z]+)=(?<n>\d+))", "len(w) == n")->matchWhole("abc=3");
    expectTrue(match.has_value(), "abc has 3 letters");
    expectEqual(match->variables().size(), std::size_t{2});
    expectEqual(match->variables()[0].describe(), std::string(R"(w = "abc")"));
    expectEqual(match->variables()[1].describe(), std::string("n = 3"));
    expectTrue(match->variables()[0].holdsText() && !match->variables()[1].holdsText(), "kinds are exposed");
}

ALGEX_TEST(Capture, GeneratedExamplesRespectCaptures)
{
    const auto sum = compiled(R"((?<a>\d)\+(?<b>\d)=(?<c>\d+))", "c == a + b");
    const std::vector<std::string> sums = sum->generateExamples();
    expectEqual(sums.size(), std::size_t{10});
    for (const std::string& example : sums) {
        expectTrue(sum->matchesWhole(example), std::format("{} is a correct sum", example));
    }
    const auto mirrored = compiled(R"((?<w>[a-c]{2,3})-\k{reverse(w)})");
    const std::vector<std::string> mirrors = mirrored->generateExamples(GenerationOptions{.count = 5});
    expectEqual(mirrors.size(), std::size_t{5});
    for (const std::string& example : mirrors) {
        expectTrue(mirrored->matchesWhole(example), std::format("{} is mirrored", example));
    }
    const auto netstring = compiled(R"((?<n>\d+):.{n},)");
    const std::vector<std::string> netstrings = netstring->generateExamples(GenerationOptions{.count = 5});
    expectTrue(!netstrings.empty(), "netstrings can be generated");
    for (const std::string& example : netstrings) {
        expectTrue(netstring->matchesWhole(example), std::format("{} is a netstring", example));
    }
    const auto counter = compiled(R"((?<a>\d)\+(?<b>\d)=(?<c>\d))", "c == a + b");
    for (const std::string& example : counter->generateCounterExamples(GenerationOptions{.count = 5})) {
        expectTrue(!counter->matchesWhole(example), std::format("{} is a wrong sum", example));
    }
}
