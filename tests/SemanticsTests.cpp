#include "Algex/Algex.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"

#include <format>
#include <string>
#include <string_view>

// What each construction means, on words worked out by hand (docs/engine.md). Every answer is asked twice: to the
// reader, through Pattern::accepts, and to the reference recognizer.

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::expectAccepted;
using PatternTesting::expectRefused;
using PatternTesting::repeated;
using PatternTesting::TestedRules;
using Testing::expectTrue;

// ─── The three examples of the specification ─────────────────────────────────

TEST_CASE(recognizerAcceptsBalancedParentheses)
{
    const TestedRules balanced{{"S", R"(\(<S>\)<S>|())"}};
    expectAccepted(balanced, {"", "()", "(())", "()()", "(())()", "((()())())()"});
    expectRefused(balanced, {"(", ")", ")(", "(()", "())", "(()))(", "a", "(a)"});
}

TEST_CASE(recognizerAcceptsThreeBlocksOfTheSameLength)
{
    const TestedRules sameLength = "a{n}b{n}c{n}";
    expectAccepted(sameLength, {"", "abc", "aabbcc", "aaaabbbbcccc"});
    expectRefused(sameLength, {"a", "ab", "aabbc", "abbcc", "aabcc", "abcabc", "cba", "aabbccc", "acb"});
}

TEST_CASE(recognizerAcceptsALastBlockAsLongAsTheFirstTwoTogether)
{
    const TestedRules sum{"a{n}b{m}a{p}", "p == n + m"};
    expectAccepted(sum, {"", "aa", "ba", "aabaaa", "abbaaa", "bbaa", "aaaa"});
    expectRefused(sum, {"a", "aaa", "ab", "aabaa", "aabaaaa", "abab", "b"});
}

TEST_CASE(recognizerAgreesThatTheSumExampleIsContextFree)
{
    const Pattern withCondition = compiled({"a{n}b{m}a{p}", "p == n + m"});
    const Pattern withRecursionOnly = compiled({{"SUM", "a<SUM>a|<T>"}, {"T", "b<T>a|()"}});
    for (const std::u32string& word : LanguageEnumeration::everyWordUpTo(U"ab", 9)) {
        expectTrue(withCondition.accepts(word) == withRecursionOnly.accepts(word), std::format("both patterns agree on \"{}\"", encodeUtf8(word)));
    }
}

TEST_CASE(recognizerAcceptsCrossedDependencies)
{
    const TestedRules crossed = "a{n}b{m}c{n}d{m}";
    expectAccepted(crossed, {"", "ac", "bd", "aabccd", "abbcdd"});
    expectRefused(crossed, {"aabcdd", "abcdd", "abdc", "ad"});
}

// ─── What the semantics fixes ────────────────────────────────────────────────

TEST_CASE(recognizerGuessesTheValuationInsteadOfMeasuringIt)
{
    expectAccepted({"a{n}a{m}", "m == n + 2"}, {"aa", "aaaa", "aaaaaa"});
    expectRefused({"a{n}a{m}", "m == n + 2"}, {"", "a", "aaa"});
    expectAccepted({"[ab]{n}b{m}[ab]{n}", "m >= 1"}, {"b", "aba", "abb", "bbb", "abbba", "abbab"});
    expectRefused({"[ab]{n}b{m}[ab]{n}", "m >= 1"}, {"", "a", "aa", "aaa", "ababb"});
}

TEST_CASE(recognizerGivesEachCallItsOwnValuation)
{
    const TestedRules lines{{"Lines", "<Line>*"}, {"Line", "a{n}b{n};"}};
    expectAccepted(lines, {"", ";", "ab;", "ab;aabb;", "ab;aabb;;", "aabb;ab;aaabbb;"});
    expectRefused(lines, {"ab", "aab;", "ab;abb;", "ab;;a;"});
    expectAccepted({{"Twice", "<Block><Block>"}, {"Block", "a{n}b{n}"}}, {"abaabb", "aabbab", "", "ab"});
    expectAccepted({{"Twice", "<Block><Block>"}, {"Block", "a{n}b{n}"}}, {"abab"});
    expectRefused({{"Twice", "<Block><Block>"}, {"Block", "a{n}b{n}"}}, {"aab", "b", "abb", "ababb"});
}

TEST_CASE(recognizerKeepsOneValuePerVariableInsideARule)
{
    expectAccepted("(a{n}b){3}", {"bbb", "ababab", "aabaabaab"});
    expectRefused("(a{n}b){3}", {"abaabab", "abab", "aabab"});
    expectAccepted("(a{n}b){1,3}c{n}", {"b", "abc", "ababc", "aabaabaabcc"});
    expectRefused("(a{n}b){1,3}c{n}", {"", "ababababc", "abaabc", "abcc"});
    expectAccepted("(a{n}|b{n}x)c{n}", {"", "aacc", "bbxcc", "x"});
    expectRefused("(a{n}|b{n}x)c{n}", {"aac", "bbxc", "bx"});
    expectAccepted({"a{n}b|a{n}c{n}", "n >= 2"}, {"aab", "aacc"});
    expectRefused({"a{n}b|a{n}c{n}", "n >= 2"}, {"ab", "ac", "aac"});

    const TestedRules rowsOfOneSize{{"Table", "(<Cell>{c}<Last>){3}"}, {"Cell", R"(\w+,)"}, {"Last", R"(\w+\n)"}};
    expectAccepted(rowsOfOneSize, {"a,b,c\nd,e,f\ng,h,i\n", "a,b\nc,d\ne,f\n", "a\nb\nc\n"});
    expectRefused(rowsOfOneSize, {"a,b\nc\ne,f\n", "a,b\nc,d\n"});
}

TEST_CASE(recognizerLeavesAVariableFreeOnAPathThatDoesNotBindIt)
{
    expectAccepted("(a{n}|x)c{n}", {"x", "xc", "xccc", "aacc", ""});
    expectRefused("(a{n}|x)c{n}", {"c", "acc", "aac", "xa"});
}

TEST_CASE(recognizerCountsTurnsThatTakeNoCharacter)
{
    expectAccepted({"(a?){n}", "n == 3"}, {"", "a", "aa", "aaa"});
    expectRefused({"(a?){n}", "n == 3"}, {"aaaa", "b"});
    expectAccepted({"(a|()){n}b{m}", "n == m"}, {"", "b", "ab", "abb", "aabb", "bbb"});
    expectRefused({"(a|()){n}b{m}", "n == m"}, {"a", "aab", "ba"});
    expectAccepted("((aa)?){n}b{n}", {"", "b", "aab", "aabb", "aaaabb", "bb"});
    expectRefused("((aa)?){n}b{n}", {"aa", "ab", "aaaab"});
}

TEST_CASE(recognizerGivesTheEmptyWordToZeroTurnsOfAnything)
{
    expectAccepted("[]{n}", {""});
    expectRefused("[]{n}", {"a"});
    expectAccepted("[]*a", {"a"});
    expectRefused("[]+a", {"a", ""});
    expectAccepted({"x{n}a", "n == 0"}, {"a"});
    expectRefused({"x{n}a", "n == 0"}, {"xa"});
    expectRefused("a[]", {"a", ""});
    expectAccepted("a|[]", {"a"});
}

TEST_CASE(recognizerKeepsVariablesInTheNaturalNumbers)
{
    expectAccepted({"a{n}b{m}c{p}", "p == n - m"}, {"", "ac", "aabc", "ab", "aaabcc"});
    expectRefused({"a{n}b{m}c{p}", "p == n - m"}, {"b", "abb", "abc", "bc"});
    expectRefused({"a{n}", "n < 0"}, {"", "a"});
}

TEST_CASE(recognizerHandlesLeftRecursionAndCycles)
{
    expectAccepted({{"S", "<S>a|b"}}, {"b", "ba", "baaa"});
    expectRefused({{"S", "<S>a|b"}}, {"", "a", "ab", "bb"});
    expectRefused({{"S", "<S>"}}, {"", "a"});
    expectAccepted({{"S", "<S>|a"}}, {"a"});
    expectAccepted({{"S", "<S><S>|a|()"}}, {"", "a", "aaaa"});
    expectAccepted({{"A", "<B>x|a"}, {"B", "<A>|<B>"}}, {"a", "ax", "axxx"});
    expectRefused({{"A", "<B>x|a"}, {"B", "<A>|<B>"}}, {"", "x", "xa"});
    expectAccepted({{"E", R"(<E>\+<T>|<T>)"}, {"T", R"(<T>\*<F>|<F>)"}, {"F", R"(\(<E>\)|[0-9])"}}, {"1", "1+2*3", "(1+2)*3", "((7))"});
    expectRefused({{"E", R"(<E>\+<T>|<T>)"}, {"T", R"(<T>\*<F>|<F>)"}, {"F", R"(\(<E>\)|[0-9])"}}, {"", "1+", "*1", "(1+2", "12"});
}

TEST_CASE(recognizerHandlesLoopsOverTheEmptyWord)
{
    expectAccepted("(()*)*a", {"a"});
    expectAccepted("(a?)*b", {"b", "aab"});
    expectAccepted("(a*b*)*c", {"c", "abbac"});
    expectAccepted({{"A", "<B>*"}, {"B", "()|a<B>"}}, {"", "aaa"});
    expectAccepted({{"A", "<B>{n}c{n}"}, {"B", "a?"}}, {"", "c", "ac", "acc", "aacc"});
    expectRefused({{"A", "<B>{n}c{n}"}, {"B", "a?"}}, {"a", "aac"});
}

// ─── Sugar ───────────────────────────────────────────────────────────────────

TEST_CASE(recognizerFollowsTheClassicQuantifiers)
{
    expectAccepted("a*b+c?", {"b", "ab", "aabbc", "bc"});
    expectRefused("a*b+c?", {"", "a", "ac", "bcc", "ba"});
    expectAccepted("(ab){2}c{1,3}d{,2}e{2,}", {"ababcee", "ababcccddeee"});
    expectRefused("(ab){2}c{1,3}d{,2}e{2,}", {"abcee", "ababee", "ababccccee", "ababcddde", "ababce"});
    expectAccepted("(a|bc)*d", {"d", "ad", "bcd", "abcabcd"});
    expectRefused("(a|bc)*d", {"bd", "acd", "abc"});
    expectAccepted("a{0}b", {"b"});
    expectRefused("a{0}b", {"ab"});
}

TEST_CASE(recognizerFollowsComputedCounts)
{
    expectAccepted("a{n}b{2*n+1}", {"b", "abbb", "aabbbbb"});
    expectRefused("a{n}b{2*n+1}", {"", "ab", "abb", "aabbbb"});
    expectAccepted("a{n}b{n,}c{,n}", {"", "ab", "abbbc", "aabbcc", "aabb"});
    expectRefused("a{n}b{n,}c{,n}", {"a", "aab", "abcc", "c"});
    expectAccepted("a{n}b{n,2*n}", {"", "ab", "abb", "aabbb"});
    expectRefused("a{n}b{n,2*n}", {"b", "abbb", "aab"});
    expectAccepted("a{n}b{n-2}", {"aa", "aaab", "aaaabb"});
    expectRefused("a{n}b{n-2}", {"", "a", "aab", "ab"});
}

TEST_CASE(recognizerFollowsRemainders)
{
    expectAccepted({"a{n}", "n % 3 == 1"}, {"a", "aaaa", "aaaaaaa"});
    expectRefused({"a{n}", "n % 3 == 1"}, {"", "aa", "aaa", "aaaaa"});
    expectAccepted({"a{n}b{m}", "(n - m) % 2 == 0"}, {"", "ab", "aabb", "abbb", "bb"});
    expectRefused({"a{n}b{m}", "(n - m) % 2 == 0"}, {"a", "abb", "b"});
    expectAccepted({"a{n}b{m}", "n % 2 == m % 3"}, {"", "ab", "bbb", "abbbb", "aabbb"});
    expectRefused({"a{n}b{m}", "n % 2 == m % 3"}, {"a", "b", "bb", "aab"});
}

TEST_CASE(recognizerFollowsConnectives)
{
    const TestedRules pattern{"a{n}b{m}", "(n == 1 or n == 2) and not (m == n) and m <= 3"};
    expectAccepted(pattern, {"a", "abb", "abbb", "aa", "aab", "aabbb"});
    expectRefused(pattern, {"", "ab", "aabb", "b", "aaab", "abbbb"});
    expectAccepted({"a{n}", "2 <= n < 5"}, {"aa", "aaa", "aaaa"});
    expectRefused({"a{n}", "2 <= n < 5"}, {"a", "aaaaa"});
}

TEST_CASE(recognizerChecksTheConditionOfARuleAtEachCall)
{
    const TestedRules pairs{{"Pairs", "<Pair>*"}, {"Pair", "a{n}b{n}", "n >= 1"}};
    expectAccepted(pairs, {"", "ab", "abaabb", "aabbab"});
    expectRefused(pairs, {"a", "aab", "abb", "ba"});
    const TestedRules longOrX{{"A", "<Long>|x"}, {"Long", "a{n}", "n >= 3"}};
    expectAccepted(longOrX, {"x", "aaa", "aaaa"});
    expectRefused(longOrX, {"", "a", "aa", "xa"});
}

TEST_CASE(recognizerFollowsAVariableDeclaredOnTheEmptyWord)
{
    expectAccepted("(){q}a{2*q}", {"", "aa", "aaaa"});
    expectRefused("(){q}a{2*q}", {"a", "aaa"});
    expectAccepted({"(){h}(){k}a{n}", "n == 3*h + 5*k"}, {"", "aaa", "aaaaa", "aaaaaaaa", "aaaaaaaaaaa"});
    expectRefused({"(){h}(){k}a{n}", "n == 3*h + 5*k"}, {"a", "aa", "aaaa", "aaaaaaa"});
}

// ─── Characters ──────────────────────────────────────────────────────────────

TEST_CASE(recognizerReadsWordsCharacterByCharacter)
{
    expectAccepted("[\u00E0-\u00FC]{n}\u20AC{n}", {"", "\u00E9\u20AC", "\u00E9\u00E8\u20AC\u20AC"});
    expectRefused("[\u00E0-\u00FC]{n}\u20AC{n}", {"\u00E9", "e\u20AC", "\u00E9\u20AC\u20AC"});
    expectAccepted({".{n}", "n == 2"}, {"ab", "\u00E9\U0001F600", "\n\n"});
    expectRefused({".{n}", "n == 2"}, {"a", "\u00E9", "abc"});
    expectAccepted(R"(\u{1F600}[^a]\n)", {"\U0001F600b\n", "\U0001F600\U0001F600\n"});
    expectRefused(R"(\u{1F600}[^a]\n)", {"\U0001F600a\n"});
}

TEST_CASE(recognizerRefusesWordsThatAreNotUtf8)
{
    const Pattern anything = compiled(".*");
    expectTrue(anything.accepts("abc") && anything.accepts(""), "every word is accepted");
    expectTrue(!anything.accepts(std::string_view("a\xFF")) && !anything.accepts(std::string_view("\xC3")), "bytes that are not UTF-8 form no word");
}

// ─── Large values ────────────────────────────────────────────────────────────

TEST_CASE(recognizerFindsValuesFarAboveTheLengthOfTheWord)
{
    expectAccepted({"(a?){n}", "n == 1000000"}, {"", "a", "aaa"});
    expectAccepted({"(a?){n}b", "n % 1000 == 999 and n > 5000"}, {"b", "aab"});
    expectAccepted({"(){q}a{n}", "n + 1000000 == q"}, {"", "aa"});
    expectRefused({"(){q}a{n}", "n == q + 1000000"}, {"", "aa"});
    expectRefused("a{1000000}", {"", "aaa"});
    expectAccepted("(a?){1000000}", {"", "aaa"});
    expectAccepted({"(a?){n}b{m}", "n == 2*m + 7"}, {"", "b", "aaaaaaaaab", "abb"});
    expectRefused({"(a?){n}b{m}", "n == 2*m + 7"}, {"aaaaaaaa", "aaaaaaaaaab"});
}

TEST_CASE(recognizerCountsTheTurnsAsFarAsAConditionAsks)
{
    expectAccepted({"(ab?){n}", "n >= 3"}, {"aaa", "abaab", "aaaaaaaaaaaa"});
    expectRefused({"(ab?){n}", "n >= 3"}, {"", "a", "abab", "aaab-"});
    expectAccepted({"(a|aa){n}", "n == 1 or n > 3"}, {"a", "aa", "aaaa", "aaaaaaaa"});
    expectRefused({"(a|aa){n}", "n == 1 or n > 3"}, {"", "aaa"});
    expectAccepted({"(a?b?){n}", "n <= 2"}, {"", "ab", "abab", "ba", "bab"});
    expectRefused({"(a?b?){n}", "n <= 2"}, {"aaa", "ababa", "bbb"});
}

TEST_CASE(recognizerFollowsAConcatenationOfAnyLength)
{
    const std::string manyEmptyWords = repeated("()", 20000);
    expectAccepted(manyEmptyWords + "a{n}", {"", "aaa"});
    expectRefused(manyEmptyWords + "a{n}", {"b"});

    const std::string longText = repeated("ab", 35);
    const Pattern pattern = compiled(longText + "c{n}");
    expectTrue(pattern.accepts(longText) && pattern.accepts(longText + "cc"), "a text of seventy characters matches itself");
    expectTrue(!pattern.accepts(longText.substr(1)) && !pattern.accepts(longText.substr(0, 69)) && !pattern.accepts(longText + "a"), "and nothing shorter or longer");

    const Pattern copies = compiled("(a{n}){70}c{n}");
    const std::string seventyLetters(70, 'a');
    expectTrue(copies.accepts(seventyLetters + "c") && copies.accepts(""), "seventy copies share one count");
    expectTrue(!copies.accepts("c") && !copies.accepts("aac") && !copies.accepts(seventyLetters.substr(0, 35) + "c"), "and only one");
}

TEST_CASE(recognizerFollowsPartsOfOneLength)
{
    expectAccepted("(ab|cd)(e|f)x{n}(gh|ij)", {"abegh", "cdfxxxij"});
    expectRefused("(ab|cd)(e|f)x{n}(gh|ij)", {"abgh", "abeg", "abefgh", "bcegh", "abeghx"});
    expectAccepted("(ab|c)(d|())e", {"abde", "ce", "abe", "cde"});
    expectRefused("(ab|c)(d|())e", {"abd", "e", "abcde"});
    expectAccepted({{"S", "ab<S>cd|ef"}}, {"ef", "abefcd", "ababefcdcd"});
    expectRefused({{"S", "ab<S>cd|ef"}}, {"abef", "abefc", "abcd"});

    const std::string keyword(300, 'k');
    const Pattern literal = compiled(keyword);
    expectTrue(literal.accepts(keyword) && !literal.accepts(keyword.substr(1)) && !literal.accepts(keyword + "k") && !literal.accepts(""), "a literal of 300 characters matches itself only");
}
