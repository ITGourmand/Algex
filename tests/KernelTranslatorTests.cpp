#include "Algex/Algex.hpp"
#include "tools/PatternTesting.hpp"

#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::expectDiagnosticAt;
using PatternTesting::expectRefusal;
using PatternTesting::expectWarning;
using PatternTesting::kernelOf;
using PatternTesting::kernelTextOf;
using PatternTesting::refusalsOf;
using PatternTesting::TestedRules;
using PatternTesting::warningsOf;
using Testing::expectEqual;
using Testing::expectTrue;

// ─── What needs no translation ───────────────────────────────────────────────

TEST_CASE(translationKeepsTheKernelConstructionsAsTheyAre)
{
    expectEqual(kernelTextOf({{"S", R"(\(<S>\)<S>|())"}}), "S = \\(<S>\\)<S>|()\n");
    expectEqual(kernelTextOf({{"ABC", "a{n}b{n}c{n}"}}), "ABC = a{n}b{n}c{n}\n");
    expectEqual(kernelTextOf({{"A", "[a-z]<B>|."}, {"B", "[^ab]x"}}), "A = [a-z]<B>|.\nB = [^ab]x\n");
    expectEqual(kernelTextOf("a{n}b{n}c{n}"), "a{n}b{n}c{n}\n");
}

TEST_CASE(translationWritesATextCharacterByCharacter)
{
    const KernelPattern kernel = kernelOf("ab c()");
    const Concatenation& body = std::get<Concatenation>(kernel.expressions[kernel.rules[0].body]);
    expectEqual(body.parts.size(), std::size_t{5});
    for (std::size_t part = 0; part < 4; ++part) {
        expectTrue(std::holds_alternative<OneCharacter>(kernel.expressions[body.parts[part]]), "each character is one expression, the space included");
    }
    expectTrue(std::get<OneCharacter>(kernel.expressions[body.parts[2]]).allowedCharacters == CharacterSet::ofCharacter(U' '), "the third character is the space");
    expectTrue(std::get<Concatenation>(kernel.expressions[body.parts[4]]).parts.empty(), "the empty word is the concatenation of nothing");
}

TEST_CASE(translationMakesTheFirstRuleTheStartRule)
{
    const KernelPattern kernel = kernelOf({{"Second", "<First>b"}, {"First", "a"}});
    expectEqual(kernel.rules[kernel.startRule].name, "Second");
    expectEqual(kernel.rules[1].name, "First");
    expectEqual(kernelOf("a*").rules[0].name, "");
}

// ─── Conditions ──────────────────────────────────────────────────────────────

TEST_CASE(translationReducesEveryComparisonToAtMostZero)
{
    expectEqual(kernelTextOf({"a{n}b{m}", "n <= m"}), "a{n}b{m} where n - m <= 0\n");
    expectEqual(kernelTextOf({"a{n}b{m}", "n < m"}), "a{n}b{m} where n - m + 1 <= 0\n");
    expectEqual(kernelTextOf({"a{n}b{m}", "n >= m"}), "a{n}b{m} where -n + m <= 0\n");
    expectEqual(kernelTextOf({"a{n}b{m}", "n > m"}), "a{n}b{m} where -n + m + 1 <= 0\n");
    expectEqual(kernelTextOf({"a{n}b{m}", "n == m"}), "a{n}b{m} where n - m <= 0 and -n + m <= 0\n");
    expectEqual(kernelTextOf({"a{n}b{m}", "n != m"}), "a{n}b{m} where n - m + 1 <= 0 or -n + m + 1 <= 0\n");
}

TEST_CASE(translationOfTheSumExample)
{
    expectEqual(kernelTextOf({{"SUM", "a{n}b{m}a{p}", "p == n + m"}}), "SUM = a{n}b{m}a{p} where -n - m + p <= 0 and n + m - p <= 0\n");
}

TEST_CASE(translationGathersLinearTerms)
{
    expectEqual(kernelTextOf({"a{n}b{m}", "2*n + 3 - (m - n) * 2 <= -(-4) + m"}), "a{n}b{m} where 4*n - 3*m - 1 <= 0\n");
    expectEqual(kernelTextOf({"a{n}", "n - n <= 0"}), "a{n} where 0 <= 0\n");
    expectEqual(kernelTextOf({"a{n}", "n * 2 == 2 * 3"}), "a{n} where 2*n - 6 <= 0 and -2*n + 6 <= 0\n");
}

TEST_CASE(translationKeepsConnectivesAndUnfoldsChains)
{
    expectEqual(kernelTextOf({"a{n}", "not (n < 2 or n > 5) and 0 <= n < 9"}), "a{n} where not (n - 1 <= 0 or -n + 6 <= 0) and -n <= 0 and n - 8 <= 0\n");
    expectEqual(kernelTextOf({"a{n}b{m}", "n == 1 or n == 2 and m == 3"}),
        "a{n}b{m} where n - 1 <= 0 and -n + 1 <= 0 or n - 2 <= 0 and -n + 2 <= 0 and m - 3 <= 0 and -m + 3 <= 0\n");
}

TEST_CASE(translationReadsAConditionWhateverItsSpaces)
{
    expectEqual(kernelTextOf({"a{n}b{m}", "n<=m"}), kernelTextOf({"a{n}b{m}", "  n\n<=\tm  "}));
    expectEqual(kernelTextOf({"a{n}", ""}), "a{n}\n");
    expectEqual(kernelTextOf({"a{n}", " \n\t"}), "a{n}\n");
}

TEST_CASE(translationTurnsARemainderIntoVariablesBoundToTheEmptyWord)
{
    expectEqual(kernelTextOf({"a{n}", "n % 3 == 1"}),
        "a{n}(){#1}(){#2} where #1 - 1 <= 0 and -#1 + 1 <= 0 and n - #1 - 3*#2 <= 0 and -n + #1 + 3*#2 <= 0 and #1 - 2 <= 0\n");
    expectEqual(kernelTextOf({"a{n}", "7 % 3 == n and -7 % 3 == n + 1"}), "a{n} where -n + 1 <= 0 and n - 1 <= 0 and -n + 1 <= 0 and n - 1 <= 0\n");
}

TEST_CASE(translationOfARemainderThatCanBeNegativeUsesTwoQuotientVariables)
{
    expectEqual(kernelTextOf({"a{n}b{m}", "(n - m) % 2 == 0"}),
        "a{n}b{m}(){#1}(){#2}(){#3} where #1 <= 0 and -#1 <= 0 and n - m - #1 - 2*#2 + 2*#3 <= 0 and -n + m + #1 + 2*#2 - 2*#3 <= 0 and #1 - 1 <= 0\n");
}

// ─── Loops and counts ────────────────────────────────────────────────────────

TEST_CASE(translationGivesEveryClosedLoopARuleOfItsOwn)
{
    expectEqual(kernelTextOf({{"A", "(ab)*[a-z]+.?c{3}d{2,}e{,4}f{2,4}"}}),
        "A = <A#1><A#2>(.|())<A#3><A#4><A#5><A#6>\n"
        "A#1 = (ab){#1}\n"
        "A#2 = [a-z]{#1} where -#1 + 1 <= 0\n"
        "A#3 = c{#1} where -#1 + 3 <= 0 and #1 - 3 <= 0\n"
        "A#4 = d{#1} where -#1 + 2 <= 0\n"
        "A#5 = e{#1} where #1 - 4 <= 0\n"
        "A#6 = f{#1} where -#1 + 2 <= 0 and #1 - 4 <= 0\n");
    expectEqual(kernelTextOf("b*"), "<#1>\n#1 = b{#1}\n");
}

TEST_CASE(translationNestsClosedLoopsThroughRules)
{
    expectEqual(kernelTextOf({{"B", "<A>+"}, {"A", "((a{2}b)*c){3}"}}),
        "B = <B#1>\n"
        "A = <A#3>\n"
        "B#1 = <A>{#1} where -#1 + 1 <= 0\n"
        "A#1 = a{#1} where -#1 + 2 <= 0 and #1 - 2 <= 0\n"
        "A#2 = (<A#1>b){#1}\n"
        "A#3 = (<A#2>c){#1} where -#1 + 3 <= 0 and #1 - 3 <= 0\n");
}

TEST_CASE(translationAppliesASuffixToWhatStandsJustBeforeIt)
{
    expectEqual(kernelTextOf({{"A", "ab*"}}), "A = a<A#1>\nA#1 = b{#1}\n");
    expectEqual(kernelTextOf({{"A", "(ab)*"}}), "A = <A#1>\nA#1 = (ab){#1}\n");
    expectEqual(kernelTextOf({{"A", "a[bc]*"}}), "A = a<A#1>\nA#1 = [bc]{#1}\n");
    expectEqual(kernelTextOf({{"A", "a<A>?"}}), "A = a(<A>|())\n");
    expectEqual(kernelTextOf({{"A", R"(a\.*)"}}), "A = a<A#1>\nA#1 = \\.{#1}\n");
    expectEqual(kernelTextOf("ab{n}"), "ab{n}\n");
    expectEqual(kernelTextOf("a|bc{n}"), "a|bc{n}\n");
}

TEST_CASE(translationCopiesAConstantRepetitionOfAnOpenBody)
{
    expectEqual(kernelTextOf("(a{n}b){3}"), "a{n}ba{n}ba{n}b\n");
    expectEqual(kernelTextOf("(a{n}b){1,3}"), "a{n}b(a{n}b|())(a{n}b|())\n");
    expectEqual(kernelTextOf("(a{n}b)?c{n}"), "(a{n}b|())c{n}\n");
    expectEqual(kernelTextOf("(a{n}b){0}c"), "()c\n");
    expectEqual(kernelTextOf("(a{n}b){,1}"), "a{n}b|()\n");
}

TEST_CASE(translationSharesTheCopiesInsteadOfDuplicatingThem)
{
    const KernelPattern kernel = kernelOf("(a{n}b){3}");
    const Concatenation& copies = std::get<Concatenation>(kernel.expressions[kernel.rules[0].body]);
    expectTrue(copies.parts.size() == 3 && copies.parts[0] == copies.parts[1] && copies.parts[1] == copies.parts[2], "the three copies are one expression");
}

TEST_CASE(translationBindsAComputedCountToAFreshVariable)
{
    expectEqual(kernelTextOf("a{n}b{2*n+1}"), "a{n}b{#1} where 2*n - #1 + 1 <= 0 and -2*n + #1 - 1 <= 0\n");
    expectEqual(kernelTextOf("a{n}b{n,}c{,n}d{n,2*n}"), "a{n}b{#1}c{#2}d{#3} where n - #1 <= 0 and -n + #2 <= 0 and n - #3 <= 0 and -2*n + #3 <= 0\n");
    expectEqual(kernelTextOf({"a{n}b{(n)}", "n >= 1"}), "a{n}b{n} where -n + 1 <= 0\n");
    expectEqual(kernelTextOf("a{ n }b{ 2 * n + 1 }"), kernelTextOf("a{n}b{2*n+1}"));
}

TEST_CASE(translationJoinsTheWrittenConditionAndTheGeneratedOnes)
{
    expectEqual(kernelTextOf({"a{n}b{n+1}", "n >= 2"}), "a{n}b{#1} where -n + 2 <= 0 and n - #1 + 1 <= 0 and -n + #1 - 1 <= 0\n");
}

// ─── Static rules ────────────────────────────────────────────────────────────

TEST_CASE(translationRefusesACallToARuleThatWasNotGiven)
{
    expectRefusal({{"A", "<B>"}}, "expression of rule A, column 1", "rule B is not defined: A was not given a rule of that name");

    Rule digit("Digit", "[0-9]");
    Rules number("Number", "<Digit>+", digit);
    Rules sum("Sum", R"(<Number>(\+<Digit>)*)", number);
    expectDiagnosticAt(refusalsOf(Pattern::compile(sum)), "expression of rule Sum, column 12", "rule Digit is not defined: Sum was not given a rule of that name");
    sum.add(digit);
    expectTrue(Pattern::compile(sum)->accepts("12+3") && !Pattern::compile(sum)->accepts("12+34"), "the rule is seen once it is given");

    Rules withoutName(Rule("", "<Number>,<Digit>"), number);
    expectDiagnosticAt(refusalsOf(Pattern::compile(withoutName)), "expression, column 10", "rule Digit is not defined: the rule without a name was not given a rule of that name");
}

TEST_CASE(translationRefusesInARuleTheCallOfAnotherRule)
{
    constexpr std::string_view refusal = "a Rule calls no rule but itself. To call another rule, make it a Rules and give it that rule";
    const Rule key("Key", R"(<Word>(\.<Word>)*)");
    const Diagnostics alone = refusalsOf(Pattern::compile(key));
    expectEqual(alone.size(), std::size_t{2});
    expectDiagnosticAt(alone, "expression of rule Key, column 1", std::format("rule Word is not defined: {}", refusal));
    expectDiagnosticAt(alone, "expression of rule Key, column 10", refusal);

    const Rule word("Word", "[a-z]+");
    const Rules entry("Entry", "<Key>=<Word>", key, word);
    expectDiagnosticAt(refusalsOf(Pattern::compile(entry)), "expression of rule Key, column 1", "rule Word is not defined: a Rule calls no rule but itself");

    expectDiagnosticAt(refusalsOf(Pattern::compile("a<Missing>*")), "expression, column 2",
        "rule Missing is not defined: a rule without a name calls no rule. To call rules, make it a Rules and give them to it");
    expectDiagnosticAt(refusalsOf(Pattern::compile(Rule("", "<Missing>"))), "expression, column 1", "a rule without a name calls no rule");
    expectDiagnosticAt(refusalsOf(Pattern::compile(Rules(Rule("", "<Missing>")))), "expression, column 1",
        "rule Missing is not defined: the rule without a name was not given a rule of that name");
}

TEST_CASE(translationLetsARuleCallItself)
{
    const Rule balanced("S", R"(\(<S>\)<S>|())");
    const auto pattern = Pattern::compile(balanced);
    expectTrue(pattern.has_value() && pattern->warnings().empty(), "a Rule calls itself by its own name");
    expectTrue(pattern->accepts("(())()") && pattern->accepts("") && !pattern->accepts("(()"), "balanced parentheses");
    expectEqual(pattern->_show(), "S = \\(<S>\\)<S>|()\n");

    const Rule group("Group", R"(\[<Group>*\])");
    const Rule word("Word", "[a-z]+");
    const Rules value("Value", "<Word>|<Group>", word, group);
    const auto values = Pattern::compile(value);
    expectTrue(values && values->warnings().empty() && values->accepts("[[][[]]]") && values->accepts("abc") && !values->accepts("[abc]"), "a Rule that calls itself, given to a Rules");
    expectEqual(values->show(), "Value = <Word>|<Group>\n  Word = [a-z]+\n  Group = \\[<Group>*\\]\n");

    const Rules itselfAsRules("S", R"(\(<S>\)<S>|())");
    expectTrue(Pattern::compile(itselfAsRules)->accepts("(())()"), "a Rules calls itself too");
}

TEST_CASE(translationRefusesTwoRulesOfOneNameGivenToTheSameRules)
{
    Rule lower("Word", "[a-z]+");
    Rule shortWord("Word", R"(\w{n})", "1 <= n <= 8");
    Rule group("Group", "x");
    Rules value("Value", "<Word>|<Group>", shortWord, group, lower);
    const Diagnostics refusals = refusalsOf(Pattern::compile(value));
    expectEqual(refusals.size(), std::size_t{1});
    expectDiagnosticAt(refusals, "", "rule Value is given two rules named Word: <Word> could be either");

    Rule another("Word", "[A-Z]+");
    value.add(another);
    expectEqual(refusalsOf(Pattern::compile(value)).size(), std::size_t{1});

    Rule ownName("Value", "v");
    Rules bearingItsName("Value", "<Value>?x", ownName);
    expectDiagnosticAt(refusalsOf(Pattern::compile(bearingItsName)), "", "rule Value is given a rule that bears its own name: <Value> could be either");

    Rules withoutName(Rule("", "<Word>"), lower, shortWord);
    expectDiagnosticAt(refusalsOf(Pattern::compile(withoutName)), "", "the rule without a name is given two rules named Word: <Word> could be either");
}

TEST_CASE(translationKeepsApartTwoRulesOfOneNameGivenToDifferentRules)
{
    Rule lower("Word", "[a-z]+");
    Rule any("Word", R"(\w+)");
    Rules key("Key", "<Word>", lower);
    Rules line("Line", "<Key>: <Word>", key, any);
    const Pattern pattern = PatternTesting::patternOf(Pattern::compile(line));
    expectTrue(pattern.warnings().empty(), "no warning");
    expectTrue(pattern.accepts("name: Value42") && !pattern.accepts("Name: value") && !pattern.accepts("name: va-lue"), "each Word is the one its Rules was given");
    expectEqual(pattern._show(),
        "Line = <Key>: <Line.Word>\n"
        "Key = <Line.Key.Word>\n"
        "Line.Key.Word = <Line.Key.Word#1>\n"
        "Line.Word = <Line.Word#1>\n"
        "Line.Key.Word#1 = [a-z]{#1} where -#1 + 1 <= 0\n"
        "Line.Word#1 = \\w{#1} where -#1 + 1 <= 0\n");
}

TEST_CASE(translationReportsEveryStaticErrorInTheOrderOfTheRules)
{
    const Diagnostics refusals = refusalsOf(PatternTesting::compile({{"A", "<B><C><D>", "q > 0"}, {"D", "(a{n})*"}}));
    expectEqual(refusals.size(), std::size_t{4});
    expectTrue(refusals[0].message.contains("rule B") && refusals[1].message.contains("rule C") && refusals[2].message.contains("q counts nothing")
            && refusals[3].message.contains("inside a loop"),
        "rule after rule, and in a rule its expression before its condition");
}

TEST_CASE(translationRefusesARepetitionCountedByAVariableInsideALoop)
{
    constexpr std::string_view refusal = "a repetition counted by a variable cannot be inside a loop: every turn would need its own value. Give the loop body its own rule";
    expectRefusal("(a{n}b)*", "expression, column 2", refusal);
    expectRefusal("(a{n}b)+", "expression, column 2", refusal);
    expectRefusal("(a{n}b){2,}", "expression, column 2", refusal);
    expectRefusal("(a{n}){m}", "expression, column 1", refusal);
    expectRefusal("a{n}(bc{n}){n+1}", "expression, column 7", refusal);
    expectRefusal("(x|a(b{n})?){k}", "expression, column 5", refusal);
    expectRefusal("(a{2*n}b)*c{n}", "expression, column 2", refusal);
}

TEST_CASE(translationReportsOnceARepetitionThatSeveralLoopsSurround)
{
    for (const char* expression : {"((a{n})*)*", "((a{n})+){2,}", "(((a{n})*){m})?"}) {
        const auto pattern = PatternTesting::compile(expression);
        expectTrue(!pattern && pattern.error().size() == 1, "one refusal");
    }
    const auto twoMistakes = PatternTesting::compile("(((a{n}){m}){k})*");
    expectTrue(!twoMistakes && twoMistakes.error().size() == 2, "a{n} inside {m}, and what {k} repeats inside the star");
    const auto oneLimit = PatternTesting::compile("(((a{n}){1000}){1000}){1000}");
    expectTrue(!oneLimit && oneLimit.error().size() == 1, "the copy limit is reported where it is first exceeded");
}

TEST_CASE(translationSaysNothingOfTheVariablesOfARuleWhoseLoopIsRefused)
{
    for (const TestedRules& rules : std::vector<TestedRules>{{"(a{n}){m}", "n == m"}, {"((a{n})*)*", "n > 2"}, {"(a{n}b{m})+", "n < m"}}) {
        const auto pattern = PatternTesting::compile(rules);
        expectTrue(!pattern && pattern.error().size() == 1 && pattern.error()[0].message.contains("inside a loop"), "the loop alone is reported");
    }
    const auto otherRule = PatternTesting::compile({{"A", "(a{n})*<B>"}, {"B", "b", "k > 0"}});
    expectTrue(!otherRule && otherRule.error().size() == 2, "the other rules are still checked");
}

TEST_CASE(translationAcceptsUnderALoopWhatIsARuleOfItsOwn)
{
    expectEqual(kernelTextOf({{"A", "<P>*"}, {"P", "a{n}b{n}"}}), "A = <A#1>\nP = a{n}b{n}\nA#1 = <P>{#1}\n");
    expectEqual(kernelTextOf({{"A", "<P>{k}c{k}"}, {"P", "a{n}b{n}"}}), "A = <P>{k}c{k}\nP = a{n}b{n}\n");
    expectEqual(kernelTextOf({{"A", "(a{3}b)*"}}), "A = <A#2>\nA#1 = a{#1} where -#1 + 3 <= 0 and #1 - 3 <= 0\nA#2 = (<A#1>b){#1}\n");
}

TEST_CASE(translationKeepsTheVariablesOfEachRuleApart)
{
    expectEqual(kernelTextOf({{"A", "<B>a{n}<C>", "n >= 1"}, {"B", "b{n}", "n >= 2"}, {"C", "c{n}c{m}"}}),
        "A = <B>a{n}<C> where -n + 1 <= 0\nB = b{n} where -n + 2 <= 0\nC = c{n}c{m}\n");
    expectRefusal({{"A", "<B>a{n}", "m > 0"}, {"B", "b{m}"}}, "condition of rule A, column 1", "variable m counts nothing");
}

TEST_CASE(translationRefusesAConditionOnAVariableThatSomePathDoesNotBind)
{
    constexpr std::string_view refusal = "variable n has no value on some path: a branch of this rule goes through no repetition {n}. Give the branch that uses n its own rule";
    expectRefusal({"a{n}|x", "n >= 5"}, "condition, column 1", refusal);
    expectRefusal({"(a{n})?b", "n >= 5"}, "condition, column 1", refusal);
    expectRefusal({"a{n}|b{m}", "m == n"}, "condition, column 6", refusal);
}

TEST_CASE(translationRefusesAComputedCountThatSomePathDoesNotGoThrough)
{
    constexpr std::string_view refusal =
        "a computed count is a condition on the whole rule, and some path of the rule does not go through this repetition. Give the branch that holds it its own rule";
    expectRefusal("a{n}(x|b{n+1})", "expression, column 8", refusal);
    expectRefusal("a{n}x|a{n}b{n-2}", "expression, column 11", refusal);
    expectRefusal("a{n}(b{n,2*n})?", "expression, column 5", refusal);
    expectRefusal("a{n}(b{n+1}|cd{n+1})", "expression, column 6", refusal);
    expectRefusal("a{n}(b{n+1}|cd{n+1})", "expression, column 14", refusal);
    expectRefusal({{"B", "a<B>?|b{n}a{n+1}"}}, "expression of rule B, column 11", refusal);
}

TEST_CASE(translationRefusesAComputedCountOnAVariableThatSomePathDoesNotBind)
{
    expectRefusal("(a{n}|x)b{n+1}", "expression, column 11", "variable n has no value on some path");
    expectRefusal("(a{n})?b{n,}", "expression, column 10", "variable n has no value on some path");
}

TEST_CASE(translationAcceptsAComputedCountThatEveryPathGoesThrough)
{
    expectEqual(kernelTextOf({{"B", "a<B>?|<C>"}, {"C", "b{n}a{n+1}"}}), "B = a(<B>|())|<C>\nC = b{n}a{#1} where n - #1 + 1 <= 0 and -n + #1 - 1 <= 0\n");
    expectEqual(kernelTextOf("(a{n+1}b{n}){2}"), "a{#1}b{n}a{#1}b{n} where n - #1 + 1 <= 0 and -n + #1 - 1 <= 0\n");
    expectEqual(kernelTextOf("(a{n}|b{n})d{n,}"), "(a{n}|b{n})d{#1} where n - #1 <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{n}(<B>|c<B>)"}, {"B", "b{n}e{n+1}"}}), "A = a{n}(<B>|c<B>)\nB = b{n}e{#1} where n - #1 + 1 <= 0 and -n + #1 - 1 <= 0\n");
}

TEST_CASE(translationRefusesAVariableThatCountsNothing)
{
    expectRefusal({"a{n}", "n == m"}, "condition, column 6",
        "variable m counts nothing: no repetition of this rule is written {m}, and the variables of another rule are not seen from here. A variable that only helps a condition is declared by (){m}");
    expectRefusal("a{2*n}", "expression, column 5", "variable n counts nothing");
    expectRefusal({"a", "k >= 0"}, "condition, column 1", "variable k counts nothing");
    expectRefusal("a{n}b{n,m}", "expression, column 9", "variable m counts nothing");
}

TEST_CASE(translationReportsAnUnboundVariableOnce)
{
    const auto pattern = PatternTesting::compile({"a", "k >= 0 and k <= 5 and k != 3"});
    expectTrue(!pattern.has_value() && pattern.error().size() == 1, "one refusal for the three mentions");
}

TEST_CASE(translationAcceptsAConditionWhenEveryPathBindsItsVariables)
{
    expectEqual(kernelTextOf({"(a{n}|b{n}c)d{m}", "n < m"}), "(a{n}|b{n}c)d{m} where n - m + 1 <= 0\n");
    expectEqual(kernelTextOf("(){q}a{2*q}"), "(){q}a{#1} where 2*q - #1 <= 0 and -2*q + #1 <= 0\n");
    expectEqual(kernelTextOf({"(a{n}b){2}c", "n >= 1"}), "a{n}ba{n}bc where -n + 1 <= 0\n");
}

TEST_CASE(translationLeavesAVariableWithoutConditionFreeToBeBoundOnSomePathsOnly)
{
    expectEqual(kernelTextOf("(a{n}|x)c{n}"), "(a{n}|x)c{n}\n");
}

TEST_CASE(translationRefusesWhatIsNotLinear)
{
    expectRefusal({"a{n}b{m}", "n * m == 6"}, "condition, column 1", "conditions are linear: one side of `*` must be a constant");
    expectRefusal("a{n}b{n*n}", "expression, column 7", "conditions are linear");
    expectRefusal({"a{n}", "n % 0 == 1"}, "condition, column 5", "the right side of `%` must be a positive integer constant");
    expectRefusal({"a{n}", "5 % n == 1"}, "condition, column 5", "positive integer constant");
    expectRefusal({"a{n}", "n % -2 == 1"}, "condition, column 5", "positive integer constant");
}

TEST_CASE(translationRefusesImpossibleConstantCounts)
{
    expectRefusal("a{5,2}", "expression, column 1", "the largest count, 2, is below the smallest, 5");
    expectRefusal("(a{n}){5,2}", "expression, column 1", "the largest count, 2, is below the smallest, 5");
    expectRefusal("xa{3-5}", "expression, column 2", "a count cannot be negative");
    expectRefusal("(a{n}b){1001}", "expression, column 1", "written out as 1001 copies of its body, because it holds a repetition counted by a variable; the limit is 1000");
    expectTrue(refusalsOf(PatternTesting::compile("a{n}b{n*n,3}")).size() == 1 && refusalsOf(PatternTesting::compile("a{n}b{3,n*n}")).size() == 1, "a count that is refused is not compared with the other one");
}

TEST_CASE(translationMultipliesTheCopiesOfRepetitionsInsideOneAnother)
{
    expectEqual(kernelOf("((a{n}b){10}){100}").rules.size(), std::size_t{1});
    expectRefusal("((a{n}b){10}){101}", "expression, column 1", "written out as 101 copies of a body that is already 10 copies");
    expectRefusal("(((a{n}){1000}){1000}){1000}", "expression, column 1", "written out as 1000 copies of a body that is already 1000 copies");
    expectRefusal("((a{n}){30}(b{m}){2}){40}", "expression, column 1", "written out as 40 copies of a body that is already 30 copies");
    expectEqual(kernelOf("(((a{n}){2}(b{m}|c){3})?){2}").rules.size(), std::size_t{1});
    expectEqual(kernelOf("((a{n}){1000}b*){1}(c{m}){1000}").rules.size(), std::size_t{2});
    expectRefusal("(a{n}){9223372036854775807}", "expression, column 1", "the limit is 1000");
}

TEST_CASE(translationAcceptsLargeConstantCountsOfClosedBodies)
{
    expectEqual(kernelTextOf({{"A", "a{1000000}"}}), "A = <A#1>\nA#1 = a{#1} where -#1 + 1000000 <= 0 and #1 - 1000000 <= 0\n");
    expectEqual(kernelOf("(a{n}b){1000}").rules.size(), std::size_t{1});
}

TEST_CASE(translationRefusesNumbersOutsideTheSixtyFourBitRange)
{
    expectRefusal({"a{n}", "n * 9223372036854775807 * 2 == 0"}, "condition, column 1", "this number leaves the range of 64-bit integers");
    expectRefusal({"a{n}", "9223372036854775807 + 1 == n"}, "condition, column 1", "64-bit");
    expectRefusal({"a{n}", "9223372036854775807 <= -n - 2"}, "condition, column 1", "64-bit");
    expectRefusal("a{n}b{n-9223372036854775807-1}", "expression, column 5", "64-bit");
    expectRefusal({"a{n}", "(n-9223372036854775807-1) % 3 == 0"}, "condition, column 1", "64-bit");
}

TEST_CASE(translatedRulesAreWellFormedKernels)
{
    const std::vector<TestedRules> everyRules{{{"S", R"(\(<S>\)<S>|())"}}, "(ab)*[a-z]+.?c{3}d{2,}e{,4}f{2,4}", {"a{n}b{m}", "(n - m) % 2 == 0 and n != m"},
        {{"A", "(a{n}b){1,3}<Odd>*"}, {"Odd", "c{k}", "k % 2 == 1"}}};
    for (const TestedRules& rules : everyRules) {
        expectTrue(wellFormednessViolations(kernelOf(rules)).empty(), "no violation");
    }
}

// ─── Warnings ────────────────────────────────────────────────────────────────

TEST_CASE(translationWarnsAboutABareWordThatIsTheNameOfARuleItMayCall)
{
    Rule line("Line", "a{n}b{n};");
    Rules lines("Lines", "Line*", line);
    expectDiagnosticAt(warningsOf(Pattern::compile(lines)), "expression of rule Lines, column 1", "`Line` is the name of a rule: write <Line> to call it");
    expectTrue(Pattern::compile(lines)->accepts("Lin") && Pattern::compile(lines)->accepts("Lineee") && !Pattern::compile(lines)->accepts("ab;"), "the letters stay letters");
    expectWarning({{"S", "(S)|x"}}, "expression of rule S, column 2", "`S` is the name of a rule");
    expectWarning({{"A", "a_1|<a_1>"}, {"a_1", "x"}}, "expression of rule A, column 1", "`a_1` is the name of a rule");
}

TEST_CASE(translationDoesNotWarnAboutTheNameOfARuleGivenToAnotherRules)
{
    Rule word("Word", "[a-z]+");
    Rules key("Key", "<Word>", word);
    Rules entry("Entry", "Word=<Key>", key);
    expectTrue(warningsOf(Pattern::compile(entry)).empty(), "Word was given to Key: in Entry it is a word like any other");
}

TEST_CASE(translationWarnsAboutTheNameOfTheRuleItselfWhereACallMayBeMeant)
{
    const auto columnsOfTheWarnings = [](const char* name, const char* expression) {
        std::string columns;
        for (const Diagnostic& warning : warningsOf(Pattern::compile(Rule(name, expression)))) {
            expectEqual(warning.message, std::format("`{0}` is the name of a rule: write <{0}> to call it", name));
            columns += std::format("{} ", warning.span.begin + 1);
        }
        return columns;
    };
    expectEqual(columnsOfTheWarnings("S", R"(\(S\)S|())"), "3 6 ");
    expectEqual(columnsOfTheWarnings("Group", R"(\[Group*\])"), "3 ");
    expectEqual(columnsOfTheWarnings("Group", R"(\[Group?\])"), "3 ");
    expectEqual(columnsOfTheWarnings("Group", R"(\[Group{,7}\])"), "3 ");
    expectEqual(columnsOfTheWarnings("Group", R"(\[Group{n}\])"), "3 ");
    expectEqual(columnsOfTheWarnings("Group", R"(\[(x|Group)*\])"), "6 ");
    expectEqual(columnsOfTheWarnings("Group", R"(\[(x|Group)\])"), "6 ");
    expectEqual(columnsOfTheWarnings("Group", R"(\[(xGroup|Group){2}\])"), "11 ");
    expectEqual(columnsOfTheWarnings("List", "x|List,x"), "3 ");
    expectEqual(columnsOfTheWarnings("a", "a|a,b|b"), "3 ");
    for (const auto& [name, expression] : {std::pair{"if", "if"}, {"if", "if|IF"}, {"if", "IF|if|If"}, {"if", "(if|IF)"}, {"print", R"(print \w+)"}, {"and", R"(\s*and\s+)"}, {"return", "return|return x"},
             {"Group", R"(\[Group+\])"}, {"Group", R"(\[Group{2,}\])"}, {"Group", R"(\[(Group|Group x){2}\])"}, {"Word", "Word+"}, {"a", "a|a|a"}}) {
        expectEqual(columnsOfTheWarnings(name, expression), "");
    }

    Rule value("Value", "[0-9]+");
    expectTrue(warningsOf(Pattern::compile(Rules("print", "print <Value>", value))).empty(), "a Rules is named after a word that it matches as well");
    const Diagnostics forgottenInARules = warningsOf(Pattern::compile(Rules("Sum", R"(Sum\+<Value>|<Value>)", value)));
    expectTrue(forgottenInARules.size() == 1 && forgottenInARules[0].message.starts_with("`Sum` is the name of a rule"), "and forgets the brackets of a call to itself as well");
}

TEST_CASE(translationWarnsOnceAboutTheInvisibleCharactersOfAnExpression)
{
    const Diagnostics one = warningsOf(Pattern::compile("a\u00A0b"));
    expectTrue(one.size() == 1 && one.placeOf(one[0]) == "expression, column 2", "the warning stands where the character does");
    expectEqual(one[0].message, "a no-break space (U+00A0) stands here, where it cannot be seen; write \\u{A0} if it is meant");
    const Diagnostics several = warningsOf(Pattern::compile("\uFEFFa[\u200B ]\u202F"));
    expectEqual(several.size(), std::size_t{1});
    expectDiagnosticAt(several, "expression, column 1",
        "a byte order mark (U+FEFF) stands here, where it cannot be seen; write \\u{FEFF} if it is meant. It is the first of 3 such characters in this expression");
    expectTrue(Pattern::compile("a\u00A0b")->accepts("a\u00A0b") && !Pattern::compile("a\u00A0b")->accepts("a b"), "the character is matched as it is written");
    expectTrue(warningsOf(Pattern::compile(R"(a\u{A0}b[\u{FEFF}])")).empty(), "written as an escape, it can be seen");
    expectTrue(warningsOf(Pattern::compile("\u2764\uFE0F|\U0001F468\u200D\U0001F469")).empty(), "what an emoji is made of is there on purpose");

    Rule word("Word", "\u00A0\u00A0");
    Rules line("Line", "Word\u2009<Word>", word);
    const Diagnostics ofTwoRules = warningsOf(Pattern::compile(line));
    expectEqual(ofTwoRules.size(), std::size_t{3});
    expectTrue(ofTwoRules[0].message.starts_with("`Word` is the name of a rule") && ofTwoRules[1].message.starts_with("a space of another width (U+2009)")
            && ofTwoRules[2].message.contains("the first of 2 such characters"),
        "each expression says its own, in the order of what it holds");
}

TEST_CASE(translationWarnsAboutEachBareWordThatIsTheNameOfARule)
{
    const Pattern pattern = compiled({{"A", "B|<B>|C B<C>"}, {"B", "b"}, {"C", "c<B>"}});
    expectEqual(pattern.warnings().size(), std::size_t{3});
    expectEqual(pattern.warnings().placeOf(pattern.warnings()[0]), "expression of rule A, column 1");
    expectEqual(pattern.warnings().placeOf(pattern.warnings()[1]), "expression of rule A, column 7");
    expectEqual(pattern.warnings().placeOf(pattern.warnings()[2]), "expression of rule A, column 9");
}

TEST_CASE(translationLooksAtWholeWordsOnlyWhenItWarns)
{
    for (const TestedRules& rules : std::vector<TestedRules>{{{"A", "Liner<Line>"}, {"Line", "x"}}, {{"A", "aLine<Line>"}, {"Line", "x"}}, {{"A", "[Line]<Line>"}, {"Line", "x"}},
             {{"A", "L[i]ne<Line>"}, {"Line", "x"}}, {{"A", R"(\u{4C}ine<Line>)"}, {"Line", "x"}}, {{"A", "<Line>"}, {"Line", "x"}}, {{"S", "aSb|()"}}, {{"n", "a{n}"}}}) {
        expectTrue(compiled(rules).warnings().empty(), "no warning");
    }
}

TEST_CASE(translationWarnsAboutARuleThatIsGivenAndNeverCalled)
{
    Rule line("Line", "a");
    Rule other("Other", "b");
    Rules lines("Lines", "x*<Other>", line, other);
    const Diagnostics warnings = warningsOf(Pattern::compile(lines));
    expectEqual(warnings.size(), std::size_t{1});
    expectDiagnosticAt(warnings, "", "rule Line is never used: Lines is given it and never calls it");

    Rules withoutName(Rule("", "x*"), line);
    expectDiagnosticAt(warningsOf(Pattern::compile(withoutName)), "", "rule Line is never used: the rule without a name is given it and never calls it");
}

TEST_CASE(translationLooksAtEachRulesOnItsOwnWhenItWarns)
{
    Rule line("Line", "a");
    Rules calling("Calling", "<Line>", line);
    Rules notCalling("NotCalling", "<Calling>", calling, line);
    const Diagnostics warnings = warningsOf(Pattern::compile(notCalling));
    expectEqual(warnings.size(), std::size_t{1});
    expectDiagnosticAt(warnings, "", "rule Line is never used: NotCalling is given it and never calls it");

    for (const TestedRules& rules : std::vector<TestedRules>{{{"A", "<B>*"}, {"B", "b"}}, {{"A", "(x|(<B>y){2,3})?"}, {"B", "b"}}, {{"A", "(<B>a{n}){3}"}, {"B", "b"}},
             {{"A", "<B>"}, {"B", "<C>"}, {"C", "<A>|c"}}, {{"A", "<A>a|()"}}}) {
        expectTrue(compiled(rules).warnings().empty(), "no warning");
    }
}

TEST_CASE(translationGivesItsWarningsInTheOrderOfTheRules)
{
    Rule third("C", "c");
    Rules second("B", "C|b", third);
    Rules first("A", "<B>B", second);
    const Diagnostics warnings = warningsOf(Pattern::compile(first));
    expectEqual(warnings.size(), std::size_t{3});
    expectTrue(warnings[0].message.contains("`B` is the name of a rule") && warnings[1].message.contains("`C` is the name of a rule") && warnings[2].message.contains("rule C is never used"),
        "rule after rule: a rule that is not called is spoken of in its turn, after the rule that was given it");
}
