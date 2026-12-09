#include "Algex/Algex.hpp"
#include "tools/TestFramework.hpp"

#include <functional>

#if __has_include(<pthread.h>) && !defined(__SANITIZE_ADDRESS__) && !defined(__EMSCRIPTEN__)
#include <pthread.h>
#define ALGEX_TESTS_SMALL_STACK 1
#endif

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

constexpr std::size_t smallStackBytes = 512 * 1024;

void runOnSmallStack(const std::function<void()>& work)
{
#ifdef ALGEX_TESTS_SMALL_STACK
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, smallStackBytes);
    pthread_t thread;
    const auto trampoline = [](void* argument) -> void* {
        (*static_cast<const std::function<void()>*>(argument))();
        return nullptr;
    };
    pthread_create(&thread, &attributes, trampoline, const_cast<std::function<void()>*>(&work));
    pthread_join(thread, nullptr);
    pthread_attr_destroy(&attributes);
#else
    work();
#endif
}

std::string repeated(std::string_view unit, std::size_t count)
{
    std::string text;
    for (std::size_t copy = 0; copy < count; ++copy) {
        text += unit;
    }
    return text;
}

std::string compileErrorOf(std::string_view pattern, std::string_view condition = {})
{
    const auto compiled = Pattern::compile(pattern, condition);
    return compiled ? std::string() : compiled.error().message();
}

std::vector<std::pair<std::size_t, std::size_t>> spansOf(const std::vector<Match>& matches)
{
    std::vector<std::pair<std::size_t, std::size_t>> spans;
    for (const Match& match : matches) {
        spans.emplace_back(match.start(), match.end());
    }
    return spans;
}

}

ALGEX_TEST(Review, DeepNestingIsRejectedWithoutExhaustingTheStack)
{
    runOnSmallStack([] {
        for (const std::string_view opening : {"(", "(?:", "(?=", "(?>", "(?i:"}) {
            const std::string deepest = repeated(opening, maximumGroupNesting) + "a" + repeated(")", maximumGroupNesting);
            const auto compiled = Pattern::compile(deepest);
            expectTrue(compiled.has_value(), std::format("{} levels of {} compile", maximumGroupNesting, opening));
            if (compiled) {
                expectTrue(compiled->containsMatch("xa"), std::format("{} levels of {} match", maximumGroupNesting, opening));
                (void)compiled->explain("b");
                (void)compiled->generateExamples(GenerationOptions{.count = 2});
            }
            const std::string tooDeep = repeated(opening, maximumGroupNesting + 1) + "a" + repeated(")", maximumGroupNesting + 1);
            expectTrue(compileErrorOf(tooDeep).contains("nested too deeply"), std::format("{} levels of {} are refused", maximumGroupNesting + 1, opening));
        }
        const std::string quantified = repeated("(?:", maximumGroupNesting) + "a{n}" + repeated(")*", maximumGroupNesting);
        const auto counted = Pattern::compile(quantified, "n > 1");
        expectTrue(counted.has_value() && counted->containsMatch("aab"), "nested quantified counts");

        const std::string parentheses = repeated("(", maximumExpressionNesting) + "n" + repeated(")", maximumExpressionNesting) + " > 0";
        expectTrue(compileErrorOf("a{n}", parentheses).empty(), "the deepest parenthesized condition compiles");
        const std::string tooManyParentheses = "(" + parentheses.substr(0, parentheses.size() - 4) + ") > 0";
        expectTrue(compileErrorOf("a{n}", tooManyParentheses).contains("nested too deeply"), "one more level of parentheses is refused");
        expectTrue(compileErrorOf("a{n}", repeated("not ", 2'000) + "n > 0").contains("nested too deeply"), "long chains of not are refused");
        expectTrue(compileErrorOf("a{n}", repeated("-", 2'000) + "n > 0").contains("nested too deeply"), "long chains of signs are refused");

        std::string alternatives;
        for (std::size_t value = 0; value < maximumExpressionDepth - 1; ++value) {
            alternatives += std::format("{}n == {}", alternatives.empty() ? "" : " or ", value);
        }
        const auto longCondition = Pattern::compile("a{n}", alternatives);
        expectTrue(longCondition.has_value() && longCondition->matchesWhole("aaa"), "the longest chain of `or` compiles and runs");
        expectTrue(compileErrorOf("a{n}", alternatives + " or n == 5000 or n == 5001").contains("too deep"), "a longer chain is refused");
    });
}

ALGEX_TEST(Review, UnicodeMatchesNeverStartInsideACharacter)
{
    const auto empty = Pattern::compile("");
    expectEqual(spansOf(empty->findAll("éa")).size(), std::size_t{3}, "one empty match per character boundary");
    const auto notFollowed = Pattern::compile("(?!.)");
    const auto atEnd = notFollowed->findFirst("aébcAA");
    expectTrue(atEnd.has_value() && atEnd->start() == std::string_view("aébcAA").size(), "(?!.) only holds at the end");
    const auto boundary = Pattern::compile(R"(\B)");
    expectEqual(spansOf(boundary->findAll("éé")).size(), std::size_t{1}, "\\B holds once, between the two letters");
    const auto bytes = Pattern::compile("", {}, PatternOptions{.unicode = false});
    expectEqual(spansOf(bytes->findAll("é")).size(), std::size_t{3}, "byte patterns still stop at every byte");
}

ALGEX_TEST(Review, EmptyMatchContinuationFollowsTheRequestedConvention)
{
    const auto pattern = Pattern::compile(R"(\b|\w+)");
    using Spans = std::vector<std::pair<std::size_t, std::size_t>>;
    expectTrue(spansOf(pattern->findAll("ab cd")) == Spans{{0, 0}, {1, 2}, {2, 2}, {3, 3}, {4, 5}, {5, 5}}, "ECMAScript skips one character after an empty match");
    expectTrue(spansOf(pattern->findAll("ab cd", {}, EmptyMatchContinuation::SamePositionNonEmpty)) == Spans{{0, 0}, {0, 2}, {2, 2}, {3, 3}, {3, 5}, {5, 5}},
        "Python and Perl retry the same position for a non-empty match");
    const auto stars = Pattern::compile("x*");
    expectTrue(spansOf(stars->findAll("abxd", {}, EmptyMatchContinuation::SamePositionNonEmpty)) == Spans{{0, 0}, {1, 1}, {2, 3}, {3, 3}, {4, 4}}, "x* as in Python");
}

ALGEX_TEST(Review, TypedGroupsAreAlwaysVariables)
{
    const auto typed = Pattern::compile(R"((?<t:int>[+-]?\d+)=(?<h:hex>[0-9a-f]+)=(?<w:str>\w+))");
    const auto match = typed->matchWhole("-12=ff=xy");
    expectTrue(match.has_value(), "typed groups match");
    expectEqual(*match->variable("t"), BigInteger(-12));
    expectEqual(*match->variable("h"), BigInteger(255));
    expectEqual(*match->textVariable("w"), std::string_view("xy"));
    expectTrue(!typed->matchesWhole("12=fg=xy"), "a typed group that does not read a number fails");
}

ALGEX_TEST(Review, SingleQuotedTextLiterals)
{
    const auto pattern = Pattern::compile(R"((?<w:str>\w+))", R"(w == 'it\'s' or w == 'ab')");
    expectTrue(pattern.has_value() && pattern->matchesWhole("ab"), "single quotes delimit a text literal");
    expectTrue(compileErrorOf("a", "'abc").contains("`'` expected"), "an unterminated single-quoted literal is reported");
}

ALGEX_TEST(Review, ExplanationsOfImpossibleCounts)
{
    const auto bounded = Pattern::compile(R"((?<m:int>-?\d+),(?<n:int>-?\d+):a{m,n})");
    const std::string inverted = bounded->explain("3,1:aa").toText();
    expectTrue(inverted.contains("at least 3 and at most 1 repetitions"), inverted);
    const std::string negative = bounded->explain("0,-2:").toText();
    expectTrue(negative.contains("would be negative (-2)"), negative);
}

ALGEX_TEST(Review, PrefixMatchesAreAnchoredButNotWhole)
{
    const auto netstring = Pattern::compile(R"((?<n>\d+):(?<data>.{n}),)");
    const auto prefix = netstring->matchPrefix("3:abc,5:hello,");
    expectTrue(prefix.has_value() && prefix->end() == 6, "the first netstring is matched");
    expectTrue(!netstring->matchPrefix("x3:abc,").has_value(), "a prefix match does not search");
    const auto second = netstring->matchPrefix("3:abc,5:hello,", 6);
    expectTrue(second.has_value() && second->group("data") == "hello", "a prefix match starts where asked");
    expectTrue(!netstring->matchPrefix("3:abc,", 99).has_value(), "beyond the text");
}
