#include "Algex/Algex.hpp"
#include "tools/PatternTesting.hpp"
#include "tools/RandomKernels.hpp"
#include "tools/RandomRules.hpp"
#include "tools/ReferenceRecognizer.hpp"
#include "tools/ViciousRules.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <format>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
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
using ViciousRules::ViciousRulesWriter;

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
        {"words that are counted", "([a-z]+,){n}(-,){n}", [](std::size_t length) { return repeated("words,", length / 8) + repeated("-,", length / 8); }, "-,"},
        {"blocks of an even length anywhere", {{"Text", "(<Even>|<Other>)*"}, {"Even", "a{n}", "n % 2 == 0 and n > 5"}, {"Other", "b|ab"}}, [](std::size_t length) { return upTo(length, "aaaaaabaaaaaaaab"); }, "a"},
        {"a number of letters and one of digits, both known by their remainders", {"[a-z]{n}[0-9]{m}", "n % 3 == m % 5"},
            [](std::size_t length) { return std::string(length / 30 * 15 + 1, 'a') + std::string(length / 30 * 15 + 1, '1'); }, "1"},
        {"turns that may take no letter, counted beside others that are not", {"(a|()){n}[ab]*a(a|aa){n}a", "n > 2"}, [](std::size_t length) { return std::string(length, 'a'); }, "b"},
        {"turns of two kinds with one count, which may begin at any letter", "[ab]*(a|()){n}(a|aa){n}", [](std::size_t length) { return std::string(length, 'a'); }, "c"},
        {"a block that may end at any letter, then turns that may take none", {"[ab]{m}a*(a|()){n}", "(m + n) % 4 > 1"}, [](std::size_t length) { return std::string(length, 'a'); }, "c"},
        {"a block that may begin at any letter, each of which ends a rule elsewhere", {{"S", "a<S>b|<Blocks>"}, {"Blocks", "[ab]*b{n}c{n}"}}, [](std::size_t length) { return std::string(length, 'b'); }, "ca"},
        {"parentheses side by side", {{"S", R"(\(<S>\)<S>|())"}}, [](std::size_t length) { return upTo(length, "(())()"); }, ")"},
        {"parentheses one inside the other", {{"S", R"(\(<S>\)<S>|())"}}, [](std::size_t length) { return std::string(length / 2, '(') + std::string(length / 2, ')'); }, "("},
        {"sums, from the left", {{"E", R"(<E>\+<T>|<T>)"}, {"T", R"(<T>\*<F>|<F>)"}, {"F", R"(\(<E>\)|[0-9]+)"}}, [](std::size_t length) { return upTo(length, "1+23*(4+5)*6+") + "7"; }, "+"},
        {"a list, from the right", {{"List", "<Item>,<List>|<Item>"}, {"Item", R"([a-z]+|\[<List>\])"}}, [](std::size_t length) { return upTo(length, "ab,[c,d],") + "e"; }, ","},
        {"two rules that end with each other", {{"Text", "x<Spaces>|()"}, {"Spaces", "y<Spaces>|<Text>"}}, [](std::size_t length) { return upTo(length, "xyxyy"); }, "z"},
        {"else after else", {{"If", "if <E> then <If>|if <E> then <If> else <If>|x"}, {"E", "[a-z]"}}, [](std::size_t length) { return upTo(length, "if a then x else ") + "x"; }, "x"},
        {"sums that may be cut at any sign", {{"E", R"(<E>\+<E>|[0-9]+)"}}, [](std::size_t length) { return upTo(length, "1+23+") + "4"; }, "+"},
        {"an expression whose operators have one rule", {{"E", R"(<E>[+*/-]<E>|\(<E>\)|[0-9]+)"}}, [](std::size_t length) { return upTo(length, "1+23*(4-5)/") + "6"; }, "+"},
        {"a text with parentheses, cut anywhere", {{"S", R"(<S><S>|\(<S>\)|[^()]+)"}}, [](std::size_t length) { return upTo(length, "some words (and (some) more) "); }, ")"},
        {"a text without parentheses, cut anywhere", {{"S", R"(<S><S>|\(<S>\)|[^()]+)"}}, [](std::size_t length) { return upTo(length, "some words "); }, ")"},
        {"signs between operands that may be missing", {{"S", "a<S>ab|<S>ba<S>|a?"}}, [](std::size_t length) { return upTo(length, "ab") + "a"; }, "b"},
        {"signs that stand before two others or between them", {{"S", "a|b<S><S>|<S>b<S>"}}, [](std::size_t length) { return upTo(length, "ba") + "a"; }, "b"},
        {"signs that ask for two more or for three, and others side by side", {{"S", "a|b<S>{1,2}<S>|<S><S>"}}, [](std::size_t length) { return upTo(length, "ba") + "aa"; }, "b"},
        {"an odd number of letters", {{"S", "<S><S><S>|a"}}, [](std::size_t length) { return std::string(length / 2 * 2 + 1, 'a'); }, "a"},
        {"sums with spaces at both ends", {{"E", R"( *<E> *\+ *<E> *|[0-9]+)"}}, [](std::size_t length) { return upTo(length, "1 + 23 +  ") + "4 "; }, "+"},
        {"one rule for each kind of expression, and spaces everywhere",
            {{"E", "<Sum>|<Product>|<Group>|<Number>"}, {"Sum", R"( *<E> *\+ *<E> *)"}, {"Product", R"( *<E> *\* *<E> *)"}, {"Group", R"( *\( *<E> *\) *)"}, {"Number", " *[0-9]+ *"}},
            [](std::size_t length) { return upTo(length, "1 + 2 * ( 3 + 4 ) * ") + "5"; }, "+"},
        {"a comma then a semicolon, or a semicolon then a comma", {{"S", "<S>,<S>;<S>|<S>;<S>,<S>|a"}}, [](std::size_t length) { return upTo(length, "a,a;a;a,") + "a"; }, ","},
        {"a sign before one operand or between two, and lists", {{"E", R"(-<E>|<E>-<E>|\(<E>*\)|x)"}}, [](std::size_t length) { return upTo(length, "(x-x-xx-x)-") + "x"; }, "-"},
        {"lists of lists, as a grammar writes them", {{"Text", "<Line><Text>|<Line>"}, {"Line", "<Word> <Line>|<Word>;"}, {"Word", "<Letter><Word>|<Letter>"}, {"Letter", "[a-z]"}},
            [](std::size_t length) { return upTo(length, "some words here;and there;"); }, "end"},
        {"ends that any of the open rules may read", {{"S", "a<S>(c*d)*|x"}}, [](std::size_t length) { return std::string(length / 2, 'a') + "x" + std::string(length / 2, 'c') + "d"; }, "c"},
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

bool isReadCharacterByCharacter(std::u32string_view word, WordReader& reader)
{
    reader.beginAWord();
    return std::ranges::all_of(word, [&](char32_t character) { return reader.read(character); }) && reader.isAWord();
}

bool isReadWithin(std::size_t mostBytes, const std::string& word, const TestedRules& rules)
{
    const KernelPattern kernel = kernelOf(rules);
    try {
        const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
        return WordReader(steps, mostBytes).accepts(word);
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
    expectTrue(isReadWithin(fewBytes, upTo(length, "1+23*(4+5)*6+") + "7", {{"E", R"(<E>[+*]<E>|\(<E>\)|[0-9]+)"}}), "whatever the number of ways to read them");
    expectTrue(isReadWithin(fewBytes, upTo(length, "aaabbb;ab;;"), {{"Lines", "<Line>*"}, {"Line", "a{n}b{n};"}}), "a line that is read leaves nothing");
    expectTrue(isReadWithin(fewBytes, std::string(length / 2, 'a') + std::string(length / 2, 'b'), "a{n}b{n}"), "the length of a block is one number");
    expectTrue(!isReadWithin(fewBytes, std::string(length / 2, '(') + std::string(length / 2, ')'), {{"S", R"(\(<S>\)<S>|())"}}), "parentheses that are still open have to be kept");
}

// Letters at random lead to other places each time, whether something is counted meanwhile or not.
TEST_CASE(wordReaderForgetsPlacesThatDoNotComeBack)
{
    constexpr std::size_t fewBytes = 20'000'000;
    RepeatableRandom random(26122026);
    std::string letters;
    while (letters.size() < 300'000) {
        letters.push_back(random.oneTimeIn(2) ? 'a' : 'b');
    }
    letters += "a" + std::string(20, 'b');
    for (const auto& [expression, word] : {std::pair("[ab]*a[ab]{20}", letters), std::pair("a{n}b[ab]*a[ab]{20}c{n}", "aab" + letters + "cc")}) {
        const KernelPattern kernel = kernelOf(std::string(expression));
        const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
        WordReader reader(steps);
        expectTrue(reader.accepts(word), std::format("{} is read", expression));
        expectTrue(reader.byteCapacity() < fewBytes, std::format("{} takes {} bytes", expression, reader.byteCapacity()));
    }
}

// The calls of S that end here began at any place, and do not come back in the order of what was counted before them. The
// room is ten times as large when each reading is only compared with the last one of its place.
TEST_CASE(wordReaderPutsTogetherWhatWasCountedInAnyOrder)
{
    expectTrue(isReadWithin(300'000, upTo(1000, "aba"), {{"T", "(<S>a){n}<S>{n}"}, {"S", "<S>b<S>|[ab]"}}), "the readings of one place that differ by one count are one");
}

TEST_CASE(wordReaderThrowsWhenItWouldKeepTooMuch)
{
    const TestedRules fourBlocks{"a{n}[ab]{m}[ac]{p}[ad]{q}", "n + m == p + q and n < p"};
    expectTrue(isReadWithin(1'000'000, std::string(20, 'a'), fourBlocks), "twenty letters fit in a megabyte");
    const KernelPattern kernel = kernelOf(fourBlocks);
    std::string message;
    try {
        const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
        (void)WordReader(steps, 1'000'000).accepts(std::string(200, 'a'));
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

// ─── What is learned from one word to the next ───────────────────────────────

// The same answers from a reader that has read other words and from a new one.
TEST_CASE(wordReaderAnswersTheSameWhateverItReadBefore)
{
    RepeatableRandom random(25122026);
    RandomRulesWriter rules(random);
    ViciousRulesWriter viciousRules(random);
    RandomKernelWriter kernels(random, 5);
    const auto writeKernel = [&](int trial) -> std::optional<KernelPattern> {
        if (trial % 4 == 0) {
            return kernels.writeKernel();
        }
        const TestedRules written = trial % 4 == 1 ? rules.writeRules() : trial % 4 == 2 ? viciousRules.writeCountsAroundCalls() : viciousRules.writeConditionsOnEveryCount();
        return PatternTesting::compile(written) ? std::optional(kernelOf(written)) : std::nullopt;
    };
    for (int trial = 0; trial < 800; ++trial) {
        const std::optional<KernelPattern> kernel = writeKernel(trial);
        if (!kernel) {
            continue;
        }
        const ReadingSteps steps = readingStepsOf(*kernel, kernel->startRule);
        WordReader reader(steps);
        WordReader readerOfCharacters(steps);
        for (int question = 0; question < 10; ++question) {
            std::u32string word;
            for (int length = random.between(0, 20); length > 0; --length) {
                word.push_back(word.empty() || random.oneTimeIn(4) ? U"ab"[random.below(2)] : word.back());
            }
            const bool expected = WordReader(steps).accepts(word);
            const auto said = [&](std::string_view who) { return std::format("{} and a new one do not agree on \"{}\" with\n{}", who, encodeUtf8(word), describeKernelPattern(*kernel)); };
            expectTrue(reader.accepts(word) == expected && reader.accepts(encodeUtf8(word)) == expected, said("a reader that has read other words"));
            expectTrue(isReadCharacterByCharacter(word, readerOfCharacters) == expected, said("a reader that is given the characters one by one"));
        }
    }
}

// After ab, the reading where n is 0 and the one where it is 1 or more stand at the same place. Once they are put together,
// n may be any number, and the reading counts nothing any more. The block of the other branch goes on beside it.
TEST_CASE(wordReaderFollowsReadingsWhoseCountsBecomeAnyValue)
{
    const Pattern oneWithNoTurnAndOneWithSome = compiled("(c{n}a|(a|()){n})b+d{n}|[ab]{m}c{m}");
    for (const auto& [word, isAccepted] : {std::pair{"ab", true}, {"abd", true}, {"abbddd", true}, {"abbccc", true}, {"abbdcc", false}, {"cabd", true}, {"cabdd", false}, {"b", true}, {"bdd", true}, {"d", false}}) {
        expectTrue(oneWithNoTurnAndOneWithSome.accepts(std::string_view(word)) == isAccepted, word);
    }
    // S is called while R counts.
    const Pattern pattern = compiled({{"S", "<R>|<S><S>|a"}, {"R", "b{n}(b|<S>)ab{m}", "n > 0 and m < 2 or n > 5 and m > 3"}});
    for (const std::string_view word : {"baaab", "baaa", "aaaaaa", "bbbab", "bbbbbbbabbbb"}) {
        expectTrue(pattern.accepts(word), std::format("{} is a word", word));
    }
    expectTrue(!pattern.accepts("ab") && !pattern.accepts("bab"), "these are not");
}

// A word that is refused, that is not UTF-8 or that asks for too much leaves nothing behind it.
TEST_CASE(wordReaderBeginsEachWordAnew)
{
    const KernelPattern kernel = kernelOf({{"S", R"(\(<S>*\)|a{n}b{n}|[ac]{p}[ad]{q}[ae]{r})"}});
    const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
    WordReader reader(steps, 100'000);
    const auto isStillRight = [&] { return reader.accepts("((aabb)()(aaa))") && !reader.accepts("((aabb)(") && reader.accepts("ab") && !reader.accepts("abb") && !reader.accepts(")"); };
    expectTrue(isStillRight(), "short words");
    expectTrue(!reader.accepts("((ab\xFF") && isStillRight(), "after a text that is not UTF-8");
    bool isRefused = false;
    try {
        static_cast<void>(reader.accepts(std::string(100'000, '(')));
    } catch (const TooManyReadings&) {
        isRefused = true;
    }
    expectTrue(isRefused && isStillRight(), "after a word that would have taken too much");
}

// The readings go through more sets of places than the reader remembers.
TEST_CASE(wordReaderGoesThroughAnyNumberOfSetsOfPlaces)
{
    const Pattern pattern = compiled("[ab]*a[ab]{20}");
    RepeatableRandom random(26122026);
    std::string word;
    for (int length = 0; length < 120'000; ++length) {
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
