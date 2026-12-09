#include "Algex/Algex.hpp"
#include "tools/TestFramework.hpp"

#include <functional>

#if defined(__SANITIZE_ADDRESS__)
#define ALGEX_TESTS_ADDRESS_SANITIZER 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define ALGEX_TESTS_ADDRESS_SANITIZER 1
#endif
#endif

#if __has_include(<pthread.h>) && !defined(ALGEX_TESTS_ADDRESS_SANITIZER) && !defined(__EMSCRIPTEN__)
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

ALGEX_TEST(Review, HugeCountsOverIdleIterationsAnswerAtOnce)
{
    const auto counted = Pattern::compile(R"((?<n>\d+):(?:x?){n})");
    const auto owed = counted->matchWhole("999999999999:");
    expectTrue(owed.has_value() && *owed->variable("n") == BigInteger(999'999'999'999), "a count read in the text may owe a thousand billion empty iterations");
    expectTrue(counted->matchesWhole("999999999999:xxx") && !counted->matchesWhole("2:xxx"), "the iterations that consume still count");
    expectTrue(counted->findFirst("ab 999999999999: cd").has_value(), "searches skip idle iterations too");
    for (const std::string_view source : {"(?:x?){1000000000000}", "(?:(?:x?){1000000}){1000000}", "(?:x?){1000000000000,}", "(?:x*y*){1000000000000}"}) {
        const auto pattern = Pattern::compile(source);
        expectTrue(pattern->matchesWhole("") && pattern->matchesWhole("xx") && !pattern->matchesWhole("xxz"), std::format("/{}/ on empty, matching and foreign text", source));
        expectTrue(pattern->matchWhole("xx").has_value() && pattern->findAll("xxzx").size() >= 2, std::format("/{}/ with captures and enumeration", source));
    }
    expectTrue(Pattern::compile("(?:){1000000000000}")->matchesWhole("") && Pattern::compile("(?:(?=a)){1000000000000}a")->matchesWhole("a"), "an empty group and an idle look-ahead");
    expectTrue(!Pattern::compile(R"((?<n>\d+):(?:\b){n})")->matchesWhole("999999999999:"), "an iteration that cannot even be empty still fails");
    const auto lastIterationWins = Pattern::compile(R"((?<n>\d+):(x?){n})")->matchWhole("999999999999:x");
    expectTrue(lastIterationWins.has_value() && lastIterationWins->groupSpan(2) == std::pair<std::size_t, std::size_t>{14, 14}, "the capture is the one of the last, empty iteration");
    const auto subroutine = Pattern::compile(R"((?<n>\d+):(?&w){n}(?<w>\w*))");
    expectTrue(subroutine->matchesWhole("999999999999:x"), "a body that calls a subroutine is skipped like any other");
    const std::string blocked = counted->explain("999999999999:z").toText();
    expectTrue(blocked.contains("blocked at position 13"), blocked);
    expectTrue(Pattern::compile(R"((?:x?){n}y)", "n == 10**15")->matchesWhole("xy"), "a count fixed by a condition");
}

ALGEX_TEST(Review, IdleIterationsAreSkippedWithoutChangingTheAnswer)
{
    using Span = std::pair<std::size_t, std::size_t>;
    const auto spanOf = [](std::string_view source, std::string_view text) {
        const auto found = Pattern::compile(source)->findFirst(text);
        return found ? std::optional<Span>{{found->start(), found->end()}} : std::nullopt;
    };
    expectTrue(spanOf("(?:x|(?=x)){2}y", "xy") == Span{0, 2}, "an empty iteration may precede one that consumes");
    expectTrue(spanOf("(?:x|(?=xx)){4}y", "xxy") == Span{0, 3}, "two empty iterations, then two that consume");
    expectTrue(spanOf("(?:|x|xxx){2}(?:$|(?=x$))", "xxxx") == Span{0, 3}, "priorities between empty and consuming branches");
    expectTrue(spanOf(R"((?:x??){3}x)", "xx") == Span{0, 1}, "lazy iterations stay empty when they can");
    expectTrue(spanOf("(?:a|b|(?=a)){1000000000}$", "abbb") == Span{0, 4}, "the consuming iterations come after the idle ones");
    expectTrue(spanOf("(?:|x){1000000000}y", "xxxy") == Span{0, 4}, "a lazy body under a huge count");
    expectTrue(spanOf(R"((?:x??){1000000000}y)", "zxxy") == Span{1, 4}, "a lazy quantifier under a huge count");
    expectTrue(!spanOf("^(?:a|b|(?=a)){1000000000}$", "abbbc").has_value(), "and the failure is still found");
    const auto captures = Pattern::compile(R"((?:(?=(x))|(?=(xy))|y?){1000000000}x(y))")->matchWhole("xy");
    expectTrue(captures.has_value() && captures->group(1) == "x" && !captures->group(2).has_value() && captures->group(3) == "y", "captures of the idle iterations");
    const auto backReference = Pattern::compile(R"((x?){3}\1)")->matchWhole("xx");
    expectTrue(backReference.has_value() && backReference->group(1) == "", "small counts run every iteration, as before");
    const auto emptied = Pattern::compile(R"((?:(?<c[]:str>x))*:(?:(?<-c>)|){1000000000000}$)")->matchWhole(repeated("x", 3'000) + ":");
    expectTrue(emptied.has_value() && emptied->textListVariable("c")->empty(), "iterations that pop first, then idle ones");
}

ALGEX_TEST(Review, EmptyIterationStormsStopOnTheBudget)
{
    const auto pushAndPop = Pattern::compile(R"((?<n>\d+):(?:(?<o[]:str>)(?<-o>)){n})");
    expectTrue(pushAndPop->matchesWhole("3000:", MatchLimits{.maximumBacktracks = 10}), "a few thousand empty iterations are not charged");
    bool stopped = false;
    try {
        (void)pushAndPop->matchesWhole("999999999999:", MatchLimits{.maximumBacktracks = 100'000});
    } catch (const MatchBudgetExceeded&) {
        stopped = true;
    }
    expectTrue(stopped, "iterations that keep changing something are charged to the budget when the loop owes over a million of them");
}

ALGEX_TEST(Review, ListsAreBoundedByTheText)
{
    const auto fields = Pattern::compile(R"((?<n>\d+):(?:(?<c[]:str>)){n})");
    const auto many = fields->matchWhole("65536:");
    expectTrue(many.has_value() && many->textListVariable("c")->size() == 65'536, "65,536 values always fit");
    expectTrue(!fields->matchesWhole("999999999999:"), "a list no text of this size could fill makes the path fail");
    const std::string report = fields->explain("999999999999:").toText();
    expectTrue(report.contains("the list c already holds 66368 values"), report);
    const auto counts = Pattern::compile(R"((?<n>\d+):(?:x{c[]}){n})");
    expectTrue(counts->matchesWhole("70:") && !counts->matchesWhole("999999999999:"), "counts appended to a list obey the same limit");
    const auto perByte = Pattern::compile(R"((?:(?<c[]:str>x)){70000})")->matchWhole(repeated("x", 70'000));
    expectTrue(perByte.has_value() && perByte->textListVariable("c")->size() == 70'000, "a longer text gives room for a longer list");
}

ALGEX_TEST(Review, AListHoldsEitherTextsOrCounts)
{
    expectTrue(compileErrorOf(R"((?<c[]:str>a)x{c[]})").contains("the list `c` holds texts"), compileErrorOf(R"((?<c[]:str>a)x{c[]})"));
    expectTrue(compileErrorOf(R"(x{c[]}(?<c[]>[a-z]))").contains("the list `c` holds texts"), "whatever the order");
    const auto integers = Pattern::compile(R"((?:(?<c[]>\d)x{c[]})*)");
    const auto mixed = integers->matchWhole("1xx2x");
    expectTrue(mixed.has_value() && *mixed->integerListVariable("c") == std::vector<BigInteger>{1, 2, 2, 1}, "numbers read and counts share a list of integers");
    expectTrue(Pattern::compile(R"((?:(?<c[]>\d)x{c[]})*y)")->findAll("1xx2x 3xxxy").size() == 1, "backtracking through a list of integers and counts");
}

ALGEX_TEST(Review, ConditionsThatFixAVariableAloneAreDeducedFromTheStart)
{
    const auto mandatory = Pattern::compile(R"(x(?{ n == 2 })(?:y?){n}z)");
    const auto optional = Pattern::compile(R"((?:x(?{ n == 2 }))?(?:y?){n}z)");
    for (const std::string_view text : {"xz", "xyz", "xyyz"}) {
        expectTrue(mandatory->matchesWhole(text) && optional->matchesWhole(text), std::format("{} matches whether the condition is on the mandatory path or not", text));
    }
    expectTrue(!mandatory->matchesWhole("xyyyz") && !optional->matchesWhole("xyyyz"), "three y exceed n == 2");
    const auto pinned = Pattern::compile("(?:x?){n}", "n == 3");
    expectTrue(pinned->matchesWhole("") && pinned->matchesWhole("xx") && pinned->matchesWhole("xxx") && !pinned->matchesWhole("xxxx"), "(?:x?){n} with n == 3 is (?:x?){3}");
    const auto alternative = Pattern::compile("(a{n}|b)", "n == 3")->matchWhole("b");
    expectTrue(alternative.has_value() && *alternative->variable("n") == BigInteger(3), "n is known even on the branch that does not measure it");
    expectTrue(Pattern::compile("a{n}", "2 * n == 6")->matchesWhole("aaa") && !Pattern::compile("a{n}", "2 * n == 6")->matchesWhole("aa"), "an equation with one unknown");
    const auto text = Pattern::compile(R"((?<w>\w*)-\k{w})", R"(w == "ab")");
    expectTrue(text->matchesWhole("ab-ab") && !text->matchesWhole("a-a"), "a text fixed by a condition");
    const auto contradiction = Pattern::compile("a{n}", "n == 3 and n == 4");
    expectTrue(!contradiction->containsMatch("aaaa"), "two conditions that cannot both hold");
    const std::string report = contradiction->explain("aaa").toText();
    expectTrue(report.contains("the condition `n == 4` is false") && report.contains("n = 3 (deduced from `n == 3`)"), report);
    const auto measured = Pattern::compile(R"((?:x?){n}y(?<m>\d))", "n == m");
    expectTrue(measured->matchesWhole("xxy2") && !measured->matchesWhole("xy2"), "a count still unknown when its loop runs counts the iterations that consume");
}

ALGEX_TEST(Review, TheAutomatonRulesOutWhatBacktrackingCannot)
{
    const auto ambiguous = Pattern::compile(R"((?<n>\d+):(y)?(?:(?:(?:x|y|(?=x))|(x)?x*)){n+1,})");
    expectTrue(ambiguous->matchesWhole("40:xy") && !ambiguous->matchesWhole("40:xy "), "an impossible whole match is refused without exhausting any budget");
    expectTrue(!ambiguous->matchWhole("40:xy ", MatchLimits{.maximumBacktracks = 100'000}).has_value(), "and without raising the budget error");
    const auto searched = Pattern::compile(R"((?<n>\d+):(?:(?:x|xx)+y){n}!)");
    expectTrue(!searched->containsMatch("7:" + repeated("x", 60), MatchLimits{.maximumBacktracks = 1'000'000}), "a search no text position can satisfy");
}
