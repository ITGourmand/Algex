#include "Algex/Algex.hpp"
#include "Algex/ExplanationText.hpp"
#include "Algex/WordExplainer.hpp"
#include "tools/ExplanationChecking.hpp"
#include "tools/PatternTesting.hpp"
#include "tools/RandomKernels.hpp"
#include "tools/RandomRules.hpp"

#include <algorithm>
#include <cstddef>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

// What explain says: the text for examples worked out by hand; then, on random rules, that a way to read a word can be
// checked against the equations of docs/engine.md by a program that trusts nothing else, and that a word stops where no
// word of the language goes on.

using namespace Algex;
using ExplanationChecking::asTheTranslationMakesThem;
using ExplanationChecking::expectRightExplanations;
using PatternTesting::compiled;
using PatternTesting::kernelOf;
using PatternTesting::repeated;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;
using RandomKernels::RandomKernelWriter;
using RandomRules::RandomRulesWriter;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

void expectExplanation(const TestedRules& rules, std::string_view word, const std::string& expected, std::source_location location = std::source_location::current())
{
    expectEqual(compiled(rules, location).explain(word), expected, location);
}

}

// ─── Words that are accepted ─────────────────────────────────────────────────

TEST_CASE(explanationGivesTheValuesOfTheVariables)
{
    expectExplanation({"a{n}b{m}a{p}", "p == n + m"}, "aabaaa",
        "accepted\n"
        "    the pattern \"aabaaa\" with n = 2, m = 1, p = 3\n");
    expectExplanation({{"ABC", "a{n}b{n}c{n}"}}, "", "accepted\n    ABC \"\" with n = 0\n");
    expectExplanation("[ab]*", "abba", "accepted\n    the pattern \"abba\"\n");
}

TEST_CASE(explanationShowsWhatEachRuleRead)
{
    expectExplanation({{"Report", "(<Line>|<Comment>)*"}, {"Line", R"(<Word>: <Bar>\n)"}, {"Comment", R"(#[^\n]*\n)"}, {"Word", R"(\w+)"}, {"Bar", R"(\[={n}-{m}\])", "n + m == 10"}},
        "# build status\ncpu: [=======---]\n",
        "accepted\n"
        "    Report \"# build status\\ncpu: [=======---]\\n\"\n"
        "      Comment \"# build status\\n\"\n"
        "      Line \"cpu: [=======---]\\n\"\n"
        "        Word \"cpu\"\n"
        "        Bar \"[=======---]\" with n = 7, m = 3\n");
}

// The kernel makes a rule of the star. The author of the pattern did not.
TEST_CASE(explanationLeavesOutTheRulesOfTheTranslation)
{
    expectExplanation({{"S", "(<A>*){n}b"}, {"A", "a"}}, "aab",
        "accepted\n"
        "    S \"aab\" with n = 1\n"
        "      A \"a\"\n"
        "      A \"a\"\n");
}

TEST_CASE(explanationLeavesOutTheRulesThatReadNothing)
{
    expectExplanation({{"S", R"(\(<S>\)<S>|())"}}, "(())()",
        "accepted\n"
        "    S \"(())()\"\n"
        "      S \"()\"\n"
        "      S \"()\"\n");
}

// The word says nothing of turns that take no character: the least numbers that the condition allows are given.
TEST_CASE(explanationFindsTheValuesThatTheWordDoesNotFix)
{
    expectExplanation({"(){q}a{n}", "n == 2*q"}, "aaaa", "accepted\n    the pattern \"aaaa\" with q = 2, n = 4\n");
    expectExplanation({"(a?){n}b{m}", "n >= m + 2"}, "abbb", "accepted\n    the pattern \"abbb\" with n = 5, m = 3\n");
    expectExplanation({"a{n}", "n % 3 == 1"}, "aaaa", "accepted\n    the pattern \"aaaa\" with n = 4\n");
}

// Nor does it say how two blocks of one letter share it. The ways to do it are not told one after the other.
TEST_CASE(explanationAsksTheSolverHowNeighbouringBlocksShareTheWord)
{
    const TestedRules fourBlocks{"a{n}a{m}a{p}a{q}", "n + m == p + q"};
    expectExplanation(fourBlocks, "aaaa", "accepted\n    the pattern \"aaaa\" with n = 0, m = 2, p = 0, q = 2\n");
    expectTrue(compiled(fourBlocks).explain(std::string(1000, 'a')).ends_with("\u2026\" with n = 0, m = 500, p = 0, q = 500\n"), "a thousand letters");
    expectExplanation(fourBlocks, "aaa",
        "refused at column 4: the word cannot end here\n"
        "    aaa\n"
        "       ^\n"
        "    the pattern read \"aaa\": n + m == p + q does not hold\n"
        "    the pattern expects `a`\n");
    expectExplanation({"a{n}a{m}", "n + m <= 3"}, "aaaa",
        "refused at column 4: `a` cannot come here\n"
        "    aaaa\n"
        "       ^\n"
        "    the pattern: n + m <= 3 cannot hold\n"
        "    the pattern expects the end of the word\n");
    expectExplanation({"a{n}a{m}b{n}", "n <= 3"}, "aabbb",
        "refused at column 5: `b` cannot come here\n"
        "    aabbb\n"
        "        ^\n"
        "    the pattern with n = 2, m = 0 expects the end of the word\n");
}

TEST_CASE(explanationOfALongWordShowsItsFirstRules)
{
    const std::string explanation = compiled({{"Lines", "<Line>*"}, {"Line", "a{n};"}}).explain(repeated("a;", 5000));
    expectTrue(explanation.starts_with("accepted\n    Lines \"a;a;a;") && explanation.ends_with("      Line \"a;\" with n = 1\n    \u2026 and 4901 more rules\n"), explanation.substr(0, 200));
    expectEqual(std::ranges::count(explanation, '\n'), std::ptrdiff_t{102});
    expectTrue(compiled({{"Lines", "<Line>*"}, {"Line", "a{n};"}}).explain(repeated("a;", 100)).ends_with("\n    \u2026 and 1 more rule\n"), "one rule is left");
}

// ─── Words that are refused ──────────────────────────────────────────────────

TEST_CASE(explanationTellsWhichConditionDoesNotHold)
{
    expectExplanation({"a{n}b{m}a{p}", "p == n + m"}, "aabaa",
        "refused at column 6: the word cannot end here\n"
        "    aabaa\n"
        "         ^\n"
        "    the pattern read \"aabaa\" with n = 2, m = 1, p = 2: p == n + m does not hold\n"
        "    the pattern with n = 2, m = 1 expects `a`\n");
    expectExplanation({{"Line", R"(<Word>: <Bar>\n)"}, {"Word", R"(\w+)"}, {"Bar", R"(\[={n}-{m}\])", "n + m == 10"}}, "ram: [=====----]\n",
        "refused at line 1, column 17: `\\n` cannot come here\n"
        "    ram: [=====----]\n"
        "                    ^\n"
        "    Bar from column 6 read \"[=====----]\" with n = 5, m = 4: n + m == 10 does not hold\n");
}

// The rule that would come next is not even called as long as the condition fails.
TEST_CASE(explanationTellsWhichConditionKeepsTheNextRuleFromComing)
{
    expectExplanation({{"Text", "<Block><End>"}, {"Block", "a{n}b{m}", "n == m"}, {"End", "c"}}, "aabc",
        "refused at column 4: `c` cannot come here\n"
        "    aabc\n"
        "       ^\n"
        "    Block read \"aab\" with n = 2, m = 1: n == m does not hold\n"
        "    Block with n = 2 expects `b`\n");
}

// Without its condition the item could be the empty word, and the list could have any number of them.
TEST_CASE(explanationTellsWhichConditionKeepsARuleFromBeingEmpty)
{
    expectExplanation({{"List", "<Item>{n}b{n}"}, {"Item", "a{m}", "m >= 1"}}, "b",
        "refused at column 1: `b` cannot come here\n"
        "    b\n"
        "    ^\n"
        "    Item read \"\" with m = 0: m >= 1 does not hold\n"
        "    Item expects `a`\n"
        "    List with n = 0 expects the end of the word\n");
}

TEST_CASE(explanationStopsAsSoonAsAConditionCannotHold)
{
    expectExplanation({R"(\[={n}-{m}\])", "n + m == 3"}, "[=====]",
        "refused at column 5: `=` cannot come here\n"
        "    [=====]\n"
        "        ^\n"
        "    the pattern with n >= 4: n + m == 3 cannot hold\n"
        "    the pattern with n = 3, m = 0 expects `]`\n");
    expectExplanation("a{n}b{n+1}", "aabbbb",
        "refused at column 6: `b` cannot come here\n"
        "    aabbbb\n"
        "         ^\n"
        "    the pattern with n = 2: one of its computed counts cannot hold\n"
        "    the pattern with n = 2 expects the end of the word\n");
}

// No word goes through this rule, and the reader leaves it out. The explanation goes through it to say why.
TEST_CASE(explanationTellsOfAConditionThatNeverHolds)
{
    expectExplanation({{"S", "<A>|b"}, {"A", "ac*d", "1 > 2"}}, "acd",
        "refused at column 4: the word cannot end here\n"
        "    acd\n"
        "       ^\n"
        "    A read \"acd\": 1 > 2 does not hold\n");
}

TEST_CASE(explanationTellsWhatWasExpected)
{
    expectExplanation({{"ABC", "a{n}b{n}c{n}"}}, "aabbbcc",
        "refused at column 5: `b` cannot come here\n"
        "    aabbbcc\n"
        "        ^\n"
        "    ABC with n = 2 expects `c`\n");
    expectExplanation({{"S", R"(\(<S>\)<S>|())"}}, "(()",
        "refused at column 4: the word cannot end here\n"
        "    (()\n"
        "       ^\n"
        "    S from column 4 expects `(`\n"
        "    S expects `)`\n");
    expectExplanation("x{2,5}", "xxxxxx",
        "refused at column 6: `x` cannot come here\n"
        "    xxxxxx\n"
        "         ^\n"
        "    the pattern expects the end of the word\n");
    expectExplanation(R"([a-z]+@[a-z]+)", "bob.dylan@x",
        "refused at column 4: `.` cannot come here\n"
        "    bob.dylan@x\n"
        "       ^\n"
        "    the pattern expects `@` or `[a-z]`\n");
}

TEST_CASE(explanationNamesCharactersAsAnExpressionDoes)
{
    expectExplanation(R"(#[^\n]*\n)", "# a",
        "refused at column 4: the word cannot end here\n"
        "    # a\n"
        "       ^\n"
        "    the pattern expects `\\n` or `[^\\n]`\n");
    expectExplanation(R"(\w+(\.\d+)?)", "a",  "accepted\n    the pattern \"a\"\n");
    expectExplanation(R"(\w+(\.\d+)?)", "a-", "refused at column 2: `-` cannot come here\n    a-\n     ^\n    the pattern expects `.`, `\\w` or the end of the word\n");
    expectExplanation(R"(\.|.x)", "", "refused at column 1: the word cannot end here\n    \n    ^\n    the pattern expects `.` or any character\n");
    expectExplanation("alpha|beta|gamma|delta|epsilon", "x", "refused at column 1: `x` cannot come here\n    x\n    ^\n    the pattern expects `[abdeg]`\n");
}

TEST_CASE(explanationTellsFirstOfTheRuleThatBeganLast)
{
    expectExplanation({{"Sum", R"(<Product>(\+<Product>)*)"}, {"Product", R"(<Number>(\*<Number>)*)"}, {"Number", R"(\d+)"}}, "1*2+34)",
        "refused at column 7: `)` cannot come here\n"
        "    1*2+34)\n"
        "          ^\n"
        "    Number from column 5 expects `\\d`\n"
        "    Product from column 5 expects `*`\n"
        "    Sum expects `+` or the end of the word\n");
}

// The kernel calls a rule for each turn of these loops, and its condition is their bounds. What this rule expects is told of
// the one that was written.
TEST_CASE(explanationTellsOfTheWrittenRuleWhatItsLoopsExpect)
{
    expectExplanation({{"S", "(x{2,5000}){n}"}}, "x;", "refused at column 2: `;` cannot come here\n    x;\n     ^\n    S expects `x`\n");
    expectExplanation({{"S", "(x{2,5000}){n}"}}, "xx;", "refused at column 3: `;` cannot come here\n    xx;\n      ^\n    S expects `x` or the end of the word\n");
    expectExplanation({{"S", "((<A>b?){2,3000}){n};"}, {"A", "a"}}, "a;", "refused at column 2: `;` cannot come here\n    a;\n     ^\n    A from column 2 expects `a`\n    S expects `b`\n");
}

// Seven rules that all began with the word: the ones inside come first.
TEST_CASE(explanationTellsOfAFewRulesOnly)
{
    expectExplanation({{"A", R"(<B>(\+<B>)*)"}, {"B", "<C>(-<C>)*"}, {"C", R"(<D>(\*<D>)*)"}, {"D", "<E>(/<E>)*"}, {"E", "<F>(%<F>)*"}, {"F", R"(<G>(\^<G>)*)"}, {"G", R"(\d+)"}}, "1)",
        "refused at column 2: `)` cannot come here\n"
        "    1)\n"
        "     ^\n"
        "    G expects `\\d`\n"
        "    F expects `^`\n"
        "    E expects `%`\n"
        "    D expects `/`\n"
        "    C expects `*`\n"
        "    \u2026 and 2 more rules\n");
}

TEST_CASE(explanationSaysWhereInTheText)
{
    expectExplanation({{"Pair", "<Name>=\n<Name>;"}, {"Name", "[a-z]+"}}, "\u00E9", "refused at column 1: `\u00E9` cannot come here\n    \u00E9\n    ^\n    Name expects `[a-z]`\n");
    expectExplanation({{"Pair", R"(<Name>=\(\n<Name>\n\))"}, {"Name", "[a-z]+"}}, "ab=(\ncd!",
        "refused at line 2, column 3: `!` cannot come here\n"
        "    cd!\n"
        "      ^\n"
        "    Name from column 1 expects `[a-z]`\n"
        "    Pair expects `\\n`\n");
    expectExplanation("a*", "aa\xFF" "a", "refused at column 3: the text is not valid UTF-8 here\n    aa\uFFFDa\n      ^\n");
}

// The answer and the place come from the reader, which takes a word of any length.
TEST_CASE(explanationOfAWordThatTakesTooManyReadingsIsCutShort)
{
    const KernelPattern kernel = kernelOf({"a{n}b{m}a{p}", "p == n + m"});
    const auto explanationInFewReadings = [&](const std::u32string& word) { return explanationOf(word, kernel, kernel.startRule, {.mostReadings = 1000}); };
    const std::u32string word = std::u32string(500, U'a') + std::u32string(500, U'b') + std::u32string(1000, U'a');
    const Explanation accepted = explanationInFewReadings(word);
    expectTrue(accepted.isCutShort && accepted.isAccepted && accepted.way.empty(), "the answer and nothing else");
    const Explanation refused = explanationInFewReadings(word + U"c");
    expectTrue(refused.isCutShort && !refused.isAccepted && refused.stopsAt == 2000 && refused.expected.empty(), "the place and nothing else");
    expectTrue(!explanationInFewReadings(U"aabaaa").isCutShort, "a short word needs no more");

    const std::vector<RuleSource> onlyRule{{.name = "", .expression = "a{n}b{m}a{p}", .condition = "p == n + m"}};
    expectEqual(describe(accepted, encodeUtf8(word), kernel, onlyRule), "accepted\n    the word is too long, or can be read in too many ways, for more to be said\n");
    expectTrue(describe(refused, encodeUtf8(word + U"c"), kernel, onlyRule).ends_with("^\n    the word is too long, or can be read in too many ways, for more to be said\n"), "the place is shown");
}

// The readings are few, and each end of the rule sends all of them on.
TEST_CASE(explanationOfAWordThatIsReadInTooManyWaysIsCutShort)
{
    const KernelPattern kernel = kernelOf({{"S", "<S><S>|a"}});
    const auto explanationInFewSteps = [&](std::size_t letters) { return explanationOf(std::u32string(letters, U'a'), kernel, kernel.startRule, {.mostReadingsSentOn = 10'000}); };
    expectTrue(explanationInFewSteps(100).isCutShort && explanationInFewSteps(100).isAccepted, "a hundred letters are cut in some two hundred thousand ways");
    expectTrue(!explanationInFewSteps(10).isCutShort && explanationInFewSteps(10).way.size() == 19, "ten letters, and the nine rules that put them together");
}

// The condition is beyond the solver as long as m is not known.
TEST_CASE(explanationDoesWithoutTheAnswersThatAreBeyondTheSolver)
{
    const TestedRules rules{"a{n}b{m}", "n % 6 == m % 7 + 5 or n % 5 == m % 4 + 4 or n % 9 == m % 8 + 8"};
    expectExplanation(rules, "aaaaabbbbbbb", "accepted\n    the pattern \"aaaaabbbbbbb\" with n = 5, m = 7\n");
    expectTrue(compiled(rules).explain("aaaaab").contains("read \"aaaaab\" with n = 5, m = 1: n % 6 == m % 7 + 5 or"), "a condition that does not hold");
    expectTrue(compiled(rules).explain("aab").contains("with n = 2, m >= 1: n % 6 == m % 7 + 5 or"), "a condition that a calculation tells cannot hold, whatever m is");
    expectExplanation({"a{n}(){q}", "q % 97 == 5 and q % 89 == 7 and q % 83 == 11"}, "aaa", "accepted\n    the pattern \"aaa\" with n = 3\n");
}

// ─── Against the equations ───────────────────────────────────────────────────

TEST_CASE(explanationsAreRightOnRandomRules)
{
    constexpr std::size_t maximumLength = 4;
    RepeatableRandom random(30122026);
    RandomRulesWriter writer(random);
    for (int trial = 0; trial < 300; ++trial) {
        const TestedRules rules = writer.writeRules();
        if (PatternTesting::compile(rules)) {
            expectRightExplanations(kernelOf(rules), maximumLength, static_cast<Integer>(maximumLength));
        }
    }
}

TEST_CASE(explanationsAreRightOnRandomKernels)
{
    constexpr std::size_t maximumLength = 4;
    RepeatableRandom random(31122026);
    RandomKernelWriter writer(random, static_cast<Integer>(maximumLength));
    for (int trial = 0; trial < 300; ++trial) {
        expectRightExplanations(asTheTranslationMakesThem(writer.writeKernel()), maximumLength, static_cast<Integer>(maximumLength));
    }
}
