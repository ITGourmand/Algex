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

template <typename Element>
std::string describeList(const std::vector<Element>& list)
{
    std::string elements;
    for (const Element& element : list) {
        elements += std::format("{}{}", elements.empty() ? "" : ", ", element);
    }
    return std::format("[{}]", elements);
}

template <typename Element>
void expectList(const std::vector<Element>* actual, const std::vector<Element>& expected, std::source_location location = std::source_location::current())
{
    if (actual == nullptr) {
        TestFramework::reportFailure(std::format("expected the list {}, got no list", describeList(expected)), location);
    } else if (*actual != expected) {
        TestFramework::reportFailure(std::format("expected the list {}, got {}", describeList(expected), describeList(*actual)), location);
    }
}

std::string repeated(std::string_view unit, std::size_t count)
{
    std::string text;
    for (std::size_t copy = 0; copy < count; ++copy) {
        text += unit;
    }
    return text;
}

}

ALGEX_TEST(List, CountsAreCollectedPerIteration)
{
    const auto blocks = compiled("(?:a{c[]}b)*", "sum(c) == 5");
    const auto match = blocks->matchWhole("aabaaab");
    expectTrue(match.has_value(), "2 + 3 = 5");
    expectList(match->integerListVariable("c"), std::vector<BigInteger>({2, 3}));
    expectWhole("(?:a{c[]}b)*", "sum(c) == 5", "abab", false);
    expectWhole("(?:a{c[]};)*", "count(c) == 3", "a;aa;;", true);
    expectWhole("(?:a{c[]};)*", "count(c) == 3", "a;aa;", false);
    expectWhole("(?:a{c[]};)*", "max(c) <= 2 and min(c) >= 1", "a;aa;a;", true);
    expectWhole("(?:a{c[]};)*", "max(c) <= 2 and min(c) >= 1", "a;aaa;", false);
    expectWhole("(?:a{c[]};)*", "c[0] == 1 and c[-1] == 3 and c[1] == 2", "a;aa;aaa;", true);
    expectWhole("(?:a{c[]};)*", "c[3] == 1", "a;aa;aaa;", false);
    expectWhole("(?:a{c[]};)*", "count(c) == 0 and sum(c) == 0", "", true);
}

ALGEX_TEST(List, ScalarUseOfAListIsItsLastValue)
{
    expectWhole("(?:a{c[]}b{c})*", "", "abaabbaaabbb", true);
    expectWhole("(?:a{c[]}b{c})*", "", "abaabbaaabb", false);
    expectWhole("(?:a{c[]}(?{ c > 1 })b)*", "", "aabaaab", true);
    expectWhole("(?:a{c[]}(?{ c > 1 })b)*", "", "aabab", false);
    expectWhole("(?:a{c}b)*", "", "aabaab", true);
    expectWhole("(?:a{c}b)*", "", "aabaaab", false);
}

ALGEX_TEST(List, NetstringListsHaveTheirOwnLengths)
{
    constexpr std::string_view netstrings = R"((?:(?<n[]>\d+):.{n},)*)";
    const auto list = compiled(netstrings);
    const auto match = list->matchWhole("5:hello,3:abc,0:,12:hello, world,");
    expectTrue(match.has_value(), "a list of netstrings of different lengths");
    expectList(match->integerListVariable("n"), std::vector<BigInteger>({5, 3, 0, 12}));
    expectWhole(netstrings, "", "5:hello,3:ab,", false);
    expectWhole(netstrings, "count(n) == 2", "1:a,2:bc,", true);
    const std::string explanation = explanationOf(netstrings, "", "1:a,2:b");
    expectTrue(explanation.contains("with n = [1, 2]"), explanation);
}

ALGEX_TEST(List, TextListsKeepEveryCapture)
{
    const auto words = compiled(R"((?:(?<w[]>[a-z]+);)*)", "count(w) == 2 and w[0] == reverse(w[1])");
    const auto match = words->matchWhole("abc;cba;");
    expectTrue(match.has_value(), "a word and its reverse");
    expectList(match->textListVariable("w"), std::vector<std::string>({"abc", "cba"}));
    expectEqual(match->variables()[0].describe(), std::string(R"(w = ["abc", "cba"])"));
    expectWhole(R"((?:(?<w[]>[a-z]+);)*)", "count(w) == 2 and w[0] == reverse(w[1])", "abc;abc;", false);
    expectWhole(R"((?:(?<w[]>[a-z]+)=\k{upper(w)};)*)", "", "ab=AB;c=C;", true);
    expectWhole(R"((?:(?<w[]>[a-z]+)=\k{upper(w)};)*)", "", "ab=AB;c=D;", false);
}

ALGEX_TEST(List, UnmeasuredVariablesInComputedCountsAreExplained)
{
    const std::string explanation = explanationOf(R"((?:(?<n[]>\d):.{n + m},)*b{m})", "", "1:ab,b");
    expectTrue(explanation.contains("the count uses m, not known yet when the quantifier is reached"), explanation);
    const std::string empty = explanationOf("(?:a{c[]};)*", "c[0] == 1", "");
    expectTrue(empty.contains("index out of the list"), empty);
}

ALGEX_TEST(List, DeclarationErrorsAreExplicit)
{
    expectTrue(compileErrorOf("a{n}(?{count(n) > 0})").contains("expects a list variable"), "count of a single value");
    expectTrue(compileErrorOf("a{n}(?{n[0] > 0})").contains("is not a list"), "indexing a single value");
    expectTrue(compileErrorOf(R"((?:(?<w[]>[a-z]+);)*(?{sum(w) > 0}))").contains("list of integers"), "sum of texts");
    expectTrue(compileErrorOf("a{c[],5}").contains("exact form"), "a list count with a range");
    expectTrue(compileErrorOf("a{c[]}(?{c[] > 0})").contains("declares a list"), "a declaration used as a value");
    expectTrue(compileErrorOf(R"(a{n[]}(?<n>\d))").contains("write this group (?<n[]>...)"), "a single group for a list name");
    expectTrue(compileErrorOf("(?<w[]x>a)").contains("`>` expected"), "garbage after the list marker");
}

ALGEX_TEST(Recursion, BalancedStructures)
{
    constexpr std::string_view parentheses = R"(\((?:[^()]|(?R))*\))";
    expectWhole(parentheses, "", "(a(b)c)", true);
    expectWhole(parentheses, "", "(()", false);
    expectWhole(parentheses, "", "()()", false);
    std::vector<std::string> found;
    for (const Match& match : compiled(parentheses)->findAll("x(a(b))y(c) (()")) {
        found.emplace_back(match.text());
    }
    expectEqual(found.size(), std::size_t{3});
    expectEqual(found[0], std::string("(a(b))"));
    expectEqual(found[2], std::string("()"));
    expectWhole("(?<p>a(?&p)?b)", "", "aaabbb", true);
    expectWhole("(?<p>a(?&p)?b)", "", "aabbb", false);
    expectWhole(R"((?<e>(?<t>\d+|\((?&e)\))(?:[+*](?&t))*))", "", "1+(2*3)+4", true);
    expectWhole(R"((?<e>(?<t>\d+|\((?&e)\))(?:[+*](?&t))*))", "", "1+(2*3", false);
    expectWhole(R"((?P<p>a(?P>p)?b))", "", "aabb", true);
    expectWhole(R"((a(?1)?b))", "", "aabb", true);
}

ALGEX_TEST(Recursion, CapturesAreRestoredAfterEachCall)
{
    constexpr std::string_view palindrome = R"((?<p>(.)(?&p)\2|.?))";
    for (const std::string_view text : {"racecar", "abba", "a", "", "abcdcba"}) {
        expectWhole(palindrome, "", text, true);
    }
    expectWhole(palindrome, "", "abca", false);
    expectWhole(palindrome, "", "abcab", false);
    const auto match = compiled(R"((?<p>x(?&p)?y))")->matchWhole("xxyy");
    expectEqual(*match->group("p"), std::string_view("xxyy"));
}

ALGEX_TEST(Recursion, LoopCountersAreRestoredAfterEachCall)
{
    expectWhole(R"((?<p>(?:x(?&p)?y){2}))", "", "xyxy", true);
    expectWhole(R"((?<p>(?:x(?&p)?y){2}))", "", "xxyxyyxy", true);
    expectWhole(R"((?<p>(?:x(?&p)?y){2}))", "", "xxyxyy", false);
}

ALGEX_TEST(Recursion, VariablesFollowTheSameRulesAsLoops)
{
    expectWhole("(?<p>x{n}(?:-(?&p))?)", "", "xx-xx-xx", true);
    expectWhole("(?<p>x{n}(?:-(?&p))?)", "", "xx-x", false);
    const auto lists = compiled("(?<p>a{c[]}(?:,(?&p))?)");
    expectList(lists->matchWhole("aa,aaa,a")->integerListVariable("c"), std::vector<BigInteger>({2, 3, 1}));
    expectWhole(R"((?<t>\[(?:(?<v[]>\d+)|(?&t))(?:,(?:(?<w>x)|(?&t)))*\]))", "", "[1,[2,x],x]", true);
}

ALGEX_TEST(Recursion, LeftRecursionAndDepthAreBounded)
{
    expectWhole("(?<p>(?&p)a|b)", "", "b", true);
    expectWhole("(?<p>(?&p)a|b)", "", "baa", false);
    const std::string leftRecursion = explanationOf("(?<p>(?&p)a)", "", "aaa");
    expectTrue(leftRecursion.contains("left recursion"), leftRecursion);
    expectWhole(R"(\((?R)?\))", "", repeated("(", 50'000) + repeated(")", 50'000), true);
    const std::string tooDeep = explanationOf(R"(\((?R)?\))", "", repeated("(", 100'002) + repeated(")", 100'002));
    expectTrue(tooDeep.contains("recursion deeper than"), tooDeep.substr(0, 400));
}

ALGEX_TEST(Recursion, ExamplesAreGeneratedThroughCalls)
{
    const auto parentheses = compiled(R"(\((?R)*\))");
    const std::vector<std::string> nested = parentheses->generateExamples(GenerationOptions{.count = 6});
    expectEqual(nested.size(), std::size_t{6});
    for (const std::string& example : nested) {
        expectTrue(parentheses->matchesWhole(example), std::format("{} is balanced", example));
    }
    const auto lists = compiled("(?:a{c[]}b){2,3}", "sum(c) == 3");
    for (const std::string& example : lists->generateExamples(GenerationOptions{.count = 6})) {
        expectTrue(lists->matchesWhole(example), std::format("{} sums to 3", example));
    }
    const auto netstrings = compiled(R"((?:(?<n[]>\d):.{n},)+)");
    const std::vector<std::string> generated = netstrings->generateExamples(GenerationOptions{.count = 5});
    expectTrue(!generated.empty(), "netstring lists can be generated");
    for (const std::string& example : generated) {
        expectTrue(netstrings->matchesWhole(example), std::format("{} is a netstring list", example));
    }
}

ALGEX_TEST(Recursion, ErrorsAreReportedAtCompileTime)
{
    expectTrue(compileErrorOf("(?&nope)").contains("does not exist"), "unknown group");
    expectTrue(compileErrorOf("(?3)(a)").contains("does not exist"), "unknown group number");
    expectTrue(compileErrorOf("(?<=(?R))a").contains("bounded length"), "recursion inside a lookbehind");
    expectTrue(compileErrorOf("(?R").contains("`)` expected"), "unclosed call");
}

ALGEX_TEST(Recursion, RegressionsFoundAgainstPcre2)
{
    expectWhole(R"((?<w>ab){2}(?{ w == "ab" }))", "", "abab", true);
    const auto calledLiteral = compiled("(?&g0)*(?<g0>b)?");
    expectEqual(calledLiteral->findFirst("bb)b)b")->text(), std::string_view("bb"));
    const auto calledOptional = compiled("(?&g0)(?<g0>b*)?");
    const auto empty = calledOptional->findFirst(")");
    expectTrue(empty.has_value() && empty->length() == 0, "a call to a group that can be empty matches the empty text");
    const auto openGroup = compiled(R"((?<g0>b(?:a\(|b??\1))(?&g0)?)");
    const auto found = openGroup->findFirst(")b(ba(b)");
    expectEqual(found->start(), std::size_t{3});
    expectEqual(found->end(), std::size_t{6});
    const auto selfReference = compiled(R"((a|b\1)+)")->matchWhole("aba");
    expectEqual(*selfReference->group(1), std::string_view("ba"));
    expectTrue(!compiled(R"((a|b\1)+)")->matchesWhole("abab"), "an open group refers to its previous value");
}

ALGEX_TEST(List, EqualitiesWithAListUseItsLastValue)
{
    expectWhole("(?:a{c[]}b)*(?{ n == c })x{n}", "", "aabxx", true);
    expectWhole("(?:a{c[]}b)*(?{ n == c })x{n}", "", "aabxxx", false);
    expectWhole("(?:a{c[]}b)*(?{ n == c + 1 })x{n}", "", "abaabxxx", true);
}

ALGEX_TEST(Stack, PopRemovesTheLastValueOfAList)
{
    constexpr std::string_view brackets = R"((?:(?<o[]>[(\[{])|(?<c[]>[)\]}])(?{ contains("()[]{}", o + c) })(?<-o>)|[^()\[\]{}])*)";
    expectWhole(brackets, "count(o) == 0", "([]{x})", true);
    expectWhole(brackets, "count(o) == 0", "f(a[1]{2})", true);
    expectWhole(brackets, "count(o) == 0", "", true);
    expectWhole(brackets, "count(o) == 0", "([)]", false);
    expectWhole(brackets, "count(o) == 0", "((", false);
    expectWhole(brackets, "count(o) == 0", "())(", false);
    expectWhole(brackets, "", "((", true);
    constexpr std::string_view parentheses = R"((?:(?<o[]>\()|(?<-o>\))|x)*)";
    expectWhole(parentheses, "count(o) == 0", "(x(x))", true);
    expectWhole(parentheses, "count(o) == 0", "(x))(", false);
    const auto open = compiled(parentheses)->matchWhole("((x)");
    expectTrue(open.has_value(), "an open parenthesis stays on the stack");
    expectList(open->textListVariable("o"), std::vector<std::string>({"("}));
    const auto counts = compiled("a{c[]}b{c}(?<-c>)a{c[]}")->matchWhole("aabbaaa");
    expectTrue(counts.has_value(), "a count list can be popped too");
    expectList(counts->integerListVariable("c"), std::vector<BigInteger>({3}));
}

ALGEX_TEST(Stack, PopsGiveEachRecursionLevelItsOwnValue)
{
    constexpr std::string_view blocks = R"((?<r>(?<n[]>\d+)\[(?:x|(?&r))*\]\k{2*n}(?<-n>)))";
    expectWhole(blocks, "", "2[x3[x]6]4", true);
    expectWhole(blocks, "", "1[2[x]4x3[]6]2", true);
    expectWhole(blocks, "", "2[x3[x]6]6", false);
    expectWhole(R"((?<r>(?<n[]>\d+)\[(?:x|(?&r))*\]\k{2*n}))", "", "2[x3[x]6]6", true);
}

ALGEX_TEST(Stack, PopsAreUndoneOnBacktracking)
{
    expectWhole(R"((?<o[]>a)(?:(?<-o>b)c|b(?{ count(o) == 1 })d))", "", "abd", true);
    expectWhole(R"((?<o[]>[ab]){2}(?:(?<-o>)x|(?{ o == "b" })y))", "", "aby", true);
    expectWhole(R"((?<o[]>[ab]){2}(?:(?<-o>)x|(?{ o == "b" })y))", "", "aay", false);
    expectWhole(R"((?:(?<o[]>a)|(?<-o>b))*)", "count(o) == 0", "aabbab", true);
    expectWhole(R"((?:(?<o[]>a)|(?<-o>b))*)", "count(o) == 0", "abba", false);
}

ALGEX_TEST(Stack, EmptyPopsAreExplained)
{
    const std::string explanation = explanationOf(R"((?:(?<o[]>\()|(?<-o>\))|x)*)", "", "(x))(");
    expectTrue(explanation.contains("`(?<-o>\\))`: the list o is empty, nothing to pop"), explanation);
}

ALGEX_TEST(Stack, PopErrorsAreExplicit)
{
    expectTrue(compileErrorOf("(?<-o>a)").contains("which nothing collects"), "a list that nothing fills");
    expectTrue(compileErrorOf("(?<o>a)(?<-o>a)").contains("holds a single value"), "a plain group");
    expectTrue(compileErrorOf("a{n}(?<-n>)").contains("holds a single value"), "a plain count");
    expectTrue(compileErrorOf("(?<-1>a)").contains("must start with a letter"), "a number as a list name");
    expectTrue(compileErrorOf("(?<-o").contains("`>` expected"), "an unclosed pop");
}

ALGEX_TEST(Stack, ExamplesRespectThePops)
{
    const auto parentheses = compiled(R"((?:(?<o[]>\()|(?<-o>\))|x)*)", "count(o) == 0");
    const std::vector<std::string> examples = parentheses->generateExamples(GenerationOptions{.count = 8, .maximumLength = 10});
    expectTrue(examples.size() >= 6, std::format("{} examples", examples.size()));
    for (const std::string& example : examples) {
        expectTrue(parentheses->matchesWhole(example), std::format("{} is balanced", example));
    }
    for (const std::string& counterExample : parentheses->generateCounterExamples(GenerationOptions{.count = 4, .maximumLength = 6})) {
        expectTrue(!parentheses->matchesWhole(counterExample), std::format("{} is not balanced", counterExample));
    }
}
