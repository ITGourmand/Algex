#include "Algex/Algex.hpp"
#include "tools/PatternTesting.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <variant>

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::expectDiagnostic;
using PatternTesting::kernelOf;
using Testing::expectEqual;
using Testing::expectTrue;

// ─── What needs no translation ───────────────────────────────────────────────

TEST_CASE(translationKeepsTheKernelConstructionsAsTheyAre)
{
    expectEqual(kernelOf("S = '(' S ')' S | ''"), "S = '(' S ')' S | ''\n");
    expectEqual(kernelOf("ABC = 'a'{n} 'b'{n} 'c'{n}"), "ABC = 'a'{n} 'b'{n} 'c'{n}\n");
    expectEqual(kernelOf("A = [a-z] B | .  B = [^0-9] 'x'"), "A = [a-z] B | .\nB = [^0-9] 'x'\n");
}

TEST_CASE(translationSpellsAQuotedTextCharacterByCharacter)
{
    const Pattern pattern = compiled("A = 'abc' 'd' ''");
    const KernelPattern& kernel = pattern.kernel();
    const Concatenation& body = std::get<Concatenation>(kernel.expressions[kernel.rules[0].body]);
    expectEqual(body.parts.size(), std::size_t{3});
    expectEqual(std::get<Concatenation>(kernel.expressions[body.parts[0]]).parts.size(), std::size_t{3});
    expectTrue(std::holds_alternative<OneCharacter>(kernel.expressions[body.parts[1]]), "one character needs no concatenation");
    expectTrue(std::get<Concatenation>(kernel.expressions[body.parts[2]]).parts.empty(), "the empty word is the concatenation of nothing");
}

TEST_CASE(translationMakesTheFirstRuleTheStartRule)
{
    const Pattern pattern = compiled("Second = First 'b'  First = 'a'");
    expectEqual(pattern.kernel().rules[pattern.kernel().startRule].name, "Second");
    expectTrue(pattern.kernel().indexOfRuleNamed("First") == RuleIndex{1} && !pattern.kernel().indexOfRuleNamed("Third"), "rules are found by name");
}

// ─── Conditions ──────────────────────────────────────────────────────────────

TEST_CASE(translationReducesEveryComparisonToAtMostZero)
{
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where n <= m"), "A = 'a'{n} 'b'{m} where n - m <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where n < m"), "A = 'a'{n} 'b'{m} where n - m + 1 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where n >= m"), "A = 'a'{n} 'b'{m} where -n + m <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where n > m"), "A = 'a'{n} 'b'{m} where -n + m + 1 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where n == m"), "A = 'a'{n} 'b'{m} where n - m <= 0 and -n + m <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where n != m"), "A = 'a'{n} 'b'{m} where n - m + 1 <= 0 or -n + m + 1 <= 0\n");
}

TEST_CASE(translationOfTheSumExample)
{
    expectEqual(kernelOf("SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m"), "SUM = 'a'{n} 'b'{m} 'a'{p} where -n - m + p <= 0 and n + m - p <= 0\n");
}

TEST_CASE(translationGathersLinearTerms)
{
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where 2*n + 3 - (m - n) * 2 <= -(-4) + m"), "A = 'a'{n} 'b'{m} where 4*n - 3*m - 1 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} where n - n <= 0"), "A = 'a'{n} where 0 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} where n * 2 == 2 * 3"), "A = 'a'{n} where 2*n - 6 <= 0 and -2*n + 6 <= 0\n");
}

TEST_CASE(translationKeepsConnectivesAndUnfoldsChains)
{
    expectEqual(kernelOf("A = 'a'{n} where not (n < 2 or n > 5) and 0 <= n < 9"), "A = 'a'{n} where not (n - 1 <= 0 or -n + 6 <= 0) and -n <= 0 and n - 8 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where n == 1 or n == 2 and m == 3"),
        "A = 'a'{n} 'b'{m} where n - 1 <= 0 and -n + 1 <= 0 or n - 2 <= 0 and -n + 2 <= 0 and m - 3 <= 0 and -m + 3 <= 0\n");
}

TEST_CASE(translationTurnsARemainderIntoVariablesBoundToTheEmptyWord)
{
    expectEqual(kernelOf("A = 'a'{n} where n % 3 == 1"),
        "A = 'a'{n} ''{#1} ''{#2} where #1 - 1 <= 0 and -#1 + 1 <= 0 and n - #1 - 3*#2 <= 0 and -n + #1 + 3*#2 <= 0 and #1 - 2 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} where 7 % 3 == n and -7 % 3 == n + 1"), "A = 'a'{n} where -n + 1 <= 0 and n - 1 <= 0 and -n + 1 <= 0 and n - 1 <= 0\n");
}

TEST_CASE(translationOfARemainderThatCanBeNegativeUsesTwoQuotientVariables)
{
    expectEqual(kernelOf("A = 'a'{n} 'b'{m} where (n - m) % 2 == 0"),
        "A = 'a'{n} 'b'{m} ''{#1} ''{#2} ''{#3} where #1 <= 0 and -#1 <= 0 and n - m - #1 - 2*#2 + 2*#3 <= 0 and -n + m + #1 + 2*#2 - 2*#3 <= 0 and #1 - 1 <= 0\n");
}

// ─── Loops and counts ────────────────────────────────────────────────────────

TEST_CASE(translationGivesEveryClosedLoopARuleOfItsOwn)
{
    expectEqual(kernelOf("A = 'ab'* [a-z]+ .? 'c'{3} 'd'{2,} 'e'{,4} 'f'{2,4}"),
        "A = A#1 A#2 (. | '') A#3 A#4 A#5 A#6\n"
        "A#1 = 'ab'{#1}\n"
        "A#2 = [a-z]{#1} where -#1 + 1 <= 0\n"
        "A#3 = 'c'{#1} where -#1 + 3 <= 0 and #1 - 3 <= 0\n"
        "A#4 = 'd'{#1} where -#1 + 2 <= 0\n"
        "A#5 = 'e'{#1} where #1 - 4 <= 0\n"
        "A#6 = 'f'{#1} where -#1 + 2 <= 0 and #1 - 4 <= 0\n");
}

TEST_CASE(translationNestsClosedLoopsThroughRules)
{
    expectEqual(kernelOf("A = (('a'{2} 'b')* 'c'){3}  B = A+"),
        "A = A#3\n"
        "B = B#1\n"
        "A#1 = 'a'{#1} where -#1 + 2 <= 0 and #1 - 2 <= 0\n"
        "A#2 = (A#1 'b'){#1}\n"
        "A#3 = (A#2 'c'){#1} where -#1 + 3 <= 0 and #1 - 3 <= 0\n"
        "B#1 = A{#1} where -#1 + 1 <= 0\n");
}

TEST_CASE(translationCopiesAConstantRepetitionOfAnOpenBody)
{
    expectEqual(kernelOf("A = ('a'{n} 'b'){3}"), "A = 'a'{n} 'b' 'a'{n} 'b' 'a'{n} 'b'\n");
    expectEqual(kernelOf("A = ('a'{n} 'b'){1,3}"), "A = 'a'{n} 'b' ('a'{n} 'b' | '') ('a'{n} 'b' | '')\n");
    expectEqual(kernelOf("A = ('a'{n} 'b')? 'c'{n}"), "A = ('a'{n} 'b' | '') 'c'{n}\n");
    expectEqual(kernelOf("A = ('a'{n} 'b'){0} 'c'"), "A = '' 'c'\n");
    expectEqual(kernelOf("A = ('a'{n} 'b'){,1}"), "A = 'a'{n} 'b' | ''\n");
}

TEST_CASE(translationSharesTheCopiesInsteadOfDuplicatingThem)
{
    const Pattern pattern = compiled("A = ('a'{n} 'b'){3}");
    const Concatenation& copies = std::get<Concatenation>(pattern.kernel().expressions[pattern.kernel().rules[0].body]);
    expectTrue(copies.parts.size() == 3 && copies.parts[0] == copies.parts[1] && copies.parts[1] == copies.parts[2], "the three copies are one expression");
}

TEST_CASE(translationBindsAComputedCountToAFreshVariable)
{
    expectEqual(kernelOf("A = 'a'{n} 'b'{2*n+1}"), "A = 'a'{n} 'b'{#1} where 2*n - #1 + 1 <= 0 and -2*n + #1 - 1 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{n,} 'c'{,n} 'd'{n,2*n}"),
        "A = 'a'{n} 'b'{#1} 'c'{#2} 'd'{#3} where n - #1 <= 0 and -n + #2 <= 0 and n - #3 <= 0 and -2*n + #3 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} 'b'{(n)} where n >= 1"), "A = 'a'{n} 'b'{n} where -n + 1 <= 0\n");
}

TEST_CASE(translationJoinsTheWrittenConditionAndTheGeneratedOnes)
{
    expectEqual(kernelOf("A = 'a'{n} 'b'{n+1} where n >= 2"), "A = 'a'{n} 'b'{#1} where -n + 2 <= 0 and n - #1 + 1 <= 0 and -n + #1 - 1 <= 0\n");
}

// ─── Scopes ──────────────────────────────────────────────────────────────────

TEST_CASE(translationGivesAParenthesizedScopeItsOwnRule)
{
    expectEqual(kernelOf("A = ('a'{n} where n >= 5) | 'x'"), "A = A#1 | 'x'\nA#1 = 'a'{n} where -n + 5 <= 0\n");
    expectEqual(kernelOf("A = ('a'{n} 'b'{n} where n >= 1)*"), "A = A#2\nA#1 = 'a'{n} 'b'{n} where -n + 1 <= 0\nA#2 = A#1{#1}\n");
}

TEST_CASE(translationLetsSiblingScopesUseTheSameName)
{
    expectEqual(kernelOf("A = ('a'{n} where n >= 1) ('b'{n} where n >= 2)"), "A = A#1 A#2\nA#1 = 'a'{n} where -n + 1 <= 0\nA#2 = 'b'{n} where -n + 2 <= 0\n");
}

TEST_CASE(translationRefusesAVariableSharedWithAnEnclosingScope)
{
    expectDiagnostic("A = 'a'{n} ('b'{n} where n > 0)", 1, 17, "variable n already belongs to the enclosing rule");
    expectDiagnostic("A = ('b'{n} where n > 0) 'a'{n}", 1, 10, "variable n already belongs to the enclosing rule");
    expectDiagnostic("A = 'a'{n} (('b'{n} where n > 0) 'c'{m} where m > 0)", 1, 18, "variable n already belongs to the enclosing rule");
}

// ─── Static rules ────────────────────────────────────────────────────────────

TEST_CASE(translationRefusesUndefinedAndDuplicateRules)
{
    expectDiagnostic("A = B", 1, 5, "rule B is not defined");
    expectDiagnostic("A = 'x'\nA = 'y'", 2, 1, "rule A is defined twice");
    expectDiagnostic("A = a{n}", 1, 5, "rule a is not defined; a text to match goes between quotes");
}

TEST_CASE(translationReportsEveryStaticErrorInSourceOrder)
{
    const auto pattern = Pattern::compile("A = B C\nA = 'x'\nD = ('a'{n})*");
    expectTrue(!pattern.has_value(), "the pattern is refused");
    expectEqual(pattern.error().size(), std::size_t{4});
    expectTrue(pattern.error()[0].message.contains("rule B") && pattern.error()[1].message.contains("rule C") && pattern.error()[2].message.contains("defined twice")
            && pattern.error()[3].message.contains("inside a loop"),
        "the four errors, in the order of the source");
}

TEST_CASE(translationRefusesARepetitionCountedByAVariableInsideALoop)
{
    expectDiagnostic("A = ('a'{n} 'b')*", 1, 6, "cannot be inside a loop");
    expectDiagnostic("A = ('a'{n} 'b')+", 1, 6, "cannot be inside a loop");
    expectDiagnostic("A = ('a'{n} 'b'){2,}", 1, 6, "cannot be inside a loop");
    expectDiagnostic("A = ('a'{n}){m}", 1, 5, "cannot be inside a loop");
    expectDiagnostic("A = 'a'{n} ('b' 'c'{n}){n+1}", 1, 17, "cannot be inside a loop");
    expectDiagnostic("A = ('x' | ('a' 'b'{n}?)){k}", 1, 17, "cannot be inside a loop");
    expectDiagnostic("A = ('a'{2*n} 'b')* 'c'{n}", 1, 6, "cannot be inside a loop");
}

TEST_CASE(translationReportsOnceARepetitionThatSeveralLoopsSurround)
{
    for (const std::string_view source : {"A = (('a'{n})*)*", "A = (('a'{n})+){2,}", "A = ((('a'{n})*){m})?"}) {
        const auto pattern = Pattern::compile(source);
        expectTrue(!pattern && pattern.error().size() == 1, "one diagnostic");
    }
    const auto twoMistakes = Pattern::compile("A = ((('a'{n}){m}){k})*");
    expectTrue(!twoMistakes && twoMistakes.error().size() == 2, "'a'{n} inside {m}, and what {k} repeats inside the star");
    const auto oneLimit = Pattern::compile("A = ((('a'{n}){1000}){1000}){1000}");
    expectTrue(!oneLimit && oneLimit.error().size() == 1, "the copy limit is reported where it is first exceeded");
}

TEST_CASE(translationSaysNothingOfTheVariablesOfARuleWhoseLoopIsRefused)
{
    for (const std::string_view source : {"A = ('a'{n}){m} where n == m", "A = (('a'{n})*)* where n > 2", "A = ('a'{n} 'b'{m})+ where n < m"}) {
        const auto pattern = Pattern::compile(source);
        expectTrue(!pattern && pattern.error().size() == 1 && pattern.error().front().message.contains("inside a loop"), "the loop alone is reported");
    }
    const auto otherRule = Pattern::compile("A = ('a'{n})* B  B = 'b' where k > 0");
    expectTrue(!otherRule && otherRule.error().size() == 2, "the other rules are still checked");
}

TEST_CASE(translationAcceptsUnderALoopWhatHasItsOwnScope)
{
    expectEqual(kernelOf("A = P*  P = 'a'{n} 'b'{n}"), "A = A#1\nP = 'a'{n} 'b'{n}\nA#1 = P{#1}\n");
    expectEqual(kernelOf("A = P{k} 'c'{k}  P = 'a'{n} 'b'{n}"), "A = P{k} 'c'{k}\nP = 'a'{n} 'b'{n}\n");
    expectEqual(kernelOf("A = ('a'{3} 'b')*"), "A = A#2\nA#1 = 'a'{#1} where -#1 + 3 <= 0 and #1 - 3 <= 0\nA#2 = (A#1 'b'){#1}\n");
}

TEST_CASE(translationRefusesAConditionOnAVariableThatSomePathDoesNotBind)
{
    expectDiagnostic("A = 'a'{n} | 'x' where n >= 5", 1, 24, "variable n has no value on some path");
    expectDiagnostic("A = ('a'{n})? 'b' where n >= 5", 1, 25, "variable n has no value on some path");
    expectDiagnostic("A = ('a'{n} | 'b'{m}) where n == m", 1, 29, "variable n has no value on some path");
}

TEST_CASE(translationRefusesAComputedCountThatSomePathDoesNotGoThrough)
{
    constexpr std::string_view refusal = "a computed count is a condition on the whole rule";
    expectDiagnostic("A = 'a'{n} ('x' | 'b'{n+1})", 1, 19, refusal);
    expectDiagnostic("A = 'a'{n} 'x' | 'a'{n} 'b'{n-2}", 1, 25, refusal);
    expectDiagnostic("A = 'a'{n} ('b'{n,2*n})?", 1, 12, refusal);
    expectDiagnostic("A = 'a'{n} ('b'{n+1} | 'c' 'd'{n+1})", 1, 28, refusal);
    expectDiagnostic("B = 'a' B? | 'b'{n} 'a'{n+1}", 1, 21, refusal);
}

TEST_CASE(translationRefusesAComputedCountOnAVariableThatSomePathDoesNotBind)
{
    expectDiagnostic("A = ('a'{n} | 'x') 'b'{n+1}", 1, 24, "variable n has no value on some path");
    expectDiagnostic("A = ('a'{n})? 'b'{n,}", 1, 19, "variable n has no value on some path");
}

TEST_CASE(translationAcceptsAComputedCountThatEveryPathGoesThrough)
{
    expectEqual(kernelOf("B = 'a' B? | C  C = 'b'{n} 'a'{n+1}"), "B = 'a' (B | '') | C\nC = 'b'{n} 'a'{#1} where n - #1 + 1 <= 0 and -n + #1 - 1 <= 0\n");
    expectEqual(kernelOf("A = ('a'{n+1} 'b'{n}){2}"), "A = 'a'{#1} 'b'{n} 'a'{#1} 'b'{n} where n - #1 + 1 <= 0 and -n + #1 - 1 <= 0\n");
    expectEqual(kernelOf("A = ('a'{n} | 'b'{n}) 'd'{n,}"), "A = ('a'{n} | 'b'{n}) 'd'{#1} where n - #1 <= 0\n");
    expectEqual(kernelOf("A = 'a'{n} (B | 'c' B)  B = 'b'{n} 'e'{n+1}"), "A = 'a'{n} (B | 'c' B)\nB = 'b'{n} 'e'{#1} where n - #1 + 1 <= 0 and -n + #1 - 1 <= 0\n");
}

TEST_CASE(translationRefusesAVariableThatCountsNothing)
{
    expectDiagnostic("A = 'a'{n} where n == m", 1, 23, "variable m counts nothing");
    expectDiagnostic("A = 'a'{2*n}", 1, 11, "variable n counts nothing");
    expectDiagnostic("A = 'a' where k >= 0", 1, 15, "variable k counts nothing");
    expectDiagnostic("A = 'a'{n} 'b'{n,m}", 1, 18, "variable m counts nothing");
}

TEST_CASE(translationReportsAnUnboundVariableOnce)
{
    const auto pattern = Pattern::compile("A = 'a' where k >= 0 and k <= 5 and k != 3");
    expectTrue(!pattern.has_value() && pattern.error().size() == 1, "one diagnostic for the three mentions");
}

TEST_CASE(translationAcceptsAConditionWhenEveryPathBindsItsVariables)
{
    expectEqual(kernelOf("A = ('a'{n} | 'b'{n} 'c') 'd'{m} where n < m"), "A = ('a'{n} | 'b'{n} 'c') 'd'{m} where n - m + 1 <= 0\n");
    expectEqual(kernelOf("A = ''{q} 'a'{2*q}"), "A = ''{q} 'a'{#1} where 2*q - #1 <= 0 and -2*q + #1 <= 0\n");
    expectEqual(kernelOf("A = ('a'{n} 'b'){2} 'c' where n >= 1"), "A = 'a'{n} 'b' 'a'{n} 'b' 'c' where -n + 1 <= 0\n");
}

TEST_CASE(translationLeavesAVariableWithoutConditionFreeToBeBoundOnSomePathsOnly)
{
    expectEqual(kernelOf("A = ('a'{n} | 'x') 'c'{n}"), "A = ('a'{n} | 'x') 'c'{n}\n");
}

TEST_CASE(translationRefusesWhatIsNotLinear)
{
    expectDiagnostic("A = 'a'{n} 'b'{m} where n * m == 6", 1, 25, "conditions are linear");
    expectDiagnostic("A = 'a'{n} 'b'{n*n}", 1, 16, "conditions are linear");
    expectDiagnostic("A = 'a'{n} where n % 0 == 1", 1, 22, "positive integer constant");
    expectDiagnostic("A = 'a'{n} where 5 % n == 1", 1, 22, "positive integer constant");
    expectDiagnostic("A = 'a'{n} where n % -2 == 1", 1, 22, "positive integer constant");
}

TEST_CASE(translationRefusesImpossibleConstantCounts)
{
    expectDiagnostic("A = 'a'{5,2}", 1, 5, "the largest count, 2, is below the smallest, 5");
    expectDiagnostic("A = ('a'{n}){5,2}", 1, 5, "the largest count, 2, is below the smallest, 5");
    expectDiagnostic("A = 'a'{3-5}", 1, 5, "a count cannot be negative");
    expectDiagnostic("A = ('a'{n} 'b'){1001}", 1, 5, "written out as 1001 copies of its body, because it holds a repetition counted by a variable; the limit is 1000");
}

TEST_CASE(translationMultipliesTheCopiesOfRepetitionsInsideOneAnother)
{
    expectEqual(compiled("A = (('a'{n} 'b'){10}){100}").kernel().rules.size(), std::size_t{1});
    expectDiagnostic("A = (('a'{n} 'b'){10}){101}", 1, 5, "written out as 101 copies of a body that is already 10 copies");
    expectDiagnostic("A = ((('a'{n}){1000}){1000}){1000}", 1, 5, "written out as 1000 copies of a body that is already 1000 copies");
    expectDiagnostic("A = (('a'{n}){30} ('b'{m}){2}){40}", 1, 5, "written out as 40 copies of a body that is already 30 copies");
    expectEqual(kernelOf("A = (('a'{n}){2} ('b'{m} | 'c'){3})?{2}").substr(0, 4), "A = ");
    expectEqual(compiled("A = (('a'{n}){1000} 'b'*){1} ('c'{m}){1000}").kernel().rules.size(), std::size_t{2});
    expectDiagnostic("A = ('a'{n}){9223372036854775807}", 1, 5, "the limit is 1000");
}

TEST_CASE(translationAcceptsLargeConstantCountsOfClosedBodies)
{
    expectEqual(kernelOf("A = 'a'{1000000}"), "A = A#1\nA#1 = 'a'{#1} where -#1 + 1000000 <= 0 and #1 - 1000000 <= 0\n");
    expectEqual(compiled("A = ('a'{n} 'b'){1000}").kernel().rules.size(), std::size_t{1});
}

TEST_CASE(translationRefusesNumbersOutsideTheSixtyFourBitRange)
{
    expectDiagnostic("A = 'a'{n} where n * 9223372036854775807 * 2 == 0", 1, 18, "64-bit");
    expectDiagnostic("A = 'a'{n} where 9223372036854775807 + 1 == n", 1, 18, "64-bit");
    expectDiagnostic("A = 'a'{n} where 9223372036854775807 <= -n - 2", 1, 18, "64-bit");
}

TEST_CASE(translatedPatternsAreWellFormedKernels)
{
    for (const std::string_view source : {"S = '(' S ')' S | ''", "A = 'ab'* [a-z]+ .? 'c'{3} 'd'{2,} 'e'{,4} 'f'{2,4}", "A = 'a'{n} 'b'{m} where (n - m) % 2 == 0 and n != m",
             "A = ('a'{n} 'b'){1,3} ('c'{k} where k % 2 == 1)*"}) {
        expectTrue(wellFormednessViolations(compiled(source).kernel()).empty(), "no violation");
    }
}
