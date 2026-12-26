#include "Algex/Algex.hpp"
#include "Algex/InvisibleCharacter.hpp"
#include "Algex/WordExplainer.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <expected>
#include <format>
#include <limits>
#include <optional>
#include <ranges>
#include <source_location>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

// What nobody writes on purpose: bytes that are not text, numbers at the edge of 64 bits, texts a thousand times
// longer than a rule written by hand, kernels full of wrong references. Whatever comes in, the library answers: a
// pattern, refusals that can be printed, or one of the exceptions it announces.

using namespace Algex;
using namespace std::string_view_literals;
using PatternTesting::compiled;
using PatternTesting::expectRefusal;
using PatternTesting::kernelOf;
using PatternTesting::patternOf;
using PatternTesting::refusalsOf;
using PatternTesting::repeated;
using PatternTesting::RepeatableRandom;
using ReferenceRecognizer::wordBelongsToRule;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

constexpr std::string_view notUtf8 = "the text is not valid UTF-8 here";
constexpr std::string_view leavesTheRange = "this number leaves the range of 64-bit integers";

// Whether a text can be printed on any terminal and be seen whole: well-formed UTF-8, no control character but the
// line break, and no invisible one.
bool canBePrinted(std::string_view text)
{
    std::size_t byteOffset = 0;
    while (byteOffset < text.size()) {
        const std::optional<DecodedCharacter> decoded = decodeUtf8CharacterAt(text, byteOffset);
        if (!decoded || !(isShownAsItself(decoded->character) || decoded->character == U'\n')) {
            return false;
        }
        byteOffset += decoded->byteCount;
    }
    return true;
}

// before0after, before1after, … joined by the separator.
std::string numbered(std::string_view before, std::string_view after, std::size_t count, std::string_view separator = "")
{
    std::string text;
    for (std::size_t index = 0; index < count; ++index) {
        text += std::format("{}{}{}{}", index == 0 ? "" : separator, before, index, after);
    }
    return text;
}

// The message of the only refusal of a compilation, without its place.
std::string onlyRefusalOf(const std::expected<Pattern, Diagnostics>& compilation, std::source_location location = std::source_location::current())
{
    const Diagnostics refusals = refusalsOf(compilation, location);
    expectEqual(refusals.size(), std::size_t{1}, location);
    return refusals[0].message;
}

template <class Exception, class Action>
bool throwsExactly(const Action& action)
{
    try {
        action();
    } catch (const Exception&) {
        return true;
    } catch (const std::exception&) {
        return false;
    }
    return false;
}

}

// ─── Bytes that are not text ─────────────────────────────────────────────────

TEST_CASE(hostileBytesThatAreNotUtf8AreRefusedWhereTheyStand)
{
    expectRefusal("\xFF", "expression, column 1", notUtf8);
    expectRefusal("a\x80", "expression, column 2", notUtf8);
    expectRefusal("\xC0\x80", "expression, column 1", notUtf8);
    expectRefusal("\xED\xA0\x80", "expression, column 1", notUtf8);
    expectRefusal("\xF4\x90\x80\x80", "expression, column 1", notUtf8);
    expectRefusal("\xF8\x88\x80\x80\x80", "expression, column 1", notUtf8);
    expectRefusal("ab\xE2\x82", "expression, column 3", notUtf8);
    expectRefusal("[\xFF]", "expression, column 2", notUtf8);
    expectRefusal("[a-\xFF]", "expression, column 4", notUtf8);
    expectRefusal("a{\xFF}", "expression, column 3", notUtf8);
    expectRefusal("\\\xFF", "expression, column 2", notUtf8);
    expectRefusal({"a{n}", "n < \xFF"}, "condition, column 5", notUtf8);
    expectRefusal({"a{n}", "n < 3\xC3"}, "condition, column 6", notUtf8);
    expectRefusal("<\xFF>", "expression, column 1", "`<` starts the call of a rule");
}

TEST_CASE(hostileCharactersThatAreRarelyWrittenAreCharactersAllTheSame)
{
    expectTrue(patternOf(Pattern::compile("a\0b"sv)).accepts("a\0b"sv) && !patternOf(Pattern::compile("a\0b"sv)).accepts("a"), "a NUL in an expression is a character of the word");
    expectEqual(patternOf(Pattern::compile("a\0b"sv))._show(), "a\\u{0}b\n");
    expectTrue(patternOf(Pattern::compile("\x1B[\x07]")).accepts("\x1B\x07"), "an escape character and a bell are characters too");
    const Pattern afterAByteOrderMark = patternOf(Pattern::compile("\xEF\xBB\xBF" "a"));
    expectTrue(afterAByteOrderMark.accepts("\xEF\xBB\xBF" "a") && !afterAByteOrderMark.accepts("a") && afterAByteOrderMark.warnings().size() == 1,
        "a byte order mark at the start of an expression is a character that the word must hold, and the compiler says that it is there");
    expectTrue(patternOf(Pattern::compile("\xF4\x8F\xBF\xBF")).accepts("\xF4\x8F\xBF\xBF"), "the last character of Unicode");
    expectTrue(patternOf(Pattern::compile("a\r\nb")).accepts("a\r\nb"), "a line break written as itself");
    expectRefusal({"a{n}", std::string("n\0< 3"sv)}, "condition, column 2", "this character has no meaning in a condition");
    expectRefusal({"a{n}", "\xEF\xBB\xBFn < 3"}, "condition, column 1", "a byte order mark (U+FEFF) has no meaning in a condition");
    expectRefusal({"a{n}", "n\xC2\xA0< 3"}, "condition, column 2", "a no-break space (U+00A0) has no meaning in a condition");
    expectRefusal("a{n\xE2\x80\xAF}", "expression, column 4", "a narrow no-break space (U+202F) has no meaning in a count");
}

TEST_CASE(hostileNamesAreQuotedSoThatTheMessageCanBePrinted)
{
    constexpr std::string_view cannotName = " cannot name a rule: a name is made of ASCII letters, digits and `_`, and does not start with a digit";
    expectEqual(onlyRefusalOf(Pattern::compile(Rule("A\nB", "x"))), std::format("`A\\nB`{}", cannotName));
    expectEqual(onlyRefusalOf(Pattern::compile(Rule("\x1B[31mA", "x"))), std::format("`\\u{{1B}}[31mA`{}", cannotName));
    expectEqual(onlyRefusalOf(Pattern::compile(Rule(std::string("A\0B"sv), "x"))), std::format("`A\\u{{0}}B`{}", cannotName));
    expectEqual(onlyRefusalOf(Pattern::compile(Rule("A\xFF" "B", "x"))), std::format("`A\uFFFD" "B`{}", cannotName));
    expectEqual(onlyRefusalOf(Pattern::compile(Rule("caf\u00E9", "x"))), std::format("`caf\u00E9`{}", cannotName));
    expectEqual(onlyRefusalOf(Pattern::compile(Rule("\uFEFFA\u00A0", "x"))), std::format("`\\u{{FEFF}}A\\u{{A0}}`{}", cannotName));
    expectEqual(onlyRefusalOf(Pattern::compile(Rule(std::string(100, 'A') + "-", "x"))), std::format("`{}\u2026`{}", std::string(60, 'A'), cannotName));
    for (const std::string_view name : {" "sv, "A B"sv, "1A"sv, "A-B"sv, "A.B"sv, "A#1"sv, "<A>"sv, "A\t"sv, "\xEF\xBB\xBF" "A"sv}) {
        const std::string refusal = std::format("{}", refusalsOf(Pattern::compile(Rule(std::string(name), "x"))));
        expectTrue(refusal.contains(cannotName) && canBePrinted(refusal), std::format("a name that is refused: {}", quotedInAMessage(name)));
    }
    const Diagnostics refusals = refusalsOf(Pattern::compile(Rule("\x1B[31mA\xFF", "x)")));
    expectEqual(refusals.size(), std::size_t{2});
    expectEqual(refusals.placeOf(refusals[1]), "expression of rule \\u{1B}[31mA\uFFFD, column 2");
    for (const std::string_view name : {"_"sv, "__"sv, "a"sv, "and"sv, "or"sv, "not"sv, "where"sv, "A1"sv}) {
        Rule named{std::string(name), "x"};
        Rules calling("Root", std::format("<{}>y", name), named);
        expectTrue(patternOf(Pattern::compile(calling)).accepts("xy"), std::format("{} names a rule", name));
    }
}

TEST_CASE(hostileNameIsRefusedBeyondTheLengthOfAName)
{
    const std::string longest(maximumLengthOfAName, 'A');
    const std::string tooLong(maximumLengthOfAName + 1, 'A');
    Rule named(longest, "x{" + longest + "}", longest + " == 2");
    Rules calling("Root", "<" + longest + ">y", named);
    expectTrue(patternOf(Pattern::compile(calling)).accepts("xxy"), "a name of 256 characters names a rule, a variable, and the rule that is called");

    expectEqual(onlyRefusalOf(Pattern::compile(Rule(tooLong, "x"))), std::format("`{}\u2026` cannot name a rule: a name has at most 256 characters, and this one has 257", std::string(60, 'A')));
    expectRefusal("<" + tooLong + ">", "expression, column 2", "a name has at most 256 characters, and this one has 257");
    expectRefusal("x{" + tooLong + "}", "expression, column 3", "a name has at most 256 characters, and this one has 257");
    expectRefusal({"x{n}", "n < " + tooLong}, "condition, column 5", "a name has at most 256 characters, and this one has 257");

    const std::string hugeName(1'000'000, 'A');
    Rule givenAHugeName(hugeName, repeated("<Missing>", 1000));
    const std::string printed = std::format("{}", refusalsOf(Pattern::compile(givenAHugeName)));
    expectTrue(printed.size() < 400 && printed.ends_with("a name has at most 256 characters, and this one has 1000000\n"), "a name of a million letters is refused in one short line");
    const Diagnostics everyMistake = refusalsOf(Pattern::compile(Rule(hugeName, "x)", "n &")));
    expectTrue(everyMistake.size() == 3 && std::format("{}", everyMistake).size() < 200'000, "and it is cut in the place of what else is wrong");
    expectTrue(Pattern::compile(std::string(100'000, 'A')).has_value() && patternOf(Pattern::compile(tooLong)).accepts(tooLong) && !patternOf(Pattern::compile(tooLong)).accepts(longest),
        "letters of an expression are characters to match, however many follow each other");
}

TEST_CASE(hostileNameIsNotRepeatedForEveryRuleUnderIt)
{
    Rules root(std::string(1'000'000, 'A'), "x");
    for (int number = 0; number < 2000; ++number) {
        root.add(Rule("Word", "y"));
    }
    std::size_t lengthOfTheFullNames = 0;
    for (const RuleSource& source : root.sourcesOfTheTree()) {
        lengthOfTheFullNames += source.fullName.size();
    }
    expectTrue(lengthOfTheFullNames > 2000 && lengthOfTheFullNames < 1'000'000, std::format("the full names take {} characters", lengthOfTheFullNames));
    expectTrue(onlyRefusalOf(Pattern::compile(root)).ends_with("a name has at most 256 characters, and this one has 1000000"), "and the name at the root is what is refused");
}

TEST_CASE(hostileEscapeOfAControlCharacterIsQuotedInItsMessage)
{
    expectRefusal("a\\\nb", "expression, line 1, column 2", "unknown escape \\\\n; the escapes are");
    expectRefusal("\\\x1B", "expression, column 1", "unknown escape \\\\u{1B}; the escapes are");
    expectRefusal("\\\u00E9", "expression, column 1", "unknown escape \\\u00E9; the escapes are");
    expectTrue(canBePrinted(std::format("{}", refusalsOf(Pattern::compile("\\\x07")))), "the whole refusal can be printed");
}

TEST_CASE(hostileExcerptShowsWhatCannotBePrintedAsSomethingThatCan)
{
    const std::source_location here = std::source_location::current();
    const std::string refusal = std::format("{}", refusalsOf(Pattern::compile("ab)\x01\xFF\xFE\tz", "", here)));
    expectEqual(refusal, std::format("{}:{}:{}: error: expression, column 3: this `)` closes nothing; write \\) to match the character\n"
                                     "    ab) \uFFFD\uFFFD z\n"
                                     "      ^\n",
                             here.file_name(), here.line(), here.column()));
}

// ─── Numbers at the edge of 64 bits ──────────────────────────────────────────

TEST_CASE(hostileIntegersAreReadUpToTheLargestOne)
{
    expectTrue(patternOf(Pattern::compile("a{9223372036854775807}")).accepts("a") == false, "the largest integer is a count");
    expectTrue(patternOf(Pattern::compile("a{000000000000000000000000000003}")).accepts("aaa"), "zeros before a number do not make it larger");
    expectRefusal("a{9223372036854775808}", "expression, column 3", "this integer is too large");
    expectRefusal("a{" + std::string(5000, '9') + "}", "expression, column 3", "this integer is too large");
    expectRefusal({"a{n}", "n < 9223372036854775808"}, "condition, column 5", "this integer is too large");
    expectTrue(patternOf(Pattern::compile("a{n}", "n < 9223372036854775807")).accepts("aaa"), "the largest integer in a condition");
    expectTrue(patternOf(Pattern::compile("a{2,9223372036854775807}")).accepts("aa"), "the largest integer as the largest count");
    expectRefusal("(a{n}b){9223372036854775807}", "expression, column 1", "this repetition is written out as 9223372036854775807 copies of its body");
    expectRefusal("a{\\u{FFFFFFFFFFFFFFFFFFFF}}", "expression, column 3", "this character has no meaning in a count");
    expectRefusal("\\u{FFFFFFFFFFFFFFFFFFFF}", "expression, column 1", "a character number has at most six hexadecimal digits");
    expectRefusal("\\u{110000}", "expression, column 1", "this is not a Unicode character");
    expectRefusal("\\u{D800}", "expression, column 1", "this is not a Unicode character");
}

TEST_CASE(hostileArithmeticThatLeavesTheRangeIsRefusedAndTheRestIsExact)
{
    for (const char* count : {"9223372036854775807+1", "4611686018427387904*n+4611686018427387904*n", "3037000500*3037000500*n", "0-9223372036854775807-2+n"}) {
        expectRefusal(std::format("a{{n}}b{{{}}}", count), "expression, column 7", leavesTheRange);
    }
    for (const char* condition : {"n*9223372036854775807 + n*9223372036854775807 == 0", "2*(4611686018427387904*n) == 0", "n - 9223372036854775807 - 9223372036854775807 < 0",
             "n <= 0-9223372036854775807-1", "n == 0-9223372036854775807-1"}) {
        expectRefusal({"a{n}", condition}, "condition, column 1", leavesTheRange);
    }
    expectEqual(patternOf(Pattern::compile("a{n}b{9223372036854775807*n-9223372036854775807*n}"))._show(), "a{n}<#1>\n#1 = b{#1} where #1 <= 0\n");
    expectEqual(patternOf(Pattern::compile("a{n}", "9223372036854775807*n < 9223372036854775807*n + 1"))._show(), "a{n} where 0 <= 0\n");
    expectEqual(patternOf(Pattern::compile("a{n}", "(0-1) - (0-9223372036854775807-1) >= n"))._show(), "a{n} where n - 9223372036854775807 <= 0\n");
    expectEqual(patternOf(Pattern::compile("a{n}", "n >= 0-9223372036854775807-1"))._show(), "a{n} where -n - 9223372036854775808 <= 0\n");
    expectEqual(patternOf(Pattern::compile("a{n}", "n % 9223372036854775807 == 2")).accepts("aa"), true);
    expectRefusal({"a{n}", "n % 0 == 0"}, "condition, column 5", "the right side of `%` must be a positive integer constant");
    expectRefusal({"a{n}", "0 % 0 == 0"}, "condition, column 5", "the right side of `%` must be a positive integer constant");
    expectRefusal({"a{n}", "n % (0-3) == 0"}, "condition, column 5", "the right side of `%` must be a positive integer constant");
}

TEST_CASE(hostileMatchThatLeavesTheRangeThrowsAndLeavesThePatternUsable)
{
    const Pattern product = patternOf(Pattern::compile("a{n}b{9223372036854775807*n}"));
    expectTrue(product.accepts("") && !product.accepts("ab"), "a product that stays in range is computed");
    expectTrue(throwsExactly<std::overflow_error>([&] { (void)product.accepts("aabb"); }), "twice the largest integer does not fit");
    expectTrue(product.accepts("") && !product.accepts("ab"), "and the pattern answers as before");

    const Pattern edge = patternOf(Pattern::compile("a{n}b{m}", "n + m >= 0-9223372036854775807-1"));
    expectTrue(throwsExactly<std::overflow_error>([&] { (void)edge.accepts("a"); }), "a sum below the smallest integer does not fit either");
    expectTrue(patternOf(Pattern::compile("a{n}", "n >= 0-9223372036854775807-1")).accepts("a"), "a comparison with a number that no value of the variable changes is not computed");
    expectTrue(!patternOf(Pattern::compile("a{n}b{m}", "1000003*n == 999983*m + 1")).accepts("ab"), "large coefficients are no trouble once the word gives the values");
}

// ─── Examples of what nobody can list ────────────────────────────────────────

TEST_CASE(hostileNumberOfExamplesEndsInAListOrInARefusal)
{
    constexpr std::size_t asManyAsThereCanBe = std::numeric_limits<std::size_t>::max();
    expectEqual(compiled("[a-z]{2}").generate(asManyAsThereCanBe).size(), std::size_t{26 * 26});
    expectEqual(compiled("[a-z]{2}").generate(asManyAsThereCanBe, 1).size(), std::size_t{26 * 26});
    constexpr std::size_t fewSteps = 3'000'000;
    for (const char* expression : {"[\\u{0}-\\u{FFFF}]{2}", "....................a"}) {
        const KernelPattern tooManyWords = kernelOf(expression);
        expectTrue(throwsExactly<WordsOutOfReach>([&] { (void)firstWordsOfRule(tooManyWords, tooManyWords.startRule, asManyAsThereCanBe, fewSteps); }), "the words are counted before they fill the memory");
    }
}

TEST_CASE(hostileExamplesOfRulesWithThousandsOfVariablesOrBranches)
{
    for (const std::uint64_t seed : {0ULL, 1ULL}) {
        expectEqual(patternOf(Pattern::compile(numbered("a{v", "}", 2000), "v3 < v17")).generate(3, seed).size(), std::size_t{3});
        expectEqual(patternOf(Pattern::compile(numbered("a{v", "}", 5000))).generate(3, seed).size(), std::size_t{3});
        expectTrue(patternOf(Pattern::compile(repeated("[]x|", 5000) + "a|b")).generate(5, seed).size() == 2, "two branches out of five thousand have a word");
    }
}

TEST_CASE(hostileCountsInExamplesAreRefusedOrWritten)
{
    const Pattern product = patternOf(Pattern::compile("a{n}b{9223372036854775807*n}"));
    expectTrue(product.generate(1) == std::vector<std::string>{""}, "zero times the largest integer");
    expectTrue(throwsExactly<std::overflow_error>([&] { (void)product.generate(3); }), "twice the largest integer does not fit");
    const KernelPattern longest = kernelOf({"a{n}", "n == 9223372036854775807"});
    constexpr std::size_t fewSteps = 1'000'000;
    expectTrue(throwsExactly<WordsOutOfReach>([&] { (void)firstWordsOfRule(longest, longest.startRule, 1, fewSteps); }), "a word that no memory can hold");
}

// ─── Texts far larger or deeper than a rule written by hand ──────────────────

TEST_CASE(hostileSizesAreCompiledWithoutASpecialCase)
{
    constexpr std::size_t large = 20'000;
    const auto compiles = [](const std::string& expression, const std::string& condition = "") {
        const Pattern pattern = patternOf(Pattern::compile(expression, condition));
        return pattern.show().size() >= expression.size() && !pattern._show().empty();
    };
    expectTrue(compiles(repeated("a", 5 * large)), "a long literal");
    expectTrue(compiles(repeated("a", large, "|")), "many branches");
    expectTrue(compiles(repeated("(a)", large)), "many groups");
    expectTrue(compiles(repeated("a*", large)), "many loops, each a rule of its own");
    expectTrue(compiles(repeated("a{n}", large)), "one variable many times");
    expectTrue(compiles(numbered("a{v", "}", large)), "many variables");
    expectTrue(compiles(numbered("a{v", "}", 150), numbered("v", " <= 3", 150, " and ")), "many variables, each in the condition");
    expectTrue(compiles(numbered("a{v", "}", 2 * large), numbered("v", " <= 3", 2 * large, " and ")), "so many that a comparison cannot afford to mention them all");
    expectTrue(compiles("[" + repeated("ab", large) + "]"), "a set that repeats its characters");
    expectTrue(compiles(repeated("\\u{41}\\w", large)), "many escapes");
    expectTrue(compiles("a{n}", repeated("n >= 0", large, " and ")), "many conjuncts");
    expectTrue(compiles("a{n}", repeated("n == 7", large, " or ")), "many disjuncts");
    expectTrue(compiles("a{n}", "0" + repeated(" <= n", large)), "a long chain of comparisons");
    expectTrue(compiles(repeated("(", 9) + "a" + repeated("){1000}", 9)), "nine counts of a thousand, one inside the other");

    std::string separateCharacters = "[";
    for (std::size_t index = 0; index < large; ++index) {
        appendUtf8(separateCharacters, static_cast<char32_t>(0x10000 + 2 * ((index * 7919 + 13) % large)));
    }
    const Pattern manyRanges = patternOf(Pattern::compile(separateCharacters + "]"));
    expectTrue(manyRanges.accepts("\xF0\x90\x80\x80") && !manyRanges.accepts("\xF0\x90\x80\x81"), "a set of many characters that do not touch, in any order");
}

namespace {

// Does the work for two sizes and compares the times, so that the speed of the machine does not count. For 64 times as
// many rules, the time is 60 to 300 times as long when it follows their number, the larger tables being slower to
// reach, and more than 4000 times as long when each rule is compared with the others.
template <class Work>
void expectTheTimeToFollowTheNumberOfRules(const Work& work, std::source_location location = std::source_location::current())
{
    constexpr std::size_t many = 160'000;
    constexpr std::size_t few = many / 64;
    constexpr double mostTimesAsLong = 1024;
    const auto secondsFor = [&](std::size_t count) {
        const auto start = std::chrono::steady_clock::now();
        work(count);
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    };
    const double secondsForFew = std::min({secondsFor(few), secondsFor(few), secondsFor(few)});
    const double secondsForMany = secondsFor(many);
    expectTrue(secondsForMany < mostTimesAsLong * secondsForFew,
        std::format("{} rules took {:.4f} s and {} rules took {:.4f} s: the time must follow the number of rules, not its square", few, secondsForFew, many, secondsForMany), location);
}

}

// Some rules are given twice. They are removed from the first one to the last in one Rules, from the last to the first
// in the other.
TEST_CASE(hostileNumberOfRulesIsGivenAndRemovedWithoutLookingAtEachOther)
{
    expectTheTimeToFollowTheNumberOfRules([](std::size_t count) {
        std::deque<Rule> rules;
        Rules emptiedFromTheFirst("Root", "x");
        Rules emptiedFromTheLast("Root", "x");
        for (std::size_t number = 0; number < count; ++number) {
            emptiedFromTheFirst.add(rules.emplace_back(std::format("R{}", number), "y"), rules.front());
            emptiedFromTheLast.add(rules.back());
        }
        std::size_t removedCount = 0;
        for (const Rule& rule : rules) {
            removedCount += emptiedFromTheFirst.remove(rule);
        }
        for (const Rule& rule : rules | std::views::reverse) {
            removedCount += emptiedFromTheLast.remove(rule, rule);
        }
        expectEqual(removedCount, 2 * count);
    });
}

// The Rules live on: their family grows by one for each of them, which must not move the others.
TEST_CASE(hostileNumberOfRulesGivenTheSameRuleIsTiedWithoutLookingAtEachOther)
{
    expectTheTimeToFollowTheNumberOfRules([](std::size_t count) {
        const Rule word("Word", "x");
        std::vector<Rules> lines;
        for (std::size_t number = 0; number < count; ++number) {
            lines.emplace_back("Line", "<Word>", word);
        }
        expectTrue(patternOf(Pattern::compile(lines.back())).accepts("x"), "the last one calls the rule that all were given");
    });
}

// Every rule of a circle is needed as long as the program holds one of them.
TEST_CASE(hostileNumberOfRulesInACircleIsLetGoWithoutLookingAtEachOther)
{
    expectTheTimeToFollowTheNumberOfRules([](std::size_t count) {
        std::deque<Rules> circle;
        for (std::size_t link = 0; link < count; ++link) {
            circle.emplace_back(std::format("R{}", link), std::format("<R{}>?x", (link + 1) % count));
        }
        for (std::size_t link = 0; link < count; ++link) {
            circle[link].add(circle[(link + 1) % count]);
        }
        const Rules last = std::move(circle.back());
        while (!circle.empty()) {
            circle.pop_front();
        }
        expectEqual(last.sourcesOfTheTree().size(), count);
    });
}

TEST_CASE(hostileNumberOfSharedNamesIsRefusedWithoutLookingAtEachOther)
{
    expectTheTimeToFollowTheNumberOfRules([](std::size_t count) {
        Rules root("Root", "x");
        for (std::size_t number = 0; number < count; ++number) {
            root.add(Rule(std::format("R{}", number / 2), "y"));
        }
        const Diagnostics refusals = refusalsOf(Pattern::compile(root));
        expectTrue(refusals[0].message == "rule Root is given two rules named R0: <R0> could be either"
                && refusals[maximumDiagnosticsKept].message == std::format("only the first 100 errors are shown, out of {}", count / 2),
            "each name that leads to two rules is refused once");
    });
}

TEST_CASE(hostileDepthIsRefusedAtTheLimitWhateverMakesIt)
{
    constexpr std::string_view tooDeep = "this is nested more than 256 levels deep";
    expectTrue(patternOf(Pattern::compile(repeated("(", 256) + "a" + repeated(")", 256))).accepts("a"), "256 parentheses");
    for (const std::size_t depth : {std::size_t{257}, std::size_t{100'000}}) {
        expectRefusal(repeated("(", depth) + "a" + repeated(")", depth), "expression, column 257", tooDeep);
        expectRefusal(repeated("(", depth), "expression, column 257", tooDeep);
        expectRefusal({"a{n}", repeated("(", depth) + "n < 3" + repeated(")", depth)}, "condition, column 257", tooDeep);
        expectRefusal({"a{n}", repeated("-", depth) + "n <= 0"}, "condition, column 257", tooDeep);
        expectRefusal({"a{n}", repeated("not ", depth) + "n < 0"}, "condition, column 1025", tooDeep);
        expectRefusal({"a{n}", repeated("n", depth, " + ") + " >= 0"}, "condition, column 1", tooDeep);
        expectRefusal({"a{n}", "n" + repeated(" % 7", depth) + " == 0"}, "condition, column 1", tooDeep);
    }
    expectEqual(patternOf(Pattern::compile("a{n}", repeated("n", 255, " + ") + " >= 0"))._show(), "a{n} where -255*n <= 0\n");
    expectRefusal({"a{n}", repeated("n", 256, " + ") + " >= 0"}, "condition, column 1", tooDeep);
    expectRefusal(repeated(")", 100'000), "expression, column 1", "this `)` closes nothing");
    expectRefusal(repeated("[", 100'000), "expression, column 1", "this character set is not closed by `]`");
    expectRefusal("a" + repeated("{", 100'000), "expression, column 3", "this character has no meaning in a count");
    expectRefusal("(((a{n}b){10}){10}){11}", "expression, column 1", "copies of a body that is already 100 copies");
    expectTrue(Pattern::compile("(((a{n}b){10}){10}){10}").has_value(), "a thousand copies in all are written out");
}

// The same condition is a calculation for some values and leaves the range for others: it is never taken for true or false.
TEST_CASE(hostileFactorOfAVariableNeverGivesAWrongAnswer)
{
    const Pattern pattern = patternOf(Pattern::compile("a{n}", "4611686018427387904*n <= 5 or n == 7"));
    for (std::size_t length = 0; length < 12; ++length) {
        const std::string word(length, 'a');
        const bool leavesTheRangeOfIntegers = length >= 2 && length < 7;
        expectTrue(leavesTheRangeOfIntegers ? throwsExactly<std::overflow_error>([&] { (void)pattern.accepts(word); }) : pattern.accepts(word) == (length == 0 || length == 7),
            std::format("{} letters are judged, or refused with a reason", length));
    }
}

// What two branches begin with is looked at down to its last parts: each one once, and not twice as many times at each level.
TEST_CASE(hostileDepthOfWhatTwoBranchesBeginWithIsNoTrouble)
{
    constexpr std::size_t depth = 120;
    const Rule deep("Deep", repeated("a(", depth) + "b" + repeated("|c)", depth));
    const Pattern pattern = patternOf(Pattern::compile(Rules("S", "<Deep>|<Deep>d", deep)));
    expectTrue(pattern.accepts(repeated("a", depth) + "b") && pattern.accepts("aacd") && !pattern.accepts("aabd"), "every level is there");
}

TEST_CASE(hostileRefusalOfAHugeTextStaysShort)
{
    const std::string manyCalls = repeated("<Missing>", 100'000);
    const Diagnostics refusals = refusalsOf(Pattern::compile(manyCalls));
    expectEqual(refusals.size(), maximumDiagnosticsKept + 1);
    expectEqual(refusals[maximumDiagnosticsKept].message, "only the first 100 errors are shown, out of 100000");
    expectEqual(refusals.placeOf(refusals[maximumDiagnosticsKept]), "");
    for (std::size_t index = 0; index < maximumDiagnosticsKept; ++index) {
        expectTrue(refusals.placeOf(refusals[index]) == std::format("expression, column {}", 9 * index + 1), "the refusals that are kept are the first ones of the text");
    }
    const std::string printed = std::format("{}", refusals);
    expectTrue(printed.size() < 50'000 && canBePrinted(printed), std::format("the refusals of a text of 900000 characters take {} bytes", printed.size()));
}

TEST_CASE(hostileCountOfRefusalsOrWarningsIsKeptUpToItsLimit)
{
    for (const std::size_t count : {maximumDiagnosticsKept - 1, maximumDiagnosticsKept, maximumDiagnosticsKept + 1, 5 * maximumDiagnosticsKept}) {
        const Diagnostics refusals = refusalsOf(Pattern::compile(repeated("<Missing>", count)));
        const bool isCut = count > maximumDiagnosticsKept;
        expectEqual(refusals.size(), isCut ? maximumDiagnosticsKept + 1 : count);
        expectTrue(refusals[0].message.starts_with("rule Missing is not defined") && refusals[std::min(count, maximumDiagnosticsKept) - 1].message.starts_with("rule Missing is not defined"),
            "the refusals up to the limit are kept as they are");
        if (isCut) {
            expectEqual(refusals[maximumDiagnosticsKept].message, std::format("only the first 100 errors are shown, out of {}", count));
        }

        std::deque<Rule> neverCalled;
        Rules root("Root", "x");
        for (std::size_t number = 0; number < count; ++number) {
            root.add(neverCalled.emplace_back(std::format("R{}", number), "y"));
        }
        const Pattern pattern = patternOf(Pattern::compile(root));
        expectTrue(pattern.accepts("x") && !pattern.accepts("y"), "warnings left out change nothing to the pattern");
        expectEqual(pattern.warnings().size(), isCut ? maximumDiagnosticsKept + 1 : count);
        expectEqual(pattern.warnings()[0].message, "rule R0 is never used: Root is given it and never calls it");
        if (isCut) {
            expectEqual(pattern.warnings()[maximumDiagnosticsKept].message, std::format("only the first 100 warnings are shown, out of {}", count));
            expectTrue(std::format("{}", pattern.warnings()).ends_with(std::format(": warning: only the first 100 warnings are shown, out of {}\n", count)), "the last line says how many there were");
        }
    }
}

// ─── Words ───────────────────────────────────────────────────────────────────

TEST_CASE(hostileWordsThatAreNotMadeOfCharactersBelongToNoLanguage)
{
    const Pattern anything = patternOf(Pattern::compile(".*"));
    const Pattern notA = patternOf(Pattern::compile("[^a]"));
    for (const std::string_view bytes : {"\xFF"sv, "a\x80"sv, "\xC0\x80"sv, "\xED\xA0\x80"sv, "\xF4\x90\x80\x80"sv, "\xE2\x82"sv, "ab\xC3"sv}) {
        expectTrue(!anything.accepts(bytes) && !notA.accepts(bytes), std::format("bytes that are not UTF-8: {}", quotedInAMessage(bytes)));
    }
    for (const char32_t notACharacter : {char32_t{0xD800}, char32_t{0xDFFF}, char32_t{0x110000}, char32_t{0x7FFFFFFF}, char32_t{0xFFFFFFFF}}) {
        const std::u32string word(1, notACharacter);
        expectTrue(!anything.accepts(word) && !notA.accepts(word), std::format("{:X} is not a character", static_cast<std::uint32_t>(notACharacter)));
    }
    for (const char32_t character : {U'\0', char32_t{0xD7FF}, char32_t{0xE000}, char32_t{0xFFFF}, char32_t{0x10FFFF}}) {
        const std::u32string word(1, character);
        expectTrue(anything.accepts(word) && notA.accepts(word), std::format("{:X} is a character", static_cast<std::uint32_t>(character)));
    }
    expectTrue(anything.accepts("") && anything.accepts("\0"sv) && !notA.accepts(""), "the empty word and a NUL");
}

TEST_CASE(hostileNumberOfRulesNeverCalledCostsNothingToAWord)
{
    Rules root("Root", "x");
    for (std::size_t number = 0; number < 20'000; ++number) {
        root.add(Rule(std::format("R{}", number), "y"));
    }
    const Pattern pattern = patternOf(Pattern::compile(root));
    expectTrue(pattern.accepts("x") && !pattern.accepts(std::string(3000, 'x')), "a table of the spans of this word for each of the rules would take 22 GB");
}

TEST_CASE(hostileNestingOfLongConcatenationsDoesNotExhaustTheStack)
{
    for (const std::size_t partCount : {std::size_t{16}, std::size_t{64}, std::size_t{65}}) {
        const std::string groups = repeated("(" + repeated("()", partCount - 1), 250) + "a?" + repeated(")", 250);
        const Pattern pattern = patternOf(Pattern::compile(groups));
        expectTrue(pattern.accepts("") && pattern.accepts("a") && !pattern.accepts("aa"), std::format("250 groups of {} parts, one inside the other", partCount));
    }
}

TEST_CASE(hostileLengthOfACommonBeginningDoesNotExhaustTheStack)
{
    const std::string beginning(20'000, 'a');
    const Pattern pattern = patternOf(Pattern::compile(beginning + "b|" + beginning + "c|" + beginning));
    expectTrue(pattern.accepts(beginning) && pattern.accepts(beginning + "b") && pattern.accepts(beginning + "c") && !pattern.accepts(beginning + "a"), "three branches that begin with twenty thousand letters");
}

TEST_CASE(hostileNumberOfAlikeBranchesCostsNothingToAWord)
{
    const std::string word(100'000, 'a');
    for (const char* branch : {"a*b", "(a|b)*", "a*a*", "a*(()|c)"}) {
        const Pattern pattern = patternOf(Pattern::compile(repeated(std::string(branch) + "|", 20'000) + "a*"));
        expectTrue(pattern.accepts(word) && !pattern.accepts(word + "d"), std::format("twenty thousand times {}", branch));
    }
    std::string longerAndLonger = "a";
    for (std::size_t length = 2; length <= 1000; ++length) {
        longerAndLonger += "|" + std::string(length, 'a');
    }
    const Pattern pattern = patternOf(Pattern::compile(longerAndLonger));
    expectTrue(pattern.accepts(std::string(1000, 'a')) && pattern.accepts("a") && !pattern.accepts("") && !pattern.accepts(std::string(1001, 'a')), "each branch begins with the one before it");
}

TEST_CASE(hostileNumberOfWaysToCallItselfIsCompiledAndRead)
{
    std::string operators;
    for (std::size_t number = 0; number < 3000; ++number) {
        operators += std::format("<E>o{};<E>|", number);
    }
    const Pattern expression = patternOf(Pattern::compile(Rule("E", operators + "x")));
    expectTrue(expression.accepts("xo1;xo2999;xo77;x") && !expression.accepts("xo1;xo3000;x"), "three thousand operators");
    const std::string longOperator(20'000, 'o');
    const Pattern sum = patternOf(Pattern::compile(Rule("E", "(<E>" + longOperator + ")+<E>|x")));
    expectTrue(sum.accepts("x" + longOperator + "x" + longOperator + "x") && !sum.accepts("x" + longOperator + "ox"), "one operator of twenty thousand letters, written twice in the steps");
}

// Each call leaves other steps to its caller: there would be as many forms of the rule as there are calls.
TEST_CASE(hostileNumberOfKindsOfCallsIsCompiledAndRead)
{
    std::string operators;
    for (std::size_t number = 0; number < 1000; ++number) {
        operators += std::format("<E>o{0};<E>p{0};<E>|", number);
    }
    const Pattern threeByThree = patternOf(Pattern::compile(Rule("E", operators + "x")));
    expectTrue(threeByThree.accepts("xo1;xo999;xp999;xp1;x") && !threeByThree.accepts("xo1;xo999;xp1;xp999;x"), "a thousand pairs of operators");
    std::string lengths;
    for (std::size_t length = 1; length <= 40; ++length) {
        lengths += std::format("<E>(,<E>){{{}}};|", length);
    }
    const Pattern lists = patternOf(Pattern::compile(Rule("E", lengths + "x")));
    expectTrue(lists.accepts("x,x;,x,x;") && !lists.accepts("x,x") && lists.accepts("x" + repeated(",x", 40) + ";") && !lists.accepts("x" + repeated(",x", 41) + ";"), "lists of forty lengths");
    const Pattern oneList = patternOf(Pattern::compile(Rule("E", "<E>" + repeated(",<E>", 2000) + "|x")));
    expectTrue(oneList.accepts("x" + repeated(",x", 2000)) && !oneList.accepts("x" + repeated(",x", 1999)), "two thousand calls one after the other");
    expectTrue(patternOf(Pattern::compile(Rule("E", repeated("(<E>|a)?", 60) + "a"))).accepts("aaaa"), "sixty calls that may all be missing");
}

TEST_CASE(hostileLengthOfAWordIsNoLimit)
{
    const std::string word(2'000'000, 'x');
    expectTrue(patternOf(Pattern::compile(".*")).accepts(word) && !patternOf(Pattern::compile("[^y]*z")).accepts(word), "two million letters");
}

// ─── Any bytes ───────────────────────────────────────────────────────────────

namespace {

constexpr std::string_view soundExpressions[] = {"a{n}b{n}c{n}", R"(\(<S>\)<S>|())", "a{n}b{m}a{p}", "(a|b)*c{2,5}", R"([a-z0-9_]+\.[^\n]*)", "a{n}b{2*n+1}(c|d){n%3}",
    R"(\u{1F600}{n}\d\w\s[^\S\n]\D\W)", "<A>(,<A>)*", "(a{n}b){3}", "[]|x?y+", "a{3,}b{,4}c{2}", R"(\[<S>*\])"};
constexpr std::string_view soundConditions[] = {"", "", "", "", "n >= 0", "n < 5 or n > 7", "p == n + m", "n < m and m <= 2*n + 3", "n % 3 == 1 or not (m > 4)", "1 <= n < 8",
    "2*(n - 1) >= m - 3", "n != m"};
constexpr std::string_view damagingPieces[] = {"(", ")", "[", "]", "{", "}", "<", ">", "|", "*", "+", "?", "\\", "^", "$", ".", "-", ",", "n", "m", "A", "S", "0", "9", "\\u{", "\\d",
    "\\S", "{n}", "{2,}", "()", " ", "\n", "\t", "\u00E9", "\U0001F600", "%", "==", "<=", "and", "or", "not", "where", "9223372036854775807"};

template <std::size_t count>
std::string oneOf(RepeatableRandom& random, const std::string_view (&choices)[count])
{
    return std::string(choices[random.below(static_cast<std::uint32_t>(count))]);
}

std::string anyBytes(RepeatableRandom& random)
{
    std::string bytes;
    for (int length = random.between(0, 24); length > 0; --length) {
        bytes.push_back(static_cast<char>(random.below(256)));
    }
    return bytes;
}

// The text with a few bytes removed, replaced or added, some of them pieces of the notation.
std::string damaged(RepeatableRandom& random, std::string text)
{
    for (int change = random.oneTimeIn(3) ? random.between(2, 3) : random.between(0, 1); change > 0; --change) {
        const std::size_t position = random.below(static_cast<std::uint32_t>(text.size() + 1));
        switch (random.oneTimeIn(2) ? 2 : random.below(4)) {
        case 0: text.erase(position, 1 + random.below(3)); break;
        case 1: text.insert(position, 1, static_cast<char>(random.below(256))); break;
        case 2: text.insert(position, oneOf(random, damagingPieces)); break;
        default: text.insert(position, text.substr(random.below(static_cast<std::uint32_t>(text.size() + 1)), random.below(8))); break;
        }
    }
    return text;
}

// The texts of the rules, to tell in a message which ones a test was about.
std::string quotedTextsOf(std::span<const RuleSource> rules)
{
    std::string texts;
    for (const RuleSource& rule : rules) {
        texts += std::format("\n    \"{}\": expression \"{}\", condition \"{}\"", quotedInAMessage(rule.name, 200), quotedInAMessage(rule.expression, 200), quotedInAMessage(rule.condition, 200));
    }
    return texts;
}

std::string_view textOf(const RuleSource& rule, RulePart part)
{
    switch (part) {
    case RulePart::Name: return rule.name;
    case RulePart::Expression: return rule.expression;
    case RulePart::Condition: return rule.condition;
    }
    std::unreachable();
}

// Each diagnostic stands in the text that it is about, or right after it, and they come in the order of the texts.
void expectSoundPlaces(const Diagnostics& diagnostics, std::span<const RuleSource> rules, const std::string& description)
{
    std::tuple<std::uint32_t, RulePart, std::size_t> placeBefore{0, RulePart::Name, 0};
    for (const Diagnostic& diagnostic : diagnostics) {
        const SourceSpan& span = diagnostic.span;
        expectTrue(span.rule < rules.size() && span.begin <= span.end && span.end <= textOf(rules[span.rule], span.part).size() + 1, "a diagnostic stands in the text it is about: " + description);
        const std::tuple place(span.rule, span.part, span.begin);
        expectTrue(placeBefore <= place, "the diagnostics come in reading order: " + description);
        placeBefore = place;
    }
}

void expectASoundRefusal(const Diagnostics& refusals, std::span<const RuleSource> rules, const std::string& description)
{
    const std::string printed = std::format("{}", refusals);
    expectTrue(!refusals.empty() && canBePrinted(printed) && printed.size() < 2000 * refusals.size(), "a refusal gives reasons that can be printed: " + description);
    expectTrue(std::ranges::none_of(refusals, [](const Diagnostic& refusal) { return refusal.message.empty(); }), "each refusal says why: " + description);
    expectSoundPlaces(refusals, rules, description);
}

// It gives the answer of accepts, in a text that can be printed.
void expectASoundExplanation(const Pattern& pattern, std::string_view word, const std::string& description)
{
    try {
        const bool isAccepted = pattern.accepts(word);
        const std::string explanation = pattern.explain(word);
        expectTrue(canBePrinted(explanation) && explanation.starts_with(isAccepted ? "accepted\n" : "refused at "), std::format("an answer can be explained: \"{}\", {}", quotedInAMessage(word), description));
    } catch (const SolverLimitExceeded&) {
    } catch (const std::overflow_error&) {
    }
}

constexpr std::string_view wordsToAskAbout[] = {"", "a", "ab", "aabbcc", "()", "abc_1.x", "\xF0\x9F\x98\x80", "\xFF", "a\nb\0"sv};

void expectASoundPattern(const Pattern& pattern, std::string_view wordToExplain, std::span<const RuleSource> rules, const std::string& description)
{
    expectTrue(decodeUtf8(pattern.show()).has_value() && canBePrinted(pattern._show()) && canBePrinted(std::format("{}", pattern.warnings())),
        "a pattern, its kernel and its warnings can be shown: " + description);
    expectSoundPlaces(pattern.warnings(), rules, description);
    for (const std::string_view word : wordsToAskAbout) {
        try {
            (void)pattern.accepts(word);
        } catch (const SolverLimitExceeded&) {
        } catch (const std::overflow_error&) {
        }
    }
    expectASoundExplanation(pattern, wordToExplain, description);
}

}

TEST_CASE(hostileBytesOfAnyKindGetAPatternOrRefusalsThatCanBePrinted)
{
    RepeatableRandom random(20261221);
    const Rule given("A", "a{k}", "k % 2 == 1");
    int compiledCount = 0;
    int refusedCount = 0;
    for (int trial = 0; trial < 20'000; ++trial) {
        const std::string expression = random.oneTimeIn(10) ? anyBytes(random) : damaged(random, random.oneTimeIn(3) ? oneOf(random, soundExpressions) + oneOf(random, soundExpressions) : oneOf(random, soundExpressions));
        const std::string condition = random.oneTimeIn(10) ? anyBytes(random) : random.oneTimeIn(2) ? oneOf(random, soundConditions) : damaged(random, oneOf(random, soundConditions));
        const Rules rules(Rule("S", expression, condition), given);
        const std::vector<RuleSource> sources = rules.sourcesOfTheTree();
        const std::expected<Pattern, Diagnostics> compilation = Pattern::compile(rules);
        if (compilation) {
            ++compiledCount;
            expectASoundPattern(*compilation, oneOf(random, wordsToAskAbout), sources, quotedTextsOf(sources));
        } else {
            ++refusedCount;
            expectASoundRefusal(compilation.error(), sources, quotedTextsOf(sources));
        }
    }
    expectTrue(compiledCount > 1000 && refusedCount > 5000, std::format("the damaged texts hold patterns and refused texts ({} and {})", compiledCount, refusedCount));
}

namespace {

constexpr std::string_view soundNames[] = {"A", "S", "A", "S", "B", "C", "Word"};

// One to four rules, each given about half of them. Some share a name, and some have one that is refused.
std::vector<Rules> damagedRulesThatCallEachOther(RepeatableRandom& random)
{
    const auto sometimesDamaged = [&](std::string sound) { return random.oneTimeIn(3) ? damaged(random, std::move(sound)) : sound; };
    std::vector<Rules> rules;
    for (int ruleCount = random.between(1, 4); ruleCount > 0; --ruleCount) {
        const std::string name = random.oneTimeIn(12) ? damaged(random, "A") : oneOf(random, soundNames);
        rules.emplace_back(Rule(name, sometimesDamaged(oneOf(random, soundExpressions)), sometimesDamaged(oneOf(random, soundConditions))));
    }
    for (Rules& calling : rules) {
        for (const Rules& given : rules) {
            if (random.oneTimeIn(2)) {
                calling.add(given);
            }
        }
    }
    return rules;
}

std::vector<Diagnostic> mistakesOfNotationIn(std::span<const RuleSource> rules)
{
    const std::expected<PatternSyntax, std::vector<Diagnostic>> syntax = parseRules(rules);
    std::vector<Diagnostic> mistakes = syntax ? std::vector<Diagnostic>{} : syntax.error();
    std::erase_if(mistakes, [](const Diagnostic& mistake) { return mistake.span.part == RulePart::Name; });
    return mistakes;
}

// The same, from an expression or a condition at a time that is read with nothing else.
std::vector<Diagnostic> mistakesOfNotationOfEachTextAlone(std::span<const RuleSource> rules)
{
    std::vector<Diagnostic> mistakes;
    for (std::uint32_t rule = 0; rule < rules.size(); ++rule) {
        const RuleSource expressionAlone{"", rules[rule].expression, ""};
        const RuleSource conditionAlone{"", "x", rules[rule].condition};
        for (const RuleSource& alone : {expressionAlone, conditionAlone}) {
            for (Diagnostic& mistake : mistakesOfNotationIn(std::span(&alone, 1))) {
                mistake.span.rule = rule;
                mistakes.push_back(std::move(mistake));
            }
        }
    }
    return mistakes;
}

}

TEST_CASE(hostileRulesTogetherAreToldWhatEachTextIsToldAlone)
{
    RepeatableRandom random(20261223);
    int compiledCount = 0;
    int severalTextsCount = 0;
    for (int trial = 0; trial < 10'000; ++trial) {
        const std::vector<Rules> rules = damagedRulesThatCallEachOther(random);
        const std::vector<RuleSource> sources = rules.front().sourcesOfTheTree();
        const std::vector<Diagnostic> mistakes = mistakesOfNotationIn(sources);
        expectTrue(std::ranges::equal(mistakes, mistakesOfNotationOfEachTextAlone(sources), [](const Diagnostic& together, const Diagnostic& alone) {
            return together.span == alone.span && together.message == alone.message;
        }), "each text is told its first mistake, whatever the others hold:" + quotedTextsOf(sources));
        severalTextsCount += mistakes.size() > 1 ? 1 : 0;
        const std::expected<Pattern, Diagnostics> compilation = Pattern::compile(rules.front());
        if (compilation) {
            ++compiledCount;
            expectASoundPattern(*compilation, oneOf(random, wordsToAskAbout), sources, quotedTextsOf(sources));
        } else {
            expectASoundRefusal(compilation.error(), sources, quotedTextsOf(sources));
        }
    }
    expectTrue(compiledCount > 1000 && severalTextsCount > 1000, std::format("there are patterns, and rules with several mistakes ({} and {})", compiledCount, severalTextsCount));
}

// ─── Kernels built by hand ───────────────────────────────────────────────────

namespace {

constexpr std::uint32_t farAway = std::numeric_limits<std::uint32_t>::max();

// Mostly an index below the count, which is what a well-formed kernel holds; now and then one that is not.
std::uint32_t almostAlwaysBelow(RepeatableRandom& random, std::size_t count)
{
    switch (random.below(120)) {
    case 0: return farAway;
    case 1: return static_cast<std::uint32_t>(count);
    case 2: return static_cast<std::uint32_t>(count + 1 + random.below(5));
    default: return count == 0 ? 0 : random.below(static_cast<std::uint32_t>(count));
    }
}

LinearExpression anyLinearExpression(RepeatableRandom& random)
{
    constexpr Integer edges[] = {std::numeric_limits<Integer>::min(), std::numeric_limits<Integer>::max(), std::numeric_limits<Integer>::min() + 1};
    const auto anyNumber = [&] { return random.oneTimeIn(8) ? edges[random.below(3)] : Integer{random.between(-5, 5)}; };
    LinearExpression expression;
    expression.constant = anyNumber();
    for (VariableIndex variable = 0; variable < 3; ++variable) {
        if (random.oneTimeIn(2)) {
            continue;
        }
        const Integer coefficient = anyNumber();
        expression.scaledVariables.push_back({random.oneTimeIn(40) ? almostAlwaysBelow(random, 3) : variable, coefficient == 0 && !random.oneTimeIn(20) ? 1 : coefficient});
    }
    return expression;
}

// A kernel whose references are right most of the time: to an earlier expression, to a rule or a variable that exists.
KernelPattern almostWellFormedKernel(RepeatableRandom& random)
{
    KernelPattern kernel;
    const std::size_t expressionCount = 1 + random.below(8);
    const std::size_t conditionCount = 1 + random.below(6);
    const std::size_t ruleCount = random.oneTimeIn(30) ? 0 : 1 + random.below(3);
    for (std::size_t expression = 0; expression < expressionCount; ++expression) {
        const auto anyPart = [&] { return almostAlwaysBelow(random, random.oneTimeIn(60) ? expressionCount : expression); };
        std::vector<ExpressionIndex> parts;
        for (int part = random.between(0, 3); part > 0; --part) {
            parts.push_back(anyPart());
        }
        switch (random.below(5)) {
        case 0: kernel.expressions.emplace_back(OneCharacter{random.oneTimeIn(3) ? CharacterSet::none() : CharacterSet::ofCharacter(U'a')}); break;
        case 1: kernel.expressions.emplace_back(Concatenation{parts}); break;
        case 2: kernel.expressions.emplace_back(Alternative{parts}); break;
        case 3: kernel.expressions.emplace_back(RuleCall{almostAlwaysBelow(random, ruleCount)}); break;
        default: kernel.expressions.emplace_back(BoundRepetition{anyPart(), almostAlwaysBelow(random, 3)}); break;
        }
    }
    for (std::size_t condition = 0; condition < conditionCount; ++condition) {
        const auto anyOperand = [&] { return almostAlwaysBelow(random, random.oneTimeIn(60) ? conditionCount : condition); };
        std::vector<ConditionIndex> operands;
        for (int operand = random.between(0, 3); operand > 0; --operand) {
            operands.push_back(anyOperand());
        }
        switch (random.below(4)) {
        case 0: kernel.conditions.emplace_back(AtMostZero{anyLinearExpression(random)}); break;
        case 1: kernel.conditions.emplace_back(Conjunction{operands}); break;
        case 2: kernel.conditions.emplace_back(Disjunction{operands}); break;
        default: kernel.conditions.emplace_back(Negation{anyOperand()}); break;
        }
    }
    for (std::size_t rule = 0; rule < ruleCount; ++rule) {
        KernelRule& added = kernel.rules.emplace_back();
        added.name = random.oneTimeIn(40) ? "Same" : std::format("R{}", rule);
        added.body = almostAlwaysBelow(random, expressionCount);
        added.condition = almostAlwaysBelow(random, conditionCount);
        for (int variable = random.oneTimeIn(8) ? random.between(0, 2) : 3; variable > 0; --variable) {
            added.variableNames.push_back(std::format("v{}", variable));
        }
    }
    kernel.startRule = almostAlwaysBelow(random, ruleCount);
    return kernel;
}

// Nothing when a condition is beyond the solver.
template <class Question>
std::optional<bool> answerWithinReachOf(const Question& question)
{
    try {
        return question();
    } catch (const SolverLimitExceeded&) {
        return std::nullopt;
    } catch (const std::overflow_error&) {
        return std::nullopt;
    }
}

}

TEST_CASE(hostileKernelIsEitherRefusedByTheCheckerOrSafeToUse)
{
    RepeatableRandom random(20261222);
    int wellFormedCount = 0;
    int illFormedCount = 0;
    for (int trial = 0; trial < 20'000; ++trial) {
        const KernelPattern kernel = almostWellFormedKernel(random);
        if (!wellFormednessViolations(kernel).empty()) {
            ++illFormedCount;
            continue;
        }
        ++wellFormedCount;
        expectTrue(canBePrinted(describeKernelPattern(kernel)), "a kernel that the checker accepts can be shown");
        for (const RuleWithoutWord& found : rulesThatMatchNoWord(kernel)) {
            expectTrue(found.rule < kernel.rules.size(), "the analysis names rules of the kernel");
        }
        const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
        for (const std::u32string_view word : {U""sv, U"a"sv, U"aaa"sv}) {
            const std::optional<bool> answer = answerWithinReachOf([&] { return WordReader(steps).accepts(word); });
            const std::optional<bool> answerOfTheReference = answerWithinReachOf([&] { return wordBelongsToRule(kernel, kernel.startRule, word); });
            const std::optional<bool> answerExplained = answerWithinReachOf([&] { return explanationOf(word, kernel, kernel.startRule).isAccepted; });
            expectTrue(!answer || !answerOfTheReference || *answer == *answerOfTheReference, "the two recognizers agree on\n" + describeKernelPattern(kernel));
            expectTrue(!answer || !answerExplained || *answer == *answerExplained, "the explanation gives the same answer on\n" + describeKernelPattern(kernel));
        }
    }
    expectTrue(wellFormedCount > 1000 && illFormedCount > 5000, std::format("the random kernels hold well-formed ones and others ({} and {})", wellFormedCount, illFormedCount));
}

TEST_CASE(hostileSolverQuestionAboutAVariableWithoutAllowedValuesIsRefused)
{
    KernelPattern pattern;
    const ConditionIndex mentionsTheThirdVariable = pattern.add(AtMostZero{LinearExpression{0, {{2, 1}}}});
    const ValuationBox boxOfTwoVariables(2);
    expectTrue(throwsExactly<std::out_of_range>([&] { (void)conditionHasSolution(pattern, mentionsTheThirdVariable, boxOfTwoVariables); }),
        "a condition on a variable that the box does not hold is not answered");
}
