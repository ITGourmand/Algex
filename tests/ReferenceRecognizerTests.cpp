#include "Algex/Algex.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::expectAccepted;
using PatternTesting::expectRefused;
using PatternTesting::RepeatableRandom;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

// Compares the recognizer with the equations applied directly, on every word over the alphabet up to maximumLength.
// maximumValue must be large enough for the pattern: no valuation with a larger value may be needed for these words.
void expectTheSameLanguageAsTheEquations(std::string_view patternSource, std::u32string_view alphabet, std::size_t maximumLength, Integer maximumValue,
    std::source_location location = std::source_location::current())
{
    const Pattern pattern = compiled(patternSource, location);
    const KernelPattern& kernel = pattern.kernel();
    const LanguageEnumeration::EquationsAppliedDirectly equations(kernel, alphabet, maximumLength, maximumValue);
    for (RuleIndex rule = 0; rule < kernel.rules.size(); ++rule) {
        for (const std::u32string& word : LanguageEnumeration::everyWordUpTo(alphabet, maximumLength)) {
            const bool expected = equations.languageOf(rule).contains(word);
            const bool actual = pattern.ruleAccepts(rule, word);
            if (actual != expected) {
                throw Testing::FailedExpectation{std::format("rule {} of\n{}{} \"{}\", and the equations say the opposite", kernel.rules[rule].name, pattern.describeKernel(),
                                                     actual ? "accepts" : "refuses", encodeUtf8(word)),
                    location};
            }
        }
    }
}

// Writes patterns whose every feature the equations can follow with values up to the length of the word: the bodies
// counted by a variable always take at least one character.
class RandomPatternWriter {
public:
    explicit RandomPatternWriter(RepeatableRandom& randomSource)
        : random(randomSource)
    {
    }

    std::string writePattern()
    {
        ruleCount = random.between(1, 3);
        std::string source;
        for (int rule = 0; rule < ruleCount; ++rule) {
            source += std::format("R{} = {}\n", rule, writeRule());
        }
        return source;
    }

private:
    std::string writeLetters()
    {
        constexpr std::string_view choices[] = {"'a'", "'b'", "[ab]", "'ab'", "'ba'"};
        return std::string(choices[random.below(5)]);
    }

    std::string writeExpressionWithoutVariable(int depth)
    {
        switch (random.below(depth == 0 ? 5 : 13)) {
        case 0: return "'a'";
        case 1: return "'b'";
        case 2: return "[ab]";
        case 3: return "''";
        case 4: return std::format("R{}", random.below(static_cast<std::uint32_t>(ruleCount)));
        case 5: return std::format("({} {})", writeExpressionWithoutVariable(depth - 1), writeExpressionWithoutVariable(depth - 1));
        case 6: return std::format("({} | {})", writeExpressionWithoutVariable(depth - 1), writeExpressionWithoutVariable(depth - 1));
        case 7: return writeExpressionWithoutVariable(depth - 1) + "*";
        case 8: return writeExpressionWithoutVariable(depth - 1) + "+";
        case 9: return writeExpressionWithoutVariable(depth - 1) + "?";
        case 10: return writeExpressionWithoutVariable(depth - 1) + "{2}";
        case 11: return writeExpressionWithoutVariable(depth - 1) + "{1,2}";
        default: return writeExpressionWithoutVariable(depth - 1) + "{,2}";
        }
    }

    std::string writeRule()
    {
        std::vector<std::string> variablesBoundOnEveryPath;
        bool hasGeneratedVariables = false;
        const auto bind = [&](const std::string& variable) {
            if (std::ranges::find(variablesBoundOnEveryPath, variable) == variablesBoundOnEveryPath.end()) {
                variablesBoundOnEveryPath.push_back(variable);
            }
        };
        std::string rule;
        const int itemCount = random.between(1, 4);
        for (int item = 0; item < itemCount; ++item) {
            const std::string variable = random.oneTimeIn(2) ? "x" : "y";
            switch (random.below(7)) {
            case 0:
            case 1:
            case 2: rule += writeExpressionWithoutVariable(2); break;
            case 3:
                rule += std::format("{}{{{}}}", writeLetters(), variable);
                bind(variable);
                break;
            case 4:
                rule += std::format("({0}{{{2}}} | {1}{{{2}}} {0})", writeLetters(), writeLetters(), variable);
                bind(variable);
                break;
            case 5: rule += std::format("({}{{{}}} | {})", writeLetters(), variable, writeLetters()); break;
            default:
                if (variablesBoundOnEveryPath.empty() || hasGeneratedVariables) {
                    rule += writeExpressionWithoutVariable(1);
                } else {
                    const std::string& counted = variablesBoundOnEveryPath[random.below(static_cast<std::uint32_t>(variablesBoundOnEveryPath.size()))];
                    rule += std::format("{}{{{}}}", writeLetters(), random.oneTimeIn(2) ? counted + "+1" : "2*" + counted);
                    hasGeneratedVariables = true;
                }
                break;
            }
            rule += " ";
        }
        if (!variablesBoundOnEveryPath.empty() && random.oneTimeIn(2)) {
            rule += "where " + writeCondition(variablesBoundOnEveryPath, 2, hasGeneratedVariables);
        }
        return rule;
    }

    std::string writeCondition(const std::vector<std::string>& variables, int depth, bool& hasGeneratedVariables)
    {
        const auto anyVariable = [&] { return variables[random.below(static_cast<std::uint32_t>(variables.size()))]; };
        constexpr std::string_view comparators[] = {"==", "!=", "<", "<=", ">", ">="};
        const std::string_view comparator = comparators[random.below(6)];
        if (depth > 0 && random.oneTimeIn(3)) {
            switch (random.below(3)) {
            case 0: return std::format("({} and {})", writeCondition(variables, depth - 1, hasGeneratedVariables), writeCondition(variables, depth - 1, hasGeneratedVariables));
            case 1: return std::format("({} or {})", writeCondition(variables, depth - 1, hasGeneratedVariables), writeCondition(variables, depth - 1, hasGeneratedVariables));
            default: return std::format("not ({})", writeCondition(variables, depth - 1, hasGeneratedVariables));
            }
        }
        switch (random.below(5)) {
        case 0: return std::format("{} {} {}", anyVariable(), comparator, random.between(0, 3));
        case 1: return std::format("{} {} {} + {}", anyVariable(), comparator, anyVariable(), random.between(0, 2));
        case 2: return std::format("2*{} {} {} - {}", anyVariable(), comparator, anyVariable(), random.between(0, 2));
        case 3: return std::format("{} + {} {} {}", anyVariable(), anyVariable(), comparator, random.between(0, 4));
        default:
            if (hasGeneratedVariables) {
                return std::format("{} {} {}", anyVariable(), comparator, anyVariable());
            }
            hasGeneratedVariables = true;
            return std::format("({} - {}) % {} == {}", anyVariable(), random.oneTimeIn(2) ? anyVariable() : "0", random.between(2, 3), random.between(0, 1));
        }
    }

    RepeatableRandom& random;
    int ruleCount = 1;
};

}

// ─── The three examples of the specification ─────────────────────────────────

TEST_CASE(recognizerAcceptsBalancedParentheses)
{
    constexpr std::string_view balanced = "S = '(' S ')' S | ''";
    expectAccepted(balanced, {"", "()", "(())", "()()", "(())()", "((()())())()"});
    expectRefused(balanced, {"(", ")", ")(", "(()", "())", "(()))(", "a", "(a)"});
}

TEST_CASE(recognizerAcceptsThreeBlocksOfTheSameLength)
{
    constexpr std::string_view sameLength = "ABC = 'a'{n} 'b'{n} 'c'{n}";
    expectAccepted(sameLength, {"", "abc", "aabbcc", "aaaabbbbcccc"});
    expectRefused(sameLength, {"a", "ab", "aabbc", "abbcc", "aabcc", "abcabc", "cba", "aabbccc", "acb"});
}

TEST_CASE(recognizerAcceptsALastBlockAsLongAsTheFirstTwoTogether)
{
    constexpr std::string_view sum = "SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m";
    expectAccepted(sum, {"", "aa", "ba", "aabaaa", "abbaaa", "bbaa", "aaaa"});
    expectRefused(sum, {"a", "aaa", "ab", "aabaa", "aabaaaa", "abab", "b"});
}

TEST_CASE(recognizerAgreesThatTheSumExampleIsContextFree)
{
    const Pattern withCondition = compiled("SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m");
    const Pattern withRecursionOnly = compiled("SUM = 'a' SUM 'a' | T  T = 'b' T 'a' | ''");
    for (const std::u32string& word : LanguageEnumeration::everyWordUpTo(U"ab", 9)) {
        expectTrue(withCondition.accepts(word) == withRecursionOnly.accepts(word), std::format("both patterns agree on \"{}\"", encodeUtf8(word)));
    }
}

TEST_CASE(recognizerAcceptsCrossedDependencies)
{
    constexpr std::string_view crossed = "X = 'a'{n} 'b'{m} 'c'{n} 'd'{m}";
    expectAccepted(crossed, {"", "ac", "bd", "aabccd", "abbcdd"});
    expectRefused(crossed, {"aabcdd", "abcdd", "abdc", "ad"});
}

// ─── What the semantics fixes ────────────────────────────────────────────────

TEST_CASE(recognizerGuessesTheValuationInsteadOfMeasuringIt)
{
    expectAccepted("A = 'a'{n} 'a'{m} where m == n + 2", {"aa", "aaaa", "aaaaaa"});
    expectRefused("A = 'a'{n} 'a'{m} where m == n + 2", {"", "a", "aaa"});
    expectAccepted("A = [ab]{n} 'b'{m} [ab]{n} where m >= 1", {"b", "aba", "abb", "bbb", "abbba", "abbab"});
    expectRefused("A = [ab]{n} 'b'{m} [ab]{n} where m >= 1", {"", "a", "aa", "aaa", "ababb"});
}

TEST_CASE(recognizerGivesEachCallItsOwnValuation)
{
    constexpr std::string_view lines = "Lines = Line*  Line = 'a'{n} 'b'{n} ';'";
    expectAccepted(lines, {"", ";", "ab;", "ab;aabb;", "ab;aabb;;", "aabb;ab;aaabbb;"});
    expectRefused(lines, {"ab", "aab;", "ab;abb;", "ab;;a;"});
    expectAccepted("Twice = Block Block  Block = 'a'{n} 'b'{n}", {"abaabb", "aabbab", "", "ab"});
    expectAccepted("Twice = Block Block  Block = 'a'{n} 'b'{n}", {"abab"});
    expectRefused("Twice = Block Block  Block = 'a'{n} 'b'{n}", {"aab", "b", "abb", "ababb"});
}

TEST_CASE(recognizerKeepsOneValuePerVariableInsideARule)
{
    expectAccepted("A = ('a'{n} 'b'){3}", {"bbb", "ababab", "aabaabaab"});
    expectRefused("A = ('a'{n} 'b'){3}", {"abaabab", "abab", "aabab"});
    expectAccepted("A = ('a'{n} 'b'){1,3} 'c'{n}", {"b", "abc", "ababc", "aabaabaabcc"});
    expectRefused("A = ('a'{n} 'b'){1,3} 'c'{n}", {"", "ababababc", "abaabc", "abcc"});
    expectAccepted("A = ('a'{n} | 'b'{n} 'x') 'c'{n}", {"", "aacc", "bbxcc", "x"});
    expectRefused("A = ('a'{n} | 'b'{n} 'x') 'c'{n}", {"aac", "bbxc", "bx"});
}

TEST_CASE(recognizerLeavesAVariableFreeOnAPathThatDoesNotBindIt)
{
    expectAccepted("A = ('a'{n} | 'x') 'c'{n}", {"x", "xc", "xccc", "aacc", ""});
    expectRefused("A = ('a'{n} | 'x') 'c'{n}", {"c", "acc", "aac", "xa"});
}

TEST_CASE(recognizerCountsTurnsThatTakeNoCharacter)
{
    expectAccepted("A = ('a'?){n} where n == 3", {"", "a", "aa", "aaa"});
    expectRefused("A = ('a'?){n} where n == 3", {"aaaa", "b"});
    expectAccepted("A = ('a' | ''){n} 'b'{m} where n == m", {"", "b", "ab", "abb", "aabb", "bbb"});
    expectRefused("A = ('a' | ''){n} 'b'{m} where n == m", {"a", "aab", "ba"});
    expectAccepted("A = (('a' 'a')?){n} 'b'{n}", {"", "b", "aab", "aabb", "aaaabb", "bb"});
    expectRefused("A = (('a' 'a')?){n} 'b'{n}", {"aa", "ab", "aaaab"});
}

TEST_CASE(recognizerGivesTheEmptyWordToZeroTurnsOfAnything)
{
    expectAccepted("A = []{n}", {""});
    expectRefused("A = []{n}", {"a"});
    expectAccepted("A = []* 'a'", {"a"});
    expectRefused("A = []+ 'a'", {"a", ""});
    expectAccepted("A = 'x'{n} 'a' where n == 0", {"a"});
    expectRefused("A = 'x'{n} 'a' where n == 0", {"xa"});
    expectRefused("A = 'a' []", {"a", ""});
    expectAccepted("A = 'a' | []", {"a"});
}

TEST_CASE(recognizerKeepsVariablesInTheNaturalNumbers)
{
    expectAccepted("A = 'a'{n} 'b'{m} 'c'{p} where p == n - m", {"", "ac", "aabc", "ab", "aaabcc"});
    expectRefused("A = 'a'{n} 'b'{m} 'c'{p} where p == n - m", {"b", "abb", "abc", "bc"});
    expectRefused("A = 'a'{n} where n < 0", {"", "a"});
}

TEST_CASE(recognizerHandlesLeftRecursionAndCycles)
{
    expectAccepted("S = S 'a' | 'b'", {"b", "ba", "baaa"});
    expectRefused("S = S 'a' | 'b'", {"", "a", "ab", "bb"});
    expectRefused("S = S", {"", "a"});
    expectAccepted("S = S | 'a'", {"a"});
    expectAccepted("S = S S | 'a' | ''", {"", "a", "aaaa"});
    expectAccepted("A = B 'x' | 'a'  B = A | B", {"a", "ax", "axxx"});
    expectRefused("A = B 'x' | 'a'  B = A | B", {"", "x", "xa"});
    expectAccepted("E = E '+' T | T  T = T '*' F | F  F = '(' E ')' | [0-9]", {"1", "1+2*3", "(1+2)*3", "((7))"});
    expectRefused("E = E '+' T | T  T = T '*' F | F  F = '(' E ')' | [0-9]", {"", "1+", "*1", "(1+2", "12"});
}

TEST_CASE(recognizerHandlesLoopsOverTheEmptyWord)
{
    expectAccepted("A = (''*)* 'a'", {"a"});
    expectAccepted("A = ('a'?)* 'b'", {"b", "aab"});
    expectAccepted("A = ('a'* 'b'*)* 'c'", {"c", "abbac"});
    expectAccepted("A = (B)*  B = '' | 'a' B", {"", "aaa"});
    expectAccepted("A = B{n} 'c'{n}  B = 'a'?", {"", "c", "ac", "acc", "aacc"});
    expectRefused("A = B{n} 'c'{n}  B = 'a'?", {"a", "aac"});
}

// ─── Sugar ───────────────────────────────────────────────────────────────────

TEST_CASE(recognizerFollowsTheClassicQuantifiers)
{
    expectAccepted("A = 'a'* 'b'+ 'c'?", {"b", "ab", "aabbc", "bc"});
    expectRefused("A = 'a'* 'b'+ 'c'?", {"", "a", "ac", "bcc", "ba"});
    expectAccepted("A = 'ab'{2} 'c'{1,3} 'd'{,2} 'e'{2,}", {"ababcee", "ababcccddeee"});
    expectRefused("A = 'ab'{2} 'c'{1,3} 'd'{,2} 'e'{2,}", {"abcee", "ababee", "ababccccee", "ababcddde", "ababce"});
    expectAccepted("A = ('a' | 'b' 'c')* 'd'", {"d", "ad", "bcd", "abcabcd"});
    expectRefused("A = ('a' | 'b' 'c')* 'd'", {"bd", "acd", "abc"});
    expectAccepted("A = 'a'{0} 'b'", {"b"});
    expectRefused("A = 'a'{0} 'b'", {"ab"});
}

TEST_CASE(recognizerFollowsComputedCounts)
{
    expectAccepted("A = 'a'{n} 'b'{2*n+1}", {"b", "abbb", "aabbbbb"});
    expectRefused("A = 'a'{n} 'b'{2*n+1}", {"", "ab", "abb", "aabbbb"});
    expectAccepted("A = 'a'{n} 'b'{n,} 'c'{,n}", {"", "ab", "abbbc", "aabbcc", "aabb"});
    expectRefused("A = 'a'{n} 'b'{n,} 'c'{,n}", {"a", "aab", "abcc", "c"});
    expectAccepted("A = 'a'{n} 'b'{n,2*n}", {"", "ab", "abb", "aabbb"});
    expectRefused("A = 'a'{n} 'b'{n,2*n}", {"b", "abbb", "aab"});
    expectAccepted("A = 'a'{n} 'b'{n-2}", {"aa", "aaab", "aaaabb"});
    expectRefused("A = 'a'{n} 'b'{n-2}", {"", "a", "aab", "ab"});
}

TEST_CASE(recognizerFollowsRemainders)
{
    expectAccepted("A = 'a'{n} where n % 3 == 1", {"a", "aaaa", "aaaaaaa"});
    expectRefused("A = 'a'{n} where n % 3 == 1", {"", "aa", "aaa", "aaaaa"});
    expectAccepted("A = 'a'{n} 'b'{m} where (n - m) % 2 == 0", {"", "ab", "aabb", "abbb", "bb"});
    expectRefused("A = 'a'{n} 'b'{m} where (n - m) % 2 == 0", {"a", "abb", "b"});
    expectAccepted("A = 'a'{n} 'b'{m} where n % 2 == m % 3", {"", "ab", "bbb", "abbbb", "aabbb"});
    expectRefused("A = 'a'{n} 'b'{m} where n % 2 == m % 3", {"a", "b", "bb", "aab"});
}

TEST_CASE(recognizerFollowsConnectives)
{
    constexpr std::string_view pattern = "A = 'a'{n} 'b'{m} where (n == 1 or n == 2) and not (m == n) and m <= 3";
    expectAccepted(pattern, {"a", "abb", "abbb", "aa", "aab", "aabbb"});
    expectRefused(pattern, {"", "ab", "aabb", "b", "aaab", "abbbb"});
    expectAccepted("A = 'a'{n} where 2 <= n < 5", {"aa", "aaa", "aaaa"});
    expectRefused("A = 'a'{n} where 2 <= n < 5", {"a", "aaaaa"});
}

TEST_CASE(recognizerGivesAParenthesizedScopeItsOwnValuation)
{
    expectAccepted("A = ('a'{n} 'b'{n} where n >= 1)*", {"", "ab", "abaabb", "aabbab"});
    expectRefused("A = ('a'{n} 'b'{n} where n >= 1)*", {"a", "aab", "abb", "ba"});
    expectAccepted("A = ('a'{n} where n >= 3) | 'x'", {"x", "aaa", "aaaa"});
    expectRefused("A = ('a'{n} where n >= 3) | 'x'", {"", "a", "aa", "xa"});
}

TEST_CASE(recognizerFollowsAVariableDeclaredOnTheEmptyWord)
{
    expectAccepted("A = ''{q} 'a'{2*q}", {"", "aa", "aaaa"});
    expectRefused("A = ''{q} 'a'{2*q}", {"a", "aaa"});
    expectAccepted("A = ''{h} ''{k} 'a'{n} where n == 3*h + 5*k", {"", "aaa", "aaaaa", "aaaaaaaa", "aaaaaaaaaaa"});
    expectRefused("A = ''{h} ''{k} 'a'{n} where n == 3*h + 5*k", {"a", "aa", "aaaa", "aaaaaaa"});
}

// ─── Characters ──────────────────────────────────────────────────────────────

TEST_CASE(recognizerReadsWordsCharacterByCharacter)
{
    expectAccepted("A = [\u00E0-\u00FC]{n} '\u20AC'{n}", {"", "\u00E9\u20AC", "\u00E9\u00E8\u20AC\u20AC"});
    expectRefused("A = [\u00E0-\u00FC]{n} '\u20AC'{n}", {"\u00E9", "e\u20AC", "\u00E9\u20AC\u20AC"});
    expectAccepted("A = .{n} where n == 2", {"ab", "\u00E9\U0001F600", "\n\n"});
    expectRefused("A = .{n} where n == 2", {"a", "\u00E9", "abc"});
    expectAccepted(R"(A = '\u{1F600}' [^a] '\n')", {"\U0001F600b\n", "\U0001F600\U0001F600\n"});
    expectRefused(R"(A = '\u{1F600}' [^a] '\n')", {"\U0001F600a\n"});
}

TEST_CASE(recognizerRefusesWordsThatAreNotUtf8)
{
    const Pattern anything = compiled("A = .*");
    expectTrue(anything.accepts("abc") && anything.accepts(""), "every word is accepted");
    expectTrue(!anything.accepts(std::string_view("a\xFF")) && !anything.accepts(std::string_view("\xC3")), "bytes that are not UTF-8 form no word");
}

TEST_CASE(recognizerAnswersForAnyRule)
{
    const Pattern pattern = compiled("Lines = Line*  Line = 'a'{n} 'b'{n} ';'");
    const RuleIndex line = *pattern.kernel().indexOfRuleNamed("Line");
    expectTrue(pattern.ruleAccepts(line, U"aabb;") && !pattern.ruleAccepts(line, U"aabb;ab;") && pattern.accepts(U"aabb;ab;"), "one line, then two");
}

// ─── Large values ────────────────────────────────────────────────────────────

TEST_CASE(recognizerFindsValuesFarAboveTheLengthOfTheWord)
{
    expectAccepted("A = ('a'?){n} where n == 1000000", {"", "a", "aaa"});
    expectAccepted("A = ('a'?){n} 'b' where n % 1000 == 999 and n > 5000", {"b", "aab"});
    expectAccepted("A = ''{q} 'a'{n} where n + 1000000 == q", {"", "aa"});
    expectRefused("A = ''{q} 'a'{n} where n == q + 1000000", {"", "aa"});
    expectRefused("A = 'a'{1000000}", {"", "aaa"});
    expectAccepted("A = ('a'?){1000000}", {"", "aaa"});
    expectAccepted("A = ('a'?){n} 'b'{m} where n == 2*m + 7", {"", "b", "aaaaaaaaab", "abb"});
    expectRefused("A = ('a'?){n} 'b'{m} where n == 2*m + 7", {"aaaaaaaa", "aaaaaaaaaab"});
}

// ─── Limits ──────────────────────────────────────────────────────────────────

TEST_CASE(recognizerRefusesToStartOnAWordTooLongForIt)
{
    const Pattern pattern = compiled("A = 'a'*");
    expectTrue(pattern.accepts(std::u32string(300, U'a')), "three hundred characters are within reach");
    bool isRefused = false;
    try {
        static_cast<void>(pattern.accepts(std::u32string(6000, U'a')));
    } catch (const WordTooLongForTheReferenceRecognizer& refusal) {
        isRefused = std::string_view(refusal.what()).contains("a word of 6000 characters is too long");
    }
    expectTrue(isRefused, "six thousand characters are refused before any work");

    // 65536 positions: their count squared is 2^32, which a 32-bit size wraps to zero.
    bool isRefusedWhereSizesAreThirtyTwoBits = false;
    try {
        static_cast<void>(pattern.accepts(std::u32string(65535, U'a')));
    } catch (const WordTooLongForTheReferenceRecognizer&) {
        isRefusedWhereSizesAreThirtyTwoBits = true;
    }
    expectTrue(isRefusedWhereSizesAreThirtyTwoBits, "a length whose number of spans overflows 32 bits is refused too");

    const Pattern longText = compiled("A = '" + std::string(1000, 'a') + "'");
    expectTrue(!longText.accepts("aa"), "a pattern with many parts answers on a short word");
    bool isRefusedForItsParts = false;
    try {
        static_cast<void>(longText.accepts(std::u32string(200, U'a')));
    } catch (const WordTooLongForTheReferenceRecognizer&) {
        isRefusedForItsParts = true;
    }
    expectTrue(isRefusedForItsParts, "and is refused on a word that its number of parts makes too long");
}

TEST_CASE(recognizerFollowsAConcatenationOfAnyLength)
{
    std::string manyEmptyWords = "A = ";
    for (int item = 0; item < 20000; ++item) {
        manyEmptyWords += "'' ";
    }
    expectAccepted(manyEmptyWords + "'a'{n}", {"", "aaa"});
    expectRefused(manyEmptyWords + "'a'{n}", {"b"});

    std::string longText;
    for (int pair = 0; pair < 35; ++pair) {
        longText += "ab";
    }
    const Pattern pattern = compiled("A = '" + longText + "' 'c'{n}");
    expectTrue(pattern.accepts(longText) && pattern.accepts(longText + "cc"), "a text of seventy characters matches itself");
    expectTrue(!pattern.accepts(longText.substr(1)) && !pattern.accepts(longText.substr(0, 69)) && !pattern.accepts(longText + "a"), "and nothing shorter or longer");

    const Pattern copies = compiled("A = ('a'{n}){70} 'c'{n}");
    const std::string seventyLetters(70, 'a');
    expectTrue(copies.accepts(seventyLetters + "c") && copies.accepts(""), "seventy copies share one count");
    expectTrue(!copies.accepts("c") && !copies.accepts("aac") && !copies.accepts(seventyLetters.substr(0, 35) + "c"), "and only one");
}

// ─── Against the equations applied directly ──────────────────────────────────

TEST_CASE(recognizerAgreesWithTheEquationsOnWrittenPatterns)
{
    expectTheSameLanguageAsTheEquations("S = '(' S ')' S | ''", U"()", 8, 0);
    expectTheSameLanguageAsTheEquations("ABC = 'a'{n} 'b'{n} 'c'{n}", U"abc", 6, 6);
    expectTheSameLanguageAsTheEquations("SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m", U"ab", 7, 7);
    expectTheSameLanguageAsTheEquations("A = ('a'* 'b')* | [ab]{n} 'a'{n}", U"ab", 6, 6);
    expectTheSameLanguageAsTheEquations("A = ('a'{n} | 'b') 'c'{n} 'a'?", U"abc", 5, 5);
    expectTheSameLanguageAsTheEquations("A = ('a'?){n} 'b'{m} where n == m + 1", U"ab", 5, 6);
    expectTheSameLanguageAsTheEquations("Rows = Row*  Row = 'a'{n} 'b'{n} ';'", U"ab;", 6, 6);
    expectTheSameLanguageAsTheEquations("S = S 'a' | 'b' | S S", U"ab", 6, 0);
    expectTheSameLanguageAsTheEquations("A = ('a'{n} 'b'){2} 'a'{m} where m != n and n + m <= 3", U"ab", 7, 7);
    expectTheSameLanguageAsTheEquations("A = 'a'{n} 'b'{m} where n % 2 == m % 3 or n > m + 1", U"ab", 4, 4);
    expectTheSameLanguageAsTheEquations("A = B{k} 'c'{k} A?  B = 'a' B? | C  C = 'b'{n} 'a'{n+1}", U"abc", 5, 5);
    expectTheSameLanguageAsTheEquations("A = ('a'{n} 'b'{n} where n >= 1)* ('b'{n} where n % 2 == 1)?", U"ab", 6, 6);
    expectTheSameLanguageAsTheEquations("A = ''{q} 'a'{n} 'b'{2*q} where n <= q", U"ab", 6, 6);
    expectTheSameLanguageAsTheEquations("A = 'b'{n} [ab]{n,} 'a'{,n} 'b'{n,2*n}", U"ab", 5, 5);
    expectTheSameLanguageAsTheEquations("A = ('ab' | 'a' | ''){n} 'b'{m} where n <= m", U"ab", 6, 6);
    expectTheSameLanguageAsTheEquations("A = B{n} 'a'{n}  B = 'b' B | ''", U"ab", 6, 6);
    expectTheSameLanguageAsTheEquations("A = ('ab' | 'aba'){n} ('a' | 'ba'){m} where n == m", U"ab", 8, 8);
    expectTheSameLanguageAsTheEquations("A = B{n} 'b'{m} where m + 1 >= n  B = A 'a' | ''", U"ab", 5, 6);
}

TEST_CASE(recognizerAgreesWithTheEquationsOnRandomPatterns)
{
    constexpr std::size_t maximumLength = 4;
    RepeatableRandom random(18122026);
    RandomPatternWriter writer(random);
    int comparedPatternCount = 0;
    int patternWithVariableCount = 0;
    for (int trial = 0; trial < 400; ++trial) {
        const std::string source = writer.writePattern();
        const auto pattern = Pattern::compile(source);
        if (!pattern) {
            continue;
        }
        ++comparedPatternCount;
        patternWithVariableCount += source.contains('{') && (source.contains("{x}") || source.contains("{y}")) ? 1 : 0;
        expectTheSameLanguageAsTheEquations(source, U"ab", maximumLength, static_cast<Integer>(maximumLength));
    }
    expectTrue(comparedPatternCount > 300, std::format("most random patterns compile ({} of 400)", comparedPatternCount));
    expectTrue(patternWithVariableCount > 150, std::format("many of them count with variables ({})", patternWithVariableCount));
}
