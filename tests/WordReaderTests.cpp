#include "Algex/Algex.hpp"
#include "tools/PatternTesting.hpp"
#include "tools/RandomKernels.hpp"
#include "tools/RandomRules.hpp"
#include "tools/ReferenceRecognizer.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <format>
#include <ranges>
#include <string>
#include <string_view>
#include <vector>

// The reader on long words: what it takes, what it keeps and where it stops. That its answers are right is the matter of
// EquationsTests.cpp and SemanticsTests.cpp.

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::kernelOf;
using PatternTesting::patternOf;
using PatternTesting::repeated;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;
using RandomKernels::RandomKernelWriter;
using RandomRules::RandomRulesWriter;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

// A pattern, one of its words of about the length that is asked, and the same word with a mistake at its end.
struct LongWord {
    const char* title;
    TestedRules rules;
    std::string (*wordOfLength)(std::size_t length);
    std::string_view mistake;
};

std::string upTo(std::size_t length, std::string_view piece)
{
    return repeated(piece, length / piece.size());
}

std::vector<LongWord> longWords()
{
    return {
        {"an ordinary expression", R"(([a-z]+[ ,.;]+)*)", [](std::size_t length) { return upTo(length, "some words, and more. "); }, "-"},
        {"loops one inside the other", "(((a*)*b?)*)*", [](std::size_t length) { return upTo(length, "aaaaab"); }, "c"},
        {"turns counted to a hundred", ".*a[ab]{100}", [](std::size_t length) { return upTo(length, "ab") + "a" + std::string(100, 'b'); }, "a"},
        {"three blocks of one length", "a{n}b{n}c{n}", [](std::size_t length) { return std::string(length / 3, 'a') + std::string(length / 3, 'b') + std::string(length / 3, 'c'); }, "c"},
        {"a block as long as two others", {"a{n}b{m}a{p}", "p == n + m"},
            [](std::size_t length) { return std::string(length / 4, 'a') + std::string(length / 4, 'b') + std::string(length / 4 * 2, 'a'); }, "a"},
        {"turns of two characters", "(ab){n}(cd){n}", [](std::size_t length) { return upTo(length / 4 * 2, "ab") + upTo(length / 4 * 2, "cd"); }, "cd"},
        {"turns of one character or two", "(a|aa){n}b{n}", [](std::size_t length) { return std::string(length / 2, 'a') + std::string(length / 2, 'b'); }, "b"},
        {"a block that may end at any of its letters", "a{n}[ab]*c{n}", [](std::size_t length) { return std::string(length / 4, 'a') + upTo(length / 2, "ab") + std::string(length / 4, 'c'); }, "cc"},
        {"neighbouring blocks", {"a{n}a{m}a{p}b", "n < m and m < p"}, [](std::size_t length) { return std::string(length, 'a') + "b"; }, "b"},
        {"lines that each count", {{"Lines", "<Line>*"}, {"Line", "a{n}b{n};"}}, [](std::size_t length) { return upTo(length, "aaabbb;ab;;"); }, "ab"},
        {"parentheses side by side", {{"S", R"(\(<S>\)<S>|())"}}, [](std::size_t length) { return upTo(length, "(())()"); }, ")"},
        {"parentheses one inside the other", {{"S", R"(\(<S>\)<S>|())"}}, [](std::size_t length) { return std::string(length / 2, '(') + std::string(length / 2, ')'); }, "("},
        {"sums, from the left", {{"E", R"(<E>\+<T>|<T>)"}, {"T", R"(<T>\*<F>|<F>)"}, {"F", R"(\(<E>\)|[0-9]+)"}}, [](std::size_t length) { return upTo(length, "1+23*(4+5)*6+") + "7"; }, "+"},
        {"a list, from the right", {{"List", "<Item>,<List>|<Item>"}, {"Item", R"([a-z]+|\[<List>\])"}}, [](std::size_t length) { return upTo(length, "ab,[c,d],") + "e"; }, ","},
        {"two rules that end with each other", {{"Text", "x<Spaces>|()"}, {"Spaces", "y<Spaces>|<Text>"}}, [](std::size_t length) { return upTo(length, "xyxyy"); }, "z"},
        {"else after else", {{"If", "if <E> then <If>|if <E> then <If> else <If>|x"}, {"E", "[a-z]"}}, [](std::size_t length) { return upTo(length, "if a then x else ") + "x"; }, "x"},
        {"a middle that nothing marks", {{"S", "a<S>b|()"}}, [](std::size_t length) { return std::string(length / 2, 'a') + std::string(length / 2, 'b'); }, "b"},
    };
}

double secondsFor(const auto& work)
{
    const auto start = std::chrono::steady_clock::now();
    work();
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
}

// How many characters are read before no reading goes on. All of them when one still does.
std::size_t charactersReadOf(std::u32string_view word, const TestedRules& rules)
{
    const KernelPattern kernel = kernelOf(rules);
    const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
    WordReader reader(steps);
    std::size_t readCount = 0;
    while (readCount < word.size() && reader.read(word[readCount])) {
        ++readCount;
    }
    return readCount;
}

bool isReadWithin(std::size_t mostBytes, const std::string& word, const TestedRules& rules)
{
    const KernelPattern kernel = kernelOf(rules);
    try {
        return isAWord(*decodeUtf8(word), readingStepsOf(kernel, kernel.startRule), {.mostBytesOfReadings = mostBytes});
    } catch (const TooManyReadings&) {
        return false;
    }
}

}

// ─── Long words ──────────────────────────────────────────────────────────────

TEST_CASE(wordReaderAnswersOnLongWords)
{
    for (const LongWord& longWord : longWords()) {
        const Pattern pattern = compiled(longWord.rules);
        const std::string word = longWord.wordOfLength(120'000);
        expectTrue(pattern.accepts(word), std::format("{}: a word of {} characters is accepted", longWord.title, word.size()));
        expectTrue(!pattern.accepts(word + std::string(longWord.mistake)), std::format("{}: the word with a mistake at its end is refused", longWord.title));
    }
}

// Words sixteen times as long take about sixteen times as much time, and 256 times as much where the work grows with the
// square of the length.
TEST_CASE(wordReaderTakesATimeThatFollowsTheLengthOfTheWord)
{
    constexpr std::size_t shortLength = 10'000;
    constexpr std::size_t longLength = 16 * shortLength;
    constexpr double mostTimesAsLong = 100;
    for (const LongWord& longWord : longWords()) {
        const Pattern pattern = compiled(longWord.rules);
        const auto secondsForAWordOf = [&](std::size_t length) {
            const std::string word = longWord.wordOfLength(length);
            return secondsFor([&] { (void)pattern.accepts(word); });
        };
        const double shortWord = std::min({secondsForAWordOf(shortLength), secondsForAWordOf(shortLength), secondsForAWordOf(shortLength)});
        const double longerWord = std::min(secondsForAWordOf(longLength), secondsForAWordOf(longLength));
        expectTrue(longerWord < mostTimesAsLong * shortWord, std::format("{}: {:.5f} s for {} characters, {:.5f} s for {}", longWord.title, shortWord, shortLength, longerWord, longLength));
    }
}

// A letter may belong to any of the blocks: there are about n²/2 ways to share n of them between three.
TEST_CASE(wordReaderFollowsEveryWayToShareAWord)
{
    for (const std::string_view expression : {"a{n}a{m}a{p}", "a{n}[ab]{m}[ac]{p}"}) {
        const Pattern pattern = compiled({std::string(expression), "n < m and m < p and p == n + m"});
        for (const int length : {4, 5, 6, 7, 100, 101, 102, 103}) {
            expectEqual(pattern.accepts(std::string(static_cast<std::size_t>(length), 'a')), length % 2 == 0 && length >= 6);
        }
    }
}

// Under these conditions, a range of values takes the solver millions of steps, and each value a few.
TEST_CASE(wordReaderAsksAboutEachValueWhenTheirRangeIsTooMuchForTheSolver)
{
    const std::string condition = "n % 6 == m % 7 + 5 or n % 5 == m % 4 + 4 or n % 9 == m % 8 + 8";
    const auto isAllowed = [](int n, int m) { return n % 6 == m % 7 + 5 || n % 5 == m % 4 + 4 || n % 9 == m % 8 + 8; };
    const auto someTurnsAreAllowed = [&](int letters, int m) { return std::ranges::any_of(std::views::iota((letters + 1) / 2, letters + 1), [&](int n) { return isAllowed(n, m); }); };
    const Pattern pattern = compiled({"(a|aa){n}b{m}", condition});
    for (const int letters : {0, 1, 2, 3, 4, 5, 6, 7, 11, 40}) {
        for (int m = 0; m < 12; ++m) {
            expectEqual(pattern.accepts(std::string(static_cast<std::size_t>(letters), 'a') + std::string(static_cast<std::size_t>(m), 'b')), someTurnsAreAllowed(letters, m));
        }
    }
}

// ─── What the reader keeps ───────────────────────────────────────────────────

TEST_CASE(wordReaderKeepsNothingOfWhatIsBehindIt)
{
    constexpr std::size_t fewBytes = 300'000;
    constexpr std::size_t length = 200'000;
    expectTrue(isReadWithin(fewBytes, upTo(length, "(())()"), {{"S", R"(\(<S>\)<S>|())"}}), "the calls of parentheses that are closed are let go");
    expectTrue(isReadWithin(fewBytes, upTo(length, "1+23*(4+5)*6+") + "7", {{"E", R"(<E>\+<T>|<T>)"}, {"T", R"(<T>\*<F>|<F>)"}, {"F", R"(\(<E>\)|[0-9]+)"}}), "and so are those of sums");
    expectTrue(isReadWithin(fewBytes, upTo(length, "aaabbb;ab;;"), {{"Lines", "<Line>*"}, {"Line", "a{n}b{n};"}}), "a line that is read leaves nothing");
    expectTrue(isReadWithin(fewBytes, std::string(length / 2, 'a') + std::string(length / 2, 'b'), "a{n}b{n}"), "the length of a block is one number");
    expectTrue(!isReadWithin(fewBytes, std::string(length / 2, '(') + std::string(length / 2, ')'), {{"S", R"(\(<S>\)<S>|())"}}), "parentheses that are still open have to be kept");
}

TEST_CASE(wordReaderThrowsWhenItWouldKeepTooMuch)
{
    const TestedRules fourBlocks{"a{n}[ab]{m}[ac]{p}[ad]{q}", "n + m == p + q and n < p"};
    expectTrue(isReadWithin(1'000'000, std::string(20, 'a'), fourBlocks), "twenty letters fit in a megabyte");
    const KernelPattern kernel = kernelOf(fourBlocks);
    std::string message;
    try {
        (void)isAWord(std::u32string(200, U'a'), readingStepsOf(kernel, kernel.startRule), {.mostBytesOfReadings = 1'000'000});
    } catch (const TooManyReadings& tooMany) {
        message = tooMany.what();
    }
    expectTrue(message.starts_with("Algex: there are too many ways to read the first ") && message.ends_with(" characters of this word with this pattern"), message);
}

// ─── Where the reader stops ──────────────────────────────────────────────────

TEST_CASE(wordReaderStopsWhereNoReadingGoesOn)
{
    expectEqual(charactersReadOf(U"aabbbcc", "a{n}b{n}c{n}"), std::size_t{4});
    expectEqual(charactersReadOf(U"aabbccc", "a{n}b{n}c{n}"), std::size_t{6});
    expectEqual(charactersReadOf(U"abcabc", "[ab]*c"), std::size_t{3});
    expectEqual(charactersReadOf(U"abab", "[ab]*c"), std::size_t{4});
    expectEqual(charactersReadOf(U"xxxxxxxx", "x{2,5}"), std::size_t{5});
    expectEqual(charactersReadOf(U"xxxxxxxx", {"x{n}", "2*n < 7"}), std::size_t{3});
    expectEqual(charactersReadOf(U"============", {R"(={n}-{m})", "n + m == 10"}), std::size_t{10});
    expectEqual(charactersReadOf(U"(())())", {{"S", R"(\(<S>\)<S>|())"}}), std::size_t{6});
    expectEqual(charactersReadOf(U"1+2+*3", {{"E", R"(<E>\+<T>|<T>)"}, {"T", "[0-9]+"}}), std::size_t{4});
    expectEqual(charactersReadOf(U"abc", "[]|x"), std::size_t{0});
}

// ─── What is remembered from one position to the next ────────────────────────

// The same answers whether the passages between sets of places are remembered from the beginning, from some position on
// or never.
TEST_CASE(wordReaderAnswersTheSameWhateverItRemembers)
{
    constexpr std::size_t neverRemembered = 1'000'000;
    RepeatableRandom random(25122026);
    RandomRulesWriter rules(random);
    RandomKernelWriter kernels(random, 5);
    for (int trial = 0; trial < 400; ++trial) {
        KernelPattern kernel = kernels.writeKernel();
        if (trial % 2 == 0) {
            const TestedRules written = rules.writeRules();
            if (!PatternTesting::compile(written)) {
                continue;
            }
            kernel = kernelOf(written);
        }
        const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
        for (int question = 0; question < 10; ++question) {
            std::u32string word;
            for (int length = random.between(0, 40); length > 0; --length) {
                word.push_back(word.empty() || random.oneTimeIn(4) ? U"ab"[random.below(2)] : word.back());
            }
            const bool expected = isAWord(word, steps, {.firstPositionRemembered = neverRemembered});
            for (const std::size_t firstPosition : {std::size_t{0}, std::size_t{1}, std::size_t{7}}) {
                expectEqual(isAWord(word, steps, {.firstPositionRemembered = firstPosition}), expected);
            }
        }
    }
}

// The readings go through thousands of sets of places, more than the reader remembers.
TEST_CASE(wordReaderGoesThroughAnyNumberOfSetsOfPlaces)
{
    const Pattern pattern = compiled("[ab]*a[ab]{20}");
    RepeatableRandom random(26122026);
    std::string word;
    for (int length = 0; length < 60'000; ++length) {
        word.push_back(random.oneTimeIn(2) ? 'a' : 'b');
    }
    for (int question = 0; question < 20; ++question) {
        word.push_back(random.oneTimeIn(2) ? 'a' : 'b');
        expectEqual(pattern.accepts(word), word[word.size() - 21] == 'a');
    }
}

// ─── Characters ──────────────────────────────────────────────────────────────

TEST_CASE(wordReaderReadsCharactersNotBytes)
{
    const Pattern pattern = compiled("\u00E9{n}[\u4E00-\u9FFF]{n}\U0001F600?");
    const std::string word = upTo(60'000, "\u00E9") + repeated("\u6F22", 30'000);
    expectTrue(pattern.accepts(word) && pattern.accepts(word + "\U0001F600") && !pattern.accepts(word + "\u6F22"), "thirty thousand characters of two bytes, then as many of three");
    expectTrue(!pattern.accepts(word + "\xF0\x9F"), "a character that is cut is none");
}
