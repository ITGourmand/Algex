#include "Algex/Algex.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"
#include "tools/RandomKernels.hpp"
#include "tools/RandomRules.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <ranges>
#include <set>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::kernelOf;
using PatternTesting::patternOf;
using PatternTesting::repeated;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;
using RandomKernels::RandomKernelWriter;
using RandomRules::RandomRulesWriter;
using ReferenceRecognizer::wordBelongsToRule;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

using Examples = std::vector<std::string>;

std::string listed(const Examples& examples)
{
    std::string text;
    for (const std::string& example : examples) {
        text += std::format(" \"{}\"", example);
    }
    return text;
}

Examples sorted(Examples examples)
{
    std::ranges::sort(examples);
    return examples;
}

void expectFirstExamples(const TestedRules& rules, const Examples& expected, std::source_location location = std::source_location::current())
{
    const Examples examples = compiled(rules, location).generate(expected.size());
    expectTrue(examples == expected, std::format("the first examples are{}", listed(examples)), location);
}

// The pattern has these words and no other: more are asked, the first ones and then at random.
void expectEveryWord(const TestedRules& rules, const Examples& expected, std::source_location location = std::source_location::current())
{
    const Pattern pattern = compiled(rules, location);
    const Examples examples = pattern.generate(expected.size() + 10);
    expectTrue(examples == expected, std::format("the words of the pattern are{}", listed(examples)), location);
    const Examples drawn = sorted(pattern.generate(expected.size() + 10, 1));
    expectTrue(drawn == sorted(expected), std::format("the words that are drawn are{}", listed(drawn)), location);
}

// As many examples as asked, all different, all accepted, the same ones when they are asked again.
Examples expectGoodDraws(const Pattern& pattern, std::size_t exampleCount, std::uint64_t seed, std::source_location location = std::source_location::current())
{
    const Examples examples = pattern.generate(exampleCount, seed);
    expectEqual(examples.size(), exampleCount, location);
    expectEqual(std::set(examples.begin(), examples.end()).size(), exampleCount, location);
    for (const std::string& example : examples) {
        expectTrue(pattern.accepts(example), std::format("\"{}\" was drawn and should be accepted by\n{}", example, pattern.show()), location);
    }
    expectTrue(pattern.generate(exampleCount, seed) == examples, "one seed gives one list", location);
    return examples;
}

// A list of values, each one with a name: strings, numbers, and lists and records of values.
Rules recordsAndLists()
{
    const Rule string("String", "'[a-z ]*'");
    const Rule number("Number", "-?[0-9]+");
    Rules value("Value", "<String>|<Number>|<List>|<Record>|none", string, number);
    const Rules list("List", R"(\[(<Value>(, <Value>)*)?\])", value);
    const Rules record("Record", R"(\{(<String>: <Value>(, <String>: <Value>)*)?\})", string, value);
    value.add(list, record);
    return value;
}

// The report of the README.
Rules report()
{
    const Rule word("Word", R"(\w+)");
    const Rule comment("Comment", R"(#[^\n]*\n)");
    const Rule bar("Bar", R"(\[={n}-{m}\])", "n + m == 10");
    const Rules line("Line", R"(<Word>: <Bar>\n)", word, bar);
    return Rules("Report", "(<Line>|<Comment>)*", line, comment);
}

}

// ─── The first examples ──────────────────────────────────────────────────────

TEST_CASE(firstExamplesGoFromTheShortestToTheLongest)
{
    expectFirstExamples({"a{n}b{m}a{p}", "p == n + m"}, {"", "aa", "ba", "aaaa", "abaa", "bbaa", "aaaaaa", "aabaaa", "abbaaa", "bbbaaa"});
    expectFirstExamples("(a|b)*", {"", "a", "b", "aa", "ab", "ba", "bb", "aaa"});
    expectFirstExamples({{"S", R"(\(<S>\)<S>|())"}}, {"", "()", "(())", "()()", "((()))", "(()())", "(())()", "()(())", "()()()"});
    expectFirstExamples({{"Lines", "<Line>*"}, {"Line", "a{n}b{n};"}}, {"", ";", ";;", "ab;", ";;;", "ab;;", ";ab;", ";;;;"});
    expectFirstExamples(R"(\d{4}-\d{2})", {"0000-00", "0000-01", "0000-02"});
    expectFirstExamples({"a{n}", "n % 7 == 3"}, {"aaa", "aaaaaaaaaa", "aaaaaaaaaaaaaaaaa"});
    expectFirstExamples("(a|aa|aaa)*", {"", "a", "aa", "aaa"});
}

TEST_CASE(firstExamplesTakeTheCharactersThatAreEasyToReadFirst)
{
    expectFirstExamples(R"([^\n]+)", {"a", "b", "c"});
    expectFirstExamples("[x-zA0!~ ]", {"x", "y", "z", "A", "0", "!", "~", " "});
    expectFirstExamples("[\u00E9\\n\\u{A0}\u20AC-]", {"-", "\u00E9", "\u20AC", "\n", "\u00A0"});
}

TEST_CASE(firstExamplesOfTheReportOfTheReadme)
{
    const Pattern pattern = patternOf(Pattern::compile(report()));
    expectTrue(pattern.generate(4) == Examples{"", "#\n", "#a\n", "#b\n"}, "the shortest reports hold no line");
    const Rule word("Word", R"(\w+)");
    const Rule bar("Bar", R"(\[={n}-{m}\])", "n + m == 10");
    expectTrue(patternOf(Pattern::compile(Rules("Line", R"(<Word>: <Bar>)", word, bar))).generate(3) == Examples{"a: [----------]", "a: [=---------]", "a: [==--------]"}, "and the shortest lines have one letter");
}

TEST_CASE(firstExamplesFollowConditionsFarFromTheShortestCounts)
{
    expectFirstExamples({"a{n}b{m}a{p}", "p == n + m and n > 60"}, {repeated("a", 122), repeated("a", 124), repeated("a", 61) + "b" + repeated("a", 62)});
    const Examples four = compiled({"a{n}a{m}a{p}a{q}", "n + m == p + q and n > 10 and m > n and p > m and q > 0"}).generate(2);
    expectTrue(four == Examples{repeated("a", 46), repeated("a", 48)}, std::format("eleven and twelve against thirteen and ten:{}", listed(four)));
    expectFirstExamples("k{300}[lm]", {repeated("k", 300) + "l", repeated("k", 300) + "m"});
}

TEST_CASE(examplesOfNoneAreNone)
{
    expectTrue(compiled("a*").generate(0).empty() && compiled("a*").generate(0, 7).empty(), "none is asked");
}

// ─── Patterns with few words ─────────────────────────────────────────────────

TEST_CASE(examplesAreEveryWordOfAPatternThatHasFewer)
{
    expectEveryWord("abc|abd", {"abc", "abd"});
    expectEveryWord("x?y?z?", {"", "x", "y", "z", "xy", "xz", "yz", "xyz"});
    expectEveryWord("[ab]{1,2}", {"a", "b", "aa", "ab", "ba", "bb"});
    expectEveryWord("()", {""});
    expectEveryWord("a{0}b", {"b"});
    expectEveryWord({R"(\[={n}-{m}\])", "n + m == 3"}, {"[---]", "[=--]", "[==-]", "[===]"});
    expectEveryWord({"a{n}b{n}", "n <= 2"}, {"", "ab", "aabb"});
    expectEveryWord({"(a?){n}b{n}", "n <= 1"}, {"", "b", "ab"});
    expectEveryWord({{"S", "<S>|a"}}, {"a"});
    expectEveryWord({{"A", "<B><B>"}, {"B", "a|b"}}, {"aa", "ab", "ba", "bb"});
}

TEST_CASE(examplesOfAPatternWithoutWordAreNone)
{
    expectEveryWord("[]", {});
    expectEveryWord("a[]|[]b", {});
    expectEveryWord({"a{n}", "n < 0"}, {});
    expectEveryWord({{"S", "a<S>"}}, {});
    expectEveryWord({{"S", "x*<S>y"}}, {});
}

// The rule Many has words without end, and no word of these patterns goes through it.
TEST_CASE(examplesStopAlthoughARuleThatNoWordUsesHasMore)
{
    expectEveryWord({{"A", "a|<Many>[]"}, {"Many", "b*"}}, {"a"});
    expectEveryWord({{"A", "a|<None><Many>"}, {"None", "x<None>"}, {"Many", "b*"}}, {"a"});
    expectEveryWord({{"A", "a<Many>{0}"}, {"Many", "b*"}}, {"a"});
    expectEveryWord({{"A", "a<Many>{n}", "n < 1"}, {"Many", "b*"}}, {"a"});
}

// ─── Examples drawn at random ────────────────────────────────────────────────

TEST_CASE(randomExamplesAreAcceptedAndDifferent)
{
    for (const std::uint64_t seed : {1ULL, 2ULL, 18446744073709551615ULL}) {
        expectGoodDraws(compiled(R"(\w+@\w+\.com)"), 40, seed);
        expectGoodDraws(compiled({"a{n}b{m}a{p}", "p == n + m"}), 40, seed);
        expectGoodDraws(compiled({"a{n}b{m}c{p}", "n < m and (p % 3 == 1 or p == 2*n)"}), 40, seed);
        expectGoodDraws(compiled("a{n}(b?){n}"), 40, seed);
        expectGoodDraws(compiled({{"S", R"(\(<S>\)<S>|())"}}), 40, seed);
        expectGoodDraws(compiled({{"E", R"(<E>\+<T>|<T>)"}, {"T", R"(<T>\*<F>|<F>)"}, {"F", R"(\(<E>\)|[0-9]+)"}}), 40, seed);
        expectGoodDraws(patternOf(Pattern::compile(recordsAndLists())), 40, seed);
        expectGoodDraws(patternOf(Pattern::compile(report())), 40, seed);
    }
    expectTrue(compiled(R"(\w+)").generate(10, 1) != compiled(R"(\w+)").generate(10, 2), "two seeds give two lists");
}

TEST_CASE(randomExamplesTakeTheCharactersThatAreEasyToRead)
{
    const auto drawnFrom = [](std::string_view characterSet) {
        std::set<char32_t> characters;
        for (const std::string& example : expectGoodDraws(compiled(std::format("{}{{8}}", characterSet)), 60, 4)) {
            const std::u32string word = *decodeUtf8(example);
            characters.insert(word.begin(), word.end());
        }
        return characters;
    };
    const auto isVisibleInAscii = [](char32_t character) { return character >= U' ' && character <= U'~'; };
    for (const std::string_view writtenByWhatItLeavesOut : {".", R"([^\n"])", "[^a-z]", R"(\D)", R"(\W)", R"(\S)"}) {
        expectTrue(std::ranges::all_of(drawnFrom(writtenByWhatItLeavesOut), isVisibleInAscii), std::string(writtenByWhatItLeavesOut) + " has visible characters in ASCII: they are enough");
    }
    expectTrue(drawnFrom("[a-c\u00E8\u00E9]") == std::set{U'a', U'b', U'c', U'\u00E8', U'\u00E9'}, "a set that is written character by character gives them all");
    expectTrue(std::ranges::none_of(drawnFrom(R"([^\0-~])"), isVisibleInAscii), "a set that has none in ASCII gives others");
}

TEST_CASE(randomExamplesAreCompletedWhenThePatternHasFewWords)
{
    const Pattern digits = compiled("[0-9]");
    expectTrue(sorted(expectGoodDraws(digits, 10, 5)) == digits.generate(10), "the ten digits, in some order");
    expectGoodDraws(compiled("(a|b|c){3}"), 27, 5);
    expectGoodDraws(compiled("a*"), 60, 5);
    expectGoodDraws(compiled({"a{n}", "n % 50 == 1"}), 4, 5);
}

// A line of the report has sixteen characters at least, and a comment two.
TEST_CASE(randomExamplesGiveAChanceToEachBranchWhateverItsLength)
{
    const Examples reports = expectGoodDraws(patternOf(Pattern::compile(report())), 30, 3);
    const auto reportsThatHold = [&](std::string_view text) { return std::ranges::count_if(reports, [&](const std::string& example) { return example.contains(text); }); };
    expectTrue(reportsThatHold(": [") > 10 && reportsThatHold("#") > 10, std::format("{} reports of 30 hold a line, {} a comment", reportsThatHold(": ["), reportsThatHold("#")));

    const Examples bars = compiled({R"(\[={n}-{m}\])", "n + m == 100"}).generate(20, 3);
    const auto [emptiest, fullest] = std::ranges::minmax(bars | std::views::transform([](const std::string& bar) { return std::ranges::count(bar, '='); }));
    expectTrue(emptiest < 25 && fullest > 75, std::format("a count that has a largest value takes any value below it: from {} to {}", emptiest, fullest));
}

// Whether a rule makes three calls or a thousand, some words are simple and others are not.
TEST_CASE(randomExamplesHaveEverySizeWhereRulesCallThemselves)
{
    struct Grammar {
        TestedRules rules;
        std::size_t fewCharacters;
        std::size_t manyCharacters;
    };
    const Grammar grammars[] = {
        {{{"S", "<S><S><S>|x"}}, 3, 200},
        {{{"Group", R"(\[<Group>*\])"}}, 4, 100},
        {{{"T", R"(\(<T>{10}\)|a)"}}, 12, 300},
        {{{"E", R"(<E>\+<E>|\(<E>\)|<E>-<E>|<E>/<E>|-<E>|[0-9])"}}, 3, 100},
        {{{"Brackets", R"((\(<Brackets>\)|\[<Brackets>\]){n})", "n > 4 or n == 0"}}, 14, 400},
        {{{"Crowd", R"((\(<Crowd>\)){n})", "n == 0 or n > 1000"}}, 2008, 60'000},
    };
    for (const auto& [rules, fewCharacters, manyCharacters] : grammars) {
        const Examples examples = expectGoodDraws(compiled(rules), 20, 9);
        const auto [smallest, largest] = std::ranges::minmax(examples | std::views::transform(&std::string::size) | std::views::filter([](std::size_t size) { return size > 1; }));
        expectTrue(smallest <= fewCharacters && largest >= 2 * fewCharacters && largest <= manyCharacters, std::format("from {} to {} characters", smallest, largest));
    }
}

TEST_CASE(randomExamplesPassOverTheNumbersThatTheConditionLeavesOut)
{
    const auto sizesDrawnUnder = [](const std::string& condition, std::size_t exampleCount) {
        std::set<std::size_t> sizes;
        for (const std::string& example : expectGoodDraws(compiled({"[ab]{n}", condition}), exampleCount, 1)) {
            sizes.insert(example.size());
        }
        return sizes;
    };
    using Sizes = std::set<std::size_t>;
    expectTrue(sizesDrawnUnder("n == 0 or n > 4", 60) == Sizes{0, 5, 6, 7, 8, 9, 10, 11, 12}, "the fewest and the next eight");
    expectTrue(sizesDrawnUnder("n % 100 == 3", 60) == Sizes{3, 103, 203, 303, 403, 503, 603, 703, 803}, "the same when there is a gap after each");
    expectTrue(sizesDrawnUnder("n == 0 or (n > 4 and n < 20)", 200) == Sizes{0, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19}, "all of them when they are few");
    expectTrue(*sizesDrawnUnder("n == 5 or n > 100000", 5).rbegin() > 100'000, "however many numbers are left out");
    expectTrue(sizesDrawnUnder("n == 0 or n > 10000000", 1) == Sizes{0}, "unless the word would be too long to be an example");
}

// Each rule calls none, or five at least.
TEST_CASE(randomExamplesOfTwoSeedsDifferWhereAConditionLeavesNumbersOut)
{
    const Pattern brackets = compiled({{"Brackets", R"((\(<Brackets>\)|\[<Brackets>\]){n})", "n > 4 or n == 0"}});
    std::set<Examples> lists{brackets.generate(8)};
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        const bool isAnotherList = lists.insert(expectGoodDraws(brackets, 8, seed)).second;
        expectTrue(isAnotherList, std::format("the seed {} gives neither the first words nor those of another seed", seed));
    }
}

// There is one word of each length, and the short ones are soon known.
TEST_CASE(randomExamplesAreLongerWhenTheShortOnesAreKnown)
{
    const Pattern pattern = compiled("(ab)*");
    std::set<Examples> differentLists;
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        differentLists.insert(sorted(expectGoodDraws(pattern, 8, seed)));
    }
    expectTrue(differentLists.size() > 10, std::format("twenty seeds give {} lists", differentLists.size()));
}

// The draws rest on a generator that the C++ standard fixes to the last bit, and on nothing that it leaves open.
TEST_CASE(randomExamplesAreTheSameOnEverySystem)
{
    const Examples words = compiled(R"(\w+)").generate(4, 1);
    expectTrue(words == Examples{"Zs2jQu", "x", "VYxM4", "X"}, listed(words));
    const Examples sums = compiled({"a{n}b{m}a{p}", "p == n + m"}).generate(3, 42);
    expectTrue(sums == Examples{"aaabbbbbaaaaaaaa", "aaaabbaaaaaa", "aaaaaaabbbbaaaaaaaaaaa"}, listed(sums));
    const Examples brackets = compiled({{"Brackets", R"((\(<Brackets>\)|\[<Brackets>\]){n})", "n > 4 or n == 0"}}).generate(3, 1);
    expectTrue(brackets == Examples{"(()()[][]())[][]()[]()", "", "[][][][][]"}, listed(brackets));
}

// ─── Words that are far away ─────────────────────────────────────────────────

TEST_CASE(examplesThatAreTooLongToBeListedAreDrawn)
{
    constexpr std::size_t fewSteps = 1'000'000;
    const KernelPattern kernel = kernelOf({"a{n}b", "n == 5 or n == 100000"});
    expectTrue(firstWordsOfRule(kernel, kernel.startRule, 1, fewSteps) == std::vector{std::u32string(U"aaaaab")}, "the first word is short");
    std::string refusal;
    try {
        static_cast<void>(firstWordsOfRule(kernel, kernel.startRule, 2, fewSteps));
    } catch (const WordsOutOfReach& outOfReach) {
        refusal = outOfReach.what();
    }
    expectTrue(refusal.contains("finding the next word takes too many steps") && refusal.ends_with("were found, 1 in all"), refusal);
    expectTrue(compiled({"a{n}b", "n == 100000"}).generate(1, 1) == Examples{repeated("a", 100000) + "b"}, "a draw does not go through the shorter words");
}

TEST_CASE(examplesThatNoOneCanWriteEndTheSearch)
{
    TestedRules doubling{std::vector<PatternTesting::TestedRule>{}};
    for (int rule = 0; rule < 40; ++rule) {
        doubling.rules.emplace_back(std::format("R{}", rule), std::format("<R{0}><R{0}>", rule + 1));
    }
    doubling.rules.emplace_back("R40", "x");
    const KernelPattern kernel = kernelOf(doubling);
    constexpr std::size_t fewSteps = 1'000'000;
    bool isOutOfReach = false;
    try {
        static_cast<void>(firstWordsOfRule(kernel, kernel.startRule, 1, fewSteps));
    } catch (const WordsOutOfReach&) {
        isOutOfReach = true;
    }
    expectTrue(isOutOfReach, "the only word has a million times a million letters");
    expectTrue(firstWordsOfRule(kernel, 35, 1, fewSteps) == std::vector{std::u32string(32, U'x')}, "a rule five steps from the end has one of thirty-two");
}

TEST_CASE(examplesUnderAConditionThatIsHardForTheSolver)
{
    const Pattern pattern = compiled({"(a?){n}(b?){m}", "n % 2 != m % 3 and n % 4 != m % 5 and n % 6 != m % 7"});
    expectTrue(pattern.generate(4) == Examples{"", "a", "b", "aa"}, listed(pattern.generate(4)));
    expectGoodDraws(pattern, 4, 1);
}

// ─── Against the equations applied directly ──────────────────────────────────

namespace {

// The rule has these words up to some length, and whatever it is asked beyond is longer and accepted.
void expectTheWordsOfTheEquations(const KernelPattern& kernel, RuleIndex rule, const LanguageEnumeration::Language& language, std::size_t maximumLength)
{
    constexpr std::size_t moreWords = 3;
    constexpr std::size_t fewSteps = 5'000'000;
    std::vector<std::u32string> expected(language.begin(), language.end());
    std::ranges::stable_sort(expected, {}, &std::u32string::size);
    const std::vector<std::u32string> words = firstWordsOfRule(kernel, rule, expected.size() + moreWords, fewSteps);
    const auto said = [&] { return std::format("the words of rule {} of\n{}", kernel.rules[rule].name, describeKernelPattern(kernel)); };
    expectTrue(words.size() >= expected.size() && std::ranges::equal(expected, words | std::views::take(expected.size())), said());
    const auto isAWordOfTheRule = [&](const std::u32string& word) {
        constexpr std::size_t shortEnoughForTheRecognizer = 40;
        return word.size() > shortEnoughForTheRecognizer || wordBelongsToRule(kernel, rule, word);
    };
    for (const std::u32string& word : words | std::views::drop(expected.size())) {
        expectTrue(word.size() > maximumLength && isAWordOfTheRule(word), said());
    }
    const std::vector<std::u32string> drawn = randomWordsOfRule(kernel, rule, moreWords, 1 + rule);
    expectTrue(drawn.size() == std::min(moreWords, words.size()) && std::ranges::all_of(drawn, isAWordOfTheRule), said());
}

}

TEST_CASE(examplesAreTheWordsOfTheEquationsOnRandomRules)
{
    constexpr std::size_t maximumLength = 4;
    RepeatableRandom random(22122026);
    RandomRulesWriter writer(random);
    for (int trial = 0; trial < 200; ++trial) {
        const TestedRules rules = writer.writeRules();
        if (!PatternTesting::compile(rules)) {
            continue;
        }
        const KernelPattern kernel = kernelOf(rules);
        const LanguageEnumeration::EquationsAppliedDirectly equations(kernel, U"ab", maximumLength, static_cast<Integer>(maximumLength));
        for (RuleIndex rule = 0; rule < kernel.rules.size(); ++rule) {
            expectTheWordsOfTheEquations(kernel, rule, equations.languageOf(rule), maximumLength);
        }
    }
}

// These kernels hold what the notation rarely writes. In a few of them a variable counts letters and also something that
// matches no word: it can only be zero, which the search does not see, and it goes on until it has to give up.
TEST_CASE(examplesAreTheWordsOfTheEquationsOnRandomKernels)
{
    constexpr std::size_t maximumLength = 4;
    RepeatableRandom random(23122026);
    RandomKernelWriter writer(random, static_cast<Integer>(maximumLength));
    int outOfReachCount = 0;
    constexpr int trialCount = 300;
    for (int trial = 0; trial < trialCount; ++trial) {
        const KernelPattern kernel = writer.writeKernel();
        const LanguageEnumeration::EquationsAppliedDirectly equations(kernel, U"a", maximumLength, static_cast<Integer>(maximumLength));
        for (RuleIndex rule = 0; rule < kernel.rules.size(); ++rule) {
            try {
                expectTheWordsOfTheEquations(kernel, rule, equations.languageOf(rule), maximumLength);
            } catch (const WordsOutOfReach&) {
                ++outOfReachCount;
            }
        }
    }
    expectTrue(outOfReachCount <= trialCount / 50, std::format("{} rules of {} kernels are out of reach", outOfReachCount, trialCount));
}
