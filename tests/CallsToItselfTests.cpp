#include "Algex/Algex.hpp"
#include "Algex/ReadingSteps.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"
#include "tools/ReferenceRecognizer.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

// Rules that call themselves, and how little is left of it once the steps are written: S = <S><S><S>|a is a(aa)*.

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::kernelOf;
using PatternTesting::repeated;
using PatternTesting::TestedRules;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

ReadingSteps stepsOf(const TestedRules& rules)
{
    const KernelPattern kernel = kernelOf(rules);
    return readingStepsOf(kernel, kernel.startRule);
}

// A call that is the last step of its rule leaves nobody waiting for its end.
std::size_t callsWaitedFor(const TestedRules& rules)
{
    const ReadingSteps steps = stepsOf(rules);
    return static_cast<std::size_t>(std::ranges::count_if(steps.steps, [](const Step& step) { return std::holds_alternative<CallRule>(step) && !std::get<CallRule>(step).isTheLastStep; }));
}

std::string sixDifferentNumbersBelowFive()
{
    std::string condition = "u < 5";
    for (char number = 'v'; number <= 'z'; ++number) {
        condition += std::format(" and {} < 5", number);
        for (char other = 'u'; other < number; ++other) {
            condition += std::format(" and {} != {}", number, other);
        }
    }
    return condition;
}

struct RuleAndRegularExpression {
    TestedRules rule;
    const char* expression;
    std::u32string_view alphabet;
    std::size_t longestWord;
};

}

// ─── Rules that are regular expressions ──────────────────────────────────────

TEST_CASE(rulesThatCallThemselvesReadTheWordsOfTheirRegularExpression)
{
    const RuleAndRegularExpression sameWords[] = {
        {{{"S", "<S><S><S>|a"}}, "a(aa)*", U"ab", 9},
        {{{"S", "<S><S><S>|a|b"}}, "[ab]([ab][ab])*", U"ab", 9},
        {{{"S", "<S>{4}|a"}}, "a(aaa)*", U"a", 40},
        {{{"S", "<S>{3}|<S>{4}|a"}}, "a(aa|aaa)*", U"a", 40},
        {{{"S", "<S><S><S>|ab|c"}}, "(ab|c)((ab|c)(ab|c))*", U"abc", 7},
        {{{"S", "<S>,<S>,<S>|a"}}, "a(,a,a)*", U"a,", 11},
        {{{"S", "<S>,<S>,<S>|<S>;<S>|a"}}, "a(;a|,a(;a)*,a)*", U"a,;", 9},
        {{{"S", R"( *<S> *\+ *<S> *|1+)"}}, R"(1+| *1+( *\+ *1+)+ *)", U"1+ ", 8},
        {{{"S", "-<S>|<S>,<S>|a"}}, "-*a(,-*a)*", U"a,-", 8},
        {{{"S", "<S>a<S><S><S>|<S><S>|a"}}, "a+", U"ab", 9},
        {{{"S", "<Pair>a<S>|<Pair>|a"}, {"Pair", "<S><S>|b"}}, "[ab]+", U"ab", 9},
        {{{"S", "<Three><S>|a<S>|<Three>|b"}, {"Three", "<S><S><S>|a"}}, "[ab]|a[ab]|[ab]{3,}", U"ab", 9},
        {{{"Text", "<Line><Text>|<Line>"}, {"Line", "<Word>;"}, {"Word", "<Letter><Word>|<Letter>"}, {"Letter", "a|b"}}, "([ab]+;)+", U"ab;", 7},
    };
    for (const auto& [rule, expression, alphabet, longestWord] : sameWords) {
        const ReadingSteps steps = stepsOf(rule);
        const ReadingSteps regularSteps = stepsOf(expression);
        expectEqual(callsWaitedFor(rule), std::size_t{0});
        for (const std::u32string& word : LanguageEnumeration::everyWordUpTo(alphabet, longestWord)) {
            expectTrue(WordReader(steps).accepts(word) == WordReader(regularSteps).accepts(word), std::format("{} and {} do not agree on \"{}\"", rule.rules.front().expression, expression, encodeUtf8(word)));
        }
    }
}

// With a second separator, the ones that open have to be counted: no regular expression reads these words.
TEST_CASE(ruleThatIsNoRegularExpressionStillCounts)
{
    const Pattern pattern = compiled({{"S", "<S>,<S>,<S>|<S>;<S>;<S>|a"}});
    for (std::size_t opened = 0; opened < 12; ++opened) {
        for (std::size_t closed = 0; closed < 12; ++closed) {
            expectEqual(pattern.accepts("a" + repeated(",a;a", opened) + repeated(";a,a", closed)), opened == closed);
        }
    }
}

// ─── Calls that nobody makes ─────────────────────────────────────────────────

// Each of these rules reads some words in several ways, and the calls would only tell them apart.
TEST_CASE(callsThatOnlyGiveMoreWaysToReadAreLeftOut)
{
    expectEqual(callsWaitedFor({{"S", "<S><S>|a"}}), std::size_t{0});
    expectEqual(callsWaitedFor({{"S", "<S>?<S>|a"}}), std::size_t{0});
    expectEqual(callsWaitedFor({{"S", "<S>{2,5}|a"}}), std::size_t{0});
    expectEqual(callsWaitedFor({{"S", "(<S>,)*<S>|a"}}), std::size_t{0});
    expectEqual(callsWaitedFor({{"E", R"(<E> *[+*] *<E>|\d+)"}}), std::size_t{0});
    expectEqual(callsWaitedFor({{"E", "<Sum>|<Number>"}, {"Sum", R"(<E>(\+<E>)+)"}, {"Number", R"(\d+)"}}), std::size_t{0});
    expectEqual(callsWaitedFor({{"S", "<S>a{n}b{n}<S>|c"}}), std::size_t{0});
    expectEqual(callsWaitedFor({{"S", "<S>a{n}<S>|b(){n}", "n > 0"}}), std::size_t{0});
    std::string operations;
    for (char name = 'A'; name <= 'Z'; ++name) {
        operations += std::format("<E>{}<E>|", name);
    }
    expectEqual(callsWaitedFor({{"E", R"((<Operation>)|\d+)"}, {"Operation", operations + "<E>;"}}), std::size_t{0});
}

TEST_CASE(callsAfterWhichTheRuleHasMoreToReadAreKept)
{
    expectEqual(callsWaitedFor({{"S", R"(\(<S>\)<S>|())"}}), std::size_t{1});
    expectEqual(callsWaitedFor({{"E", R"(<E>\+<E>|\(<E>\)|\d+)"}}), std::size_t{1});
    expectEqual(callsWaitedFor({{"E", R"(<E>\?<E>:<E>|\w)"}}), std::size_t{1});
    expectEqual(callsWaitedFor({{"S", "a<S>b|<S><S>|ab"}}), std::size_t{1});
    expectEqual(callsWaitedFor({{"S", "a<S>a|b<S>b|a|b|()"}}), std::size_t{2});
}

// ─── Calls that read less than the rule ──────────────────────────────────────

// Any of the rules may read a d at its end. The first one reads them all: the others are a loop, and S is x|a+xd*. Where a
// rule reads one d at most, the ones that are left have to be counted.
TEST_CASE(callLeavesToItsCallerWhatBothCouldRead)
{
    const TestedRules anyNumber{{"S", "a<S>d*|x"}};
    const TestedRules oneAtMost{{"S", "a<S>d?|x"}};
    expectEqual(callsWaitedFor(anyNumber), std::size_t{0});
    expectEqual(callsWaitedFor(oneAtMost), std::size_t{1});
    for (std::size_t opened = 0; opened < 8; ++opened) {
        for (std::size_t closed = 0; closed < 10; ++closed) {
            const std::string word = std::string(opened, 'a') + "x" + std::string(closed, 'd');
            expectEqual(compiled(anyNumber).accepts(word), closed == 0 || opened > 0);
            expectEqual(compiled(oneAtMost).accepts(word), closed <= opened);
        }
    }
}

// Before a semicolon, a call leaves to its caller the semicolons that come next, and before a comma the commas.
TEST_CASE(ruleHasOneFormForEachKindOfCall)
{
    const TestedRules rules{{"S", "<S>,<S>;<S>|<S>;<S>,<S>|a"}};
    const KernelPattern kernel = kernelOf(rules);
    const ReadingSteps steps = stepsOf(rules);
    expectEqual(steps.calledRules.size(), std::size_t{3});
    for (const std::u32string& word : LanguageEnumeration::everyWordUpTo(U"a,;", 7)) {
        expectTrue(WordReader(steps).accepts(word) == ReferenceRecognizer::wordBelongsToRule(kernel, kernel.startRule, word), std::format("on \"{}\"", encodeUtf8(word)));
    }
}

// Between a and c, the caller reads an x by itself: the call begins with a y. After the comma the rule starts again, and may
// begin with an x like any other time.
TEST_CASE(ruleThatStartsAgainMayBeginInAnyWay)
{
    const TestedRules rules{{"S", "x|y,<S>|a(x|<S>)c"}};
    const KernelPattern kernel = kernelOf(rules);
    const ReadingSteps steps = stepsOf(rules);
    expectTrue(WordReader(steps).accepts(U"ay,xc") && WordReader(steps).accepts(U"ay,ay,y,xcc") && !WordReader(steps).accepts(U"ay,c"), "a call that begins with a y");
    for (const std::u32string& word : LanguageEnumeration::everyWordUpTo(U"acxy,", 6)) {
        expectTrue(WordReader(steps).accepts(word) == ReferenceRecognizer::wordBelongsToRule(kernel, kernel.startRule, word), std::format("on \"{}\"", encodeUtf8(word)));
    }
}

// The rule may be empty: a call that begins with a letter begins with an empty call, then goes on after it. Its caller could
// only make the same call. There are too many letters for a copy of their steps at each end.
TEST_CASE(callBeginsWithWhatComesAfterAnEmptyOne)
{
    std::string operators;
    for (char name = 'a'; name <= 'z'; ++name) {
        operators += std::format("<S>{}<S>!<S>|", name);
    }
    const Pattern pattern = compiled({{"S", operators + "()"}});
    expectTrue(pattern.accepts("ab!!") && pattern.accepts("ab!c!!d!") && pattern.accepts(""), "a letter for each mark");
    expectTrue(!pattern.accepts("ab!") && !pattern.accepts("a!!b") && !pattern.accepts("!a"), "and a mark for each letter");
}

// Where a rule counts, a call and its caller do not carry the same counts: the call reads the rule in whole.
TEST_CASE(ruleThatCountsIsCalledInWhole)
{
    const TestedRules rules{{"S", "<S>,<S>,<S>|a{n}b{n}"}};
    expectEqual(stepsOf(rules).calledRules.size(), std::size_t{1});
    const Pattern pattern = compiled(rules);
    expectTrue(pattern.accepts("ab,aabb,") && pattern.accepts("ab,ab,ab,aabb,") && !pattern.accepts("ab,ab") && !pattern.accepts("ab,aab,ab"), "an odd number of blocks");
}

// ─── Rules that only read characters ─────────────────────────────────────────

TEST_CASE(regularRuleIsWrittenInThePlaceOfItsCalls)
{
    const TestedRules lists{{"Program", "(<Kind> <Names>;)*"}, {"Kind", "int|char"}, {"Names", "<Name>,<Names>|<Name>"}, {"Name", "[a-z]+"}};
    const ReadingSteps steps = stepsOf(lists);
    expectTrue(steps.calledRules.size() == 1 && callsWaitedFor(lists) == 0, "a list written as a rule that ends with itself");
    const Pattern pattern = compiled(lists);
    expectTrue(pattern.accepts("int a,bc,d;char e;") && pattern.accepts("") && !pattern.accepts("int a,;") && !pattern.accepts("int a;char"), "its words are the same");
    expectEqual(stepsOf({{"Text", R"((<Group>;)*)"}, {"Group", R"(\(<Group>*\))"}}).calledRules.size(), std::size_t{2});
}

// The condition is asked about at the end of the rule, which would be lost. The compiler finds out by itself that the first
// one does not hold, and gives up on the last one.
TEST_CASE(regularRuleWithAConditionIsNotWrittenInPlace)
{
    for (const auto& [condition, accepts] : {std::pair(std::string("1 > 2"), false), std::pair(std::string("2 > 1"), true), std::pair(sixDifferentNumbersBelowFive(), false)}) {
        const Pattern pattern = compiled({{"S", "x<L>|y"}, {"L", "(a<L>|a)(){u}(){v}(){w}(){x}(){y}(){z}", condition}});
        expectEqual(pattern.accepts("xaaa"), accepts);
        expectTrue(pattern.accepts("y") && !pattern.accepts("x"), "the other words are the same");
    }
}

// A turn that takes no character is told from the others, and so is the end of the call.
TEST_CASE(regularRuleThatMayBeEmptyIsStillCalledInTurnsThatAreCounted)
{
    const Pattern pattern = compiled({{"S", "<L>{n}b{m}", "n == m"}, {"L", "a<L>|()"}});
    expectTrue(pattern.accepts("") && pattern.accepts("b") && pattern.accepts("bbb") && pattern.accepts("aaab") && pattern.accepts("aaabbbbb"), "any number of turns, since some may be empty");
    expectTrue(!pattern.accepts("a") && !pattern.accepts("aaa"), "but not none");
}
