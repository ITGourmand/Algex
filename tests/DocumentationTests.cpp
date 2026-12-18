#include "Algex/Algex.hpp"
#include "tools/PatternTesting.hpp"

#include <string>
#include <string_view>

// What docs/ and README.md show, checked: a change that makes one of these tests fail makes a document wrong.

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::expectAccepted;
using PatternTesting::expectDiagnostic;
using PatternTesting::expectRefused;
using PatternTesting::kernelOf;
using Testing::expectEqual;
using Testing::expectTrue;

TEST_CASE(documentedReadmeExample)
{
    const Pattern pattern = compiled("SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m");
    expectTrue(pattern.accepts("aabaaa") && !pattern.accepts("aabaa"), "the two words of the example");
    expectEqual(pattern.describeKernel(), "SUM = 'a'{n} 'b'{m} 'a'{p} where -n - m + p <= 0 and n + m - p <= 0\n");
}

TEST_CASE(documentedThreeRulesInOnePattern)
{
    constexpr std::string_view source = "# Balanced parentheses, three blocks of the same length, a block as long as the two before it.\n"
                                        "S   = '(' S ')' S | ''\n"
                                        "ABC = 'a'{n} 'b'{n} 'c'{n}\n"
                                        "SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m\n";
    const Pattern pattern = compiled(source);
    expectTrue(pattern.accepts("(())()") && !pattern.accepts("aabbcc"), "the first rule is the start rule");
    expectTrue(pattern.ruleAccepts(*pattern.kernel().indexOfRuleNamed("ABC"), U"aabbcc"), "the other rules can be asked");
}

TEST_CASE(documentedConsequencesOfTheEquations)
{
    expectAccepted("Lines = Line*  Line = 'a'{n} 'b'{n} ';'", {"ab;aabb;"});
    expectAccepted("SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m", {"aaaa"});
    expectRefused("SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m", {"aaa"});
    expectAccepted("A = ('a'{n} | 'x') 'c'{n}", {"xccc"});
    expectAccepted("A = ('a' | ''){n} where n == 3", {"", "a", "aa", "aaa"});
    expectRefused("A = ('a' | ''){n} where n == 3", {"aaaa"});
    expectAccepted("S = S 'a' | 'b'", {"b", "baa"});
    expectRefused("A = A", {"", "a"});
    expectRefused("ABC = 'a'{n} 'b'{n} 'c'{n}", {"aabbc"});
    expectRefused("S = '(' S ')' S | ''", {"(()"});
}

TEST_CASE(documentedWaysToWriteWhatAPatternMatches)
{
    expectAccepted("A = 'a' 'b'* | 'c'", {"a", "abbb", "c"});
    expectRefused("A = 'a' 'b'* | 'c'", {"ac", "bc"});
    expectAccepted("A = 'x'{2}{3}", {"xxxxxx"});
    expectRefused("A = 'x'{2}{3}", {"xxxxx"});
    expectAccepted("A = . . .", {"a\nb"});
    expectAccepted("A = [a\\-c\\]]+ [-x] [x-]", {"a-c]-x"});
    expectAccepted("A = 'é'{n} 'e'{n}", {"", "ée", "ééee"});
    expectRefused("A = 'é'{n} 'e'{n}", {"éee", "éé"});
    expectAccepted("A = '\\u{E9}'", {"é"});
    expectAccepted("n = 'a'{n} n? where n >= 1", {"a", "aaa"});
    expectAccepted("A = 'a'{n} 'b'{m} where (n - m) % 2 == 1", {"a", "b", "abb", "aab", "abbbb"});
    expectRefused("A = 'a'{n} 'b'{m} where (n - m) % 2 == 1", {"", "ab", "abbb", "aaab"});
    expectAccepted("A = 'a'{n} 'b'{m} where 0 < n <= m", {"ab", "abb"});
    expectRefused("A = 'a'{n} 'b'{m} where 0 < n <= m", {"b", "aab"});
}

TEST_CASE(documentedScopes)
{
    constexpr std::string_view withARule = "Lines = Line*  Line = 'a'{n} 'b'{n} ';'";
    constexpr std::string_view withAScope = "Lines = ('a'{n} 'b'{n} ';' where n >= 0)*";
    for (const std::string_view word : {"", "ab;aabb;", "ab;aab;", ";;", "ab"}) {
        expectTrue(compiled(withARule).accepts(word) == compiled(withAScope).accepts(word), "the rule and the scope define the same language");
    }
}

TEST_CASE(documentedTranslations)
{
    expectEqual(kernelOf("A = 'a'?"), "A = 'a' | ''\n");
    expectEqual(kernelOf("A = 'ab'*"), "A = A#1\nA#1 = 'ab'{#1}\n");
    expectEqual(kernelOf("A = [a-z]+"), "A = A#1\nA#1 = [a-z]{#1} where -#1 + 1 <= 0\n");
    expectEqual(kernelOf("A = 'a'{3}"), "A = A#1\nA#1 = 'a'{#1} where -#1 + 3 <= 0 and #1 - 3 <= 0\n");
    expectEqual(kernelOf("A = 'a'{2,}"), "A = A#1\nA#1 = 'a'{#1} where -#1 + 2 <= 0\n");
    expectEqual(kernelOf("A = 'a'{,4}"), "A = A#1\nA#1 = 'a'{#1} where #1 - 4 <= 0\n");
    expectEqual(kernelOf("A = 'a'{2,4}"), "A = A#1\nA#1 = 'a'{#1} where -#1 + 2 <= 0 and #1 - 4 <= 0\n");
    expectEqual(kernelOf("A = ('a'{n} 'b'){3}"), "A = 'a'{n} 'b' 'a'{n} 'b' 'a'{n} 'b'\n");
    expectEqual(kernelOf("A = ('a'{n} 'b'){1,3}"), "A = 'a'{n} 'b' ('a'{n} 'b' | '') ('a'{n} 'b' | '')\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{2*n+1}"), "A = 'a'{n} 'b'{#1} where 2*n - #1 + 1 <= 0 and -2*n + #1 - 1 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{n,}"), "A = 'a'{n} 'b'{#1} where n - #1 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{,n}"), "A = 'a'{n} 'b'{#1} where -n + #1 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{n,m} 'c'{m}"), "A = 'a'{n} 'b'{#1} 'c'{m} where n - #1 <= 0 and -m + #1 <= 0\n");
    expectEqual(kernelOf("A = ('a'{n} 'b'{n} where n >= 1)*"), "A = A#2\nA#1 = 'a'{n} 'b'{n} where -n + 1 <= 0\nA#2 = A#1{#1}\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where n <= m"), "A = 'a'{n} 'b'{m} where n - m <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where n < m"), "A = 'a'{n} 'b'{m} where n - m + 1 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where n == m"), "A = 'a'{n} 'b'{m} where n - m <= 0 and -n + m <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where n != m"), "A = 'a'{n} 'b'{m} where n - m + 1 <= 0 or -n + m + 1 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} where n % 3 == 1"),
        "A = 'a'{n} ''{#1} ''{#2} where #1 - 1 <= 0 and -#1 + 1 <= 0 and n - #1 - 3*#2 <= 0 and -n + #1 + 3*#2 <= 0 and #1 - 2 <= 0\n");
}

TEST_CASE(documentedRefusals)
{
    expectEqual(describeDiagnostic(Pattern::compile("A = a{n}").error().front(), "A = a{n}"),
        "line 1, column 5: rule a is not defined; a text to match goes between quotes\n  A = a{n}\n      ^");
    expectDiagnostic("A = 'a'  A = 'b'", 1, 10, "rule A is defined twice");
    expectDiagnostic("A = ('a'{n} 'b'{n})*", 1, 6,
        "a repetition counted by a variable cannot be inside a loop: every turn would need its own value. Give the loop body its own rule, or its own scope with ( … where … )");
    expectDiagnostic("A = ('a'{n}){m}", 1, 5, "cannot be inside a loop");
    expectDiagnostic("A = ('a'{n} | 'x') where n >= 5", 1, 26,
        "variable n has no value on some path: a branch of this rule goes through no repetition {n}. Give the branch that uses n its own rule, or its own scope with ( … where … )");
    expectDiagnostic("A = 'a'{n} where m > 0", 1, 18,
        "variable m counts nothing: no repetition of this rule is written {m}. A variable that only helps a condition is declared by ''{m}");
    expectDiagnostic("A = 'a'{n} 'x' | 'a'{n} 'b'{n-2}", 1, 25,
        "a computed count is a condition on the whole rule, and some path of the rule does not go through this repetition. Give the branch that holds it its own rule");
    expectDiagnostic("A = ('a'{n} where n > 1) 'b'{n}", 1, 10,
        "variable n already belongs to the enclosing rule. A parenthesized scope has its own variables: give this one another name");
    expectDiagnostic("A = 'a'{n} 'b'{m} where n * m == 6", 1, 25, "conditions are linear: one side of `*` must be a constant");
    expectDiagnostic("A = 'a'{n} where n = 3", 1, 20, "a comparison is written `==`; `=` defines a rule");
}

TEST_CASE(documentedWaysOutOfARefusal)
{
    expectAccepted("Pairs = Pair*  Pair = 'a'{n} 'b'{n}", {"", "abaabb"});
    expectRefused("Pairs = Pair*  Pair = 'a'{n} 'b'{n}", {"aab"});
    expectAccepted("A = ('a'{n} where n >= 5) | 'x'", {"x", "aaaaa"});
    expectRefused("A = ('a'{n} where n >= 5) | 'x'", {"aaaa"});
    expectAccepted("Coins = 'a'{n} ''{q} ''{r} where n == 3*q + 5*r", {"", "aaa", "aaaaa", "aaaaaa", "aaaaaaaa"});
    expectRefused("Coins = 'a'{n} ''{q} ''{r} where n == 3*q + 5*r", {"a", "aa", "aaaa", "aaaaaaa"});
    expectAccepted("A = 'a'{n} 'x' | B  B = 'a'{n} 'b'{n-2}", {"ax", "aa", "aaab"});
    expectRefused("A = 'a'{n} 'x' | B  B = 'a'{n} 'b'{n-2}", {"ab", "a"});
}

TEST_CASE(documentedTableWithAFixedNumberOfRows)
{
    constexpr std::string_view table = "Table = (Cell{c} Last){3}  Cell = \\w+ ','  Last = \\w+ '\\n'";
    expectAccepted(table, {"a,b,c\nd,e,f\ng,h,i\n", "a,b\nc,d\ne,f\n", "a\nb\nc\n"});
    expectRefused(table, {"a,b\nc\ne,f\n", "a,b\nc,d\n"});
}

TEST_CASE(documentedSplitOfARuleIntoOneRulePerPath)
{
    const Pattern oneRule = compiled("A = 'a'{n} 'b' | 'a'{n} 'c'{n} where n >= 2");
    const Pattern onePerPath = compiled("A = A1 | A2  A1 = 'a'{n} 'b' where n >= 2  A2 = 'a'{n} 'c'{n} where n >= 2");
    for (const std::string_view word : {"ab", "aab", "aaab", "aacc", "ac", "aaccc", ""}) {
        expectTrue(oneRule.accepts(word) == onePerPath.accepts(word), "a rule and its split agree");
    }
}
