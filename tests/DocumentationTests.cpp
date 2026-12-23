#include "Algex/Algex.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <cstddef>
#include <expected>
#include <format>
#include <source_location>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// What docs/ and README.md show, checked: a change that makes one of these tests fail makes a document wrong.

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::expectAccepted;
using PatternTesting::expectDiagnosticAt;
using PatternTesting::expectRefusal;
using PatternTesting::expectRefused;
using PatternTesting::kernelTextOf;
using PatternTesting::prefixOf;
using PatternTesting::refusalsOf;
using PatternTesting::TestedRules;
using PatternTesting::warningsOf;
using Testing::expectEqual;
using Testing::expectTrue;

// ─── README.md ───────────────────────────────────────────────────────────────

TEST_CASE(documentedReadmeTableOfThreeRules)
{
    expectAccepted({{"S", R"(\(<S>\)<S>|())"}}, {"", "(())()"});
    expectRefused({{"S", R"(\(<S>\)<S>|())"}}, {"(()", ")("});
    expectAccepted({{"ABC", "a{n}b{n}c{n}"}}, {"", "aabbcc"});
    expectRefused({{"ABC", "a{n}b{n}c{n}"}}, {"aabbc", "abcabc"});
    expectAccepted({{"SUM", "a{n}b{m}a{p}", "p == n + m"}}, {"aabaaa", "aaaa"});
    expectRefused({{"SUM", "a{n}b{m}a{p}", "p == n + m"}}, {"aaa", "abaaa"});
}

TEST_CASE(documentedReadmePatternWithoutName)
{
    const auto pattern = Pattern::compile("a{n}b{m}a{p}", "p == n + m");
    expectTrue(pattern.has_value() && std::format("{}", pattern->warnings()).empty(), "accepted, and nothing is printed when there is no warning");
    expectTrue(pattern->accepts("aabaaa") && !pattern->accepts("aabaa"), "the two words of the example");
    expectEqual(pattern->show(), "a{n}b{m}a{p} where p == n + m\n");
    expectEqual(pattern->_show(), "a{n}b{m}a{p} where -n - m + p <= 0 and n + m - p <= 0\n");
}

TEST_CASE(documentedReadmeExplanationOfAPatternWithoutName)
{
    const Pattern pattern = compiled({"a{n}b{m}a{p}", "p == n + m"});
    expectEqual(pattern.explain("aabaaa"), "accepted\n    the pattern \"aabaaa\" with n = 2, m = 1, p = 3\n");
    expectEqual(pattern.explain("aabaa"),
        "refused at column 6: the word cannot end here\n"
        "    aabaa\n"
        "         ^\n"
        "    the pattern read \"aabaa\" with n = 2, m = 1, p = 2: p == n + m does not hold\n"
        "    the pattern with n = 2, m = 1 expects `a`\n");
}

TEST_CASE(documentedReadmeExamplesOfWords)
{
    const auto address = Pattern::compile(R"(\w+@\w+\.(com|org))");
    expectTrue(address->generate(3) == std::vector<std::string>{"a@a.com", "a@a.org", "a@b.com"}, "the first ones");
    expectTrue(address->generate(3, 6) == std::vector<std::string>{"sUJvoTS@DV6w.com", "z@AlNGmG.org", "pp@N.com"}, "drawn with seed 6");
    expectEqual(compiled("[ab]{1,2}").generate(100).size(), std::size_t{6});
    expectTrue(compiled({"a{n}", "n == 1000000"}).generate(1, 1) == std::vector{std::string(1'000'000, 'a')}, "a draw writes a million letters at once");
}

TEST_CASE(documentedReadmeReport)
{
    Rule word("Word", R"(\w+)");
    Rule comment("Comment", R"(#[^\n]*\n)");
    Rule bar("Bar",
        R"(\[)"           // opening bracket
        R"(={n}-{m})"     // n signs "=", then m signs "-"
        R"(\])",          // closing bracket
        "n + m == 10");

    Rules line("Line", R"(<Word>: <Bar>\n)", word, bar);
    Rules report("Report", "(<Line>|<Comment>)*", line, comment);

    auto pattern = Pattern::compile(report);
    expectTrue(pattern.has_value() && pattern->warnings().empty(), "the report compiles without a warning");
    expectTrue(pattern->accepts("# build status\ncpu: [=======---]\ndisk: [==--------]\n"), "the report of the example");
    expectTrue(!pattern->accepts("ram: [=====----]\n"), "5 + 4 is not 10");

    expectEqual(pattern->explain("# build status\ncpu: [=======---]\n"),
        "accepted\n"
        "    Report \"# build status\\ncpu: [=======---]\\n\"\n"
        "      Comment \"# build status\\n\"\n"
        "      Line \"cpu: [=======---]\\n\"\n"
        "        Word \"cpu\"\n"
        "        Bar \"[=======---]\" with n = 7, m = 3\n");
    expectEqual(pattern->explain("ram: [=====----]\n"),
        "refused at line 1, column 17: `\\n` cannot come here\n"
        "    ram: [=====----]\n"
        "                    ^\n"
        "    Bar from column 6 read \"[=====----]\" with n = 5, m = 4: n + m == 10 does not hold\n");
    expectEqual(pattern->explain("ram : [=======---]\n"),
        "refused at line 1, column 4: ` ` cannot come here\n"
        "    ram : [=======---]\n"
        "       ^\n"
        "    Word expects `\\w`\n"
        "    Line expects `:`\n");

    bar.setCondition("n + m == 20");
    pattern = Pattern::compile(report);
    expectTrue(pattern->accepts("cpu: [==============------]\n"), "the report refers to bar: it follows");
    expectEqual(pattern->show(),
        "Report = (<Line>|<Comment>)*\n"
        "  Line = <Word>: <Bar>\\n\n"
        "    Word = \\w+\n"
        "    Bar = \\[={n}-{m}\\] where n + m == 20\n"
        "  Comment = #[^\\n]*\\n\n");

    Rules reportThatCallsWord("Report", "(<Line>|<Comment>|<Word>)*", line, comment);
    expectDiagnosticAt(refusalsOf(Pattern::compile(reportThatCallsWord)), "expression of rule Report, column 19",
        "rule Word is not defined: Report was not given a rule of that name");
    expectTrue(Pattern::compile(Rules("S", R"(\(<S>\)<S>|())"))->accepts("(())()"), "a rule that calls itself is a Rules that was given nothing");

    comment.setName("Remark");
    const auto renamed = Pattern::compile(report);
    expectTrue(!renamed && renamed.error()[0].message == "rule Comment is not defined: Report was not given a rule of that name",
        "the next compilation says that the old name is not defined");
}

TEST_CASE(documentedReadmeLifetimeOfTheRules)
{
    const Rules writtenInPlace("Line", "<Word>;", Rule("Word", "[a-z]+"));
    expectTrue(Pattern::compile(writtenInPlace)->accepts("abc;") && !Pattern::compile(writtenInPlace)->accepts("abc"), "a rule may be written in place");
    const auto lineOfRulesThatAreGone = [] {
        const Rule word("Word", "[a-z]+");
        return Rules("Line", "<Word>;", word);
    };
    expectTrue(Pattern::compile(lineOfRulesThatAreGone())->accepts("abc;"), "a function may build its rules and return the Rules that calls them");
}

TEST_CASE(documentedReadmeMessages)
{
    Rule line("Line", "a{n}b{n};");
    Rules lines("Lines", "Line*", line);
    const std::source_location here = std::source_location::current();
    const auto pattern = Pattern::compile(lines, here);
    expectEqual(std::format("{}", pattern->warnings()),
        prefixOf(here, "warning") + "expression of rule Lines, column 1: `Line` is the name of a rule: write <Line> to call it\n    Line*\n    ^^^^\n" + prefixOf(here, "warning")
            + "rule Line is never used: Lines is given it and never calls it\n");
    expectTrue(pattern->accepts("Lin") && pattern->accepts("Line") && pattern->accepts("Lineee"), "the words of the example");

    lines.setExpression("<Lnie>*");
    const auto refused = Pattern::compile(lines, here);
    expectEqual(std::format("{}", refused.error()),
        prefixOf(here, "error") + "expression of rule Lines, column 1: rule Lnie is not defined: Lines was not given a rule of that name\n    <Lnie>*\n    ^^^^^^\n");

    line.setExpression("a{n}");
    line.setCondition("n > 0 && n < 5");
    expectEqual(std::format("{}", Pattern::compile(line, here).error()),
        prefixOf(here, "error") + "condition of rule Line, column 7: `&&` has no meaning in a condition; write `and` to join two conditions\n    n > 0 && n < 5\n          ^^\n");

    const Rule group("Group", R"(\[<Group>\])");
    expectEqual(std::format("{}", Pattern::compile(group, here)->warnings()),
        prefixOf(here, "warning") + "rule Group matches no word: every way through it calls <Group> again; a rule that calls itself needs a way that does not\n");
    expectTrue(Pattern::compile(Rule("Group", R"(\[<Group>*\])"))->warnings().empty(), "zero turns end the recursion");
}

TEST_CASE(documentedReadmeWaysToWriteAnExpression)
{
    expectAccepted("ab*", {"a", "abbb"});
    expectRefused("ab*", {"abab"});
    expectAccepted("a b", {"a b"});
    expectRefused("a b", {"ab"});
    expectAccepted("(a+)?", {"", "aaa"});
    expectAccepted(R"(\^\$)", {"^$"});
    expectAccepted({"a{n}b{m}", "n % 3 == 1 and not (m < n or m == 7)"}, {"ab", "abb", "aaaabbbb"});
    expectRefused({"a{n}b{m}", "n % 3 == 1 and not (m < n or m == 7)"}, {"aab", "a", "abbbbbbb"});
}

// ─── docs/explanations.md ────────────────────────────────────────────────────

TEST_CASE(documentedExplanationsOfARefusal)
{
    const Pattern report = compiled({{"Report", "(<Line>|<Comment>)*"}, {"Line", R"(<Word>: <Bar>\n)"}, {"Word", R"(\w+)"}, {"Bar", R"(\[={n}-{m}\])", "n + m == 10"}, {"Comment", R"(#[^\n]*\n)"}});
    expectEqual(report.explain("cpu: [=======---]\nram : [==========]\n"),
        "refused at line 2, column 4: ` ` cannot come here\n"
        "    ram : [==========]\n"
        "       ^\n"
        "    Word from column 1 expects `\\w`\n"
        "    Line from column 1 expects `:`\n");
    expectEqual(report.explain("cpu: [===========]\n"),
        "refused at line 1, column 17: `=` cannot come here\n"
        "    cpu: [===========]\n"
        "                    ^\n"
        "    Bar from column 6 with n >= 11: n + m == 10 cannot hold\n"
        "    Bar from column 6 with n = 10, m = 0 expects `]`\n");
}

// ─── docs/semantics.md ───────────────────────────────────────────────────────

TEST_CASE(documentedConsequencesOfTheEquations)
{
    expectAccepted({{"Lines", "<Line>*"}, {"Line", "a{n}b{n};"}}, {"ab;aabb;"});
    expectAccepted({"a{n}b{m}a{p}", "p == n + m"}, {"aaaa"});
    expectRefused({"a{n}b{m}a{p}", "p == n + m"}, {"aaa"});
    expectAccepted("(a{n}|x)c{n}", {"xccc"});
    expectAccepted({"(a|()){n}", "n == 3"}, {"", "a", "aa", "aaa"});
    expectRefused({"(a|()){n}", "n == 3"}, {"aaaa"});
    expectAccepted({{"S", "<S>a|b"}}, {"b", "baa"});
    expectRefused({{"A", "<A>"}}, {"", "a"});
    expectRefused("a{n}b{n}c{n}", {"aabbc"});
    expectRefused({{"S", R"(\(<S>\)<S>|())"}}, {"(()"});
}

TEST_CASE(documentedSumIsContextFree)
{
    const Pattern withCondition = compiled({{"SUM", "a{n}b{m}a{p}", "p == n + m"}});
    const Pattern withRecursionOnly = compiled({{"SUM", "a<SUM>a|<T>"}, {"T", "b<T>a|()"}});
    for (const std::string_view word : {"", "aa", "ba", "aabaaa", "abbaaa", "a", "aaa", "ab", "aabaa", "abab"}) {
        expectTrue(withCondition.accepts(word) == withRecursionOnly.accepts(word), "the condition and the recursion define the same language");
    }
    expectAccepted("a{n}b{m}c{n}d{m}", {"aabccd", "abbcdd"});
    expectRefused("a{n}b{m}c{n}d{m}", {"aabcdd"});
}

// ─── docs/syntax.md ──────────────────────────────────────────────────────────

TEST_CASE(documentedWayToShowARule)
{
    expectEqual(Pattern::compile(Rules("S", R"(\(<S>\)<S>|())"))->show(), "S = \\(<S>\\)<S>|()\n");
    expectEqual(Pattern::compile(Rule("ABC", "a{n}b{n}c{n}"))->show(), "ABC = a{n}b{n}c{n}\n");
    expectEqual(Pattern::compile(Rule("SUM", "a{n}b{m}a{p}", "p == n + m"))->show(), "SUM = a{n}b{m}a{p} where p == n + m\n");
}

TEST_CASE(documentedLeavesAndNodes)
{
    const Rule word("Word", "[a-z]+");
    const Rules line("Line", "<Word>( <Word>)*", word);
    expectTrue(Pattern::compile(line)->accepts("one two three"), "a Rules calls the rule it was given");
    expectEqual(Pattern::compile(line)->show(), "Line = <Word>( <Word>)*\n  Word = [a-z]+\n");

    const Rule balanced("S", R"(\(<S>\)<S>|())");
    expectTrue(Pattern::compile(balanced)->accepts("(())()") && Pattern::compile(balanced)->warnings().empty(), "a Rule calls itself");
    const Rule wordsAsRule("Line", "<Word>( <Word>)*");
    expectDiagnosticAt(refusalsOf(Pattern::compile(wordsAsRule)), "expression of rule Line, column 1",
        "rule Word is not defined: a Rule calls no rule but itself. To call another rule, make it a Rules and give it that rule");

    expectAccepted({{"n", "a{n}<n>?", "n >= 1"}}, {"a", "aaa"});
    expectRefused({{"n", "a{n}<n>?", "n >= 1"}}, {""});
}

TEST_CASE(documentedNamesBelongToTheRulesThatIsGivenThem)
{
    Rule lower("Word", "[a-z]+");
    Rule any("Word", R"(\w+)");
    Rules key("Key", "<Word>", lower);
    Rules line("Line", "<Key>: <Word>", key, any);
    const auto pattern = Pattern::compile(line);
    expectTrue(pattern && pattern->accepts("name: Value42") && !pattern->accepts("Name: value"), "each Word is the one its Rules was given");
    expectEqual(pattern->show(), "Line = <Key>: <Word>\n  Key = <Word>\n    Word = [a-z]+\n  Word = \\w+\n");
    expectEqual(pattern->_show(),
        "Line = <Key>: <Line.Word>\nKey = <Line.Key.Word>\nLine.Key.Word = <Line.Key.Word#1>\nLine.Word = <Line.Word#1>\n"
        "Line.Key.Word#1 = [a-z]{#1} where -#1 + 1 <= 0\nLine.Word#1 = \\w{#1} where -#1 + 1 <= 0\n");

    Rules both("Line", "<Key>: <Word> and <Word>", key, any, lower);
    expectDiagnosticAt(refusalsOf(Pattern::compile(both)), "", "rule Line is given two rules named Word: <Word> could be either");

    Rule otherLine("Line", "x");
    Rules lineGivenALine("Line", "<Key>: <Line>", key, otherLine);
    expectDiagnosticAt(refusalsOf(Pattern::compile(lineGivenALine)), "", "rule Line is given a rule that bears its own name: <Line> could be either");

    Rules oneLevelTooDeep("Line", "<Key>: <Word>", key);
    expectDiagnosticAt(refusalsOf(Pattern::compile(oneLevelTooDeep)), "expression of rule Line, column 8", "rule Word is not defined: Line was not given a rule of that name");
    oneLevelTooDeep.add(lower);
    expectTrue(Pattern::compile(oneLevelTooDeep)->accepts("name: value"), "the same rule is given to both");
    expectEqual(Pattern::compile(oneLevelTooDeep)->_show(), "Line = <Key>: <Word>\nKey = <Word>\nWord = <Word#1>\nWord#1 = [a-z]{#1} where -#1 + 1 <= 0\n");
}

TEST_CASE(documentedShowOfRulesThatCallEachOther)
{
    Rules factor("F", R"(\(<E>\)|[0-9])");
    Rules term("T", R"(<T>\*<F>|<F>)", factor);
    Rules expression("E", R"(<E>\+<T>|<T>)", term);
    factor.add(expression);
    const auto pattern = Pattern::compile(expression);
    expectTrue(pattern && pattern->warnings().empty() && pattern->accepts("1+2*(3+4)") && !pattern->accepts("1+*2"), "three Rules that close a cycle");
    expectEqual(pattern->show(),
        "E = <E>\\+<T>|<T>\n"
        "  T = <T>\\*<F>|<F>\n"
        "    F = \\(<E>\\)|[0-9]\n"
        "      E = <E>\\+<T>|<T>\n"
        "        \u2026\n");
}

TEST_CASE(documentedWaysToWriteWhatARuleMatches)
{
    expectAccepted("ab*|c", {"a", "abbb", "c"});
    expectRefused("ab*|c", {"ac", "bc", "abab"});
    expectAccepted("(x{2}){3}", {"xxxxxx"});
    expectRefused("(x{2}){3}", {"xxxxx"});
    expectAccepted("...", {"a\nb"});
    expectAccepted("[]|a", {"a"});
    expectAccepted("[^]", {"a", "\n"});
    expectAccepted(R"(\d\w\s)", {"7_ ", "0z\t"});
    expectRefused(R"(\d\w\s)", {"\u00E9a ", "7\u00E9 "});
    expectAccepted(R"(\D\W\S)", {"x-y", "\n\n\u00A0", "\u00E9\u00E9\u00E9"});
    expectRefused(R"(\D\W\S)", {"7-y", "x_y", "x- "});
    expectAccepted(R"(a[^\S\n]b)", {"a b", "a\tb"});
    expectRefused(R"(a[^\S\n]b)", {"a\nb", "a-b"});
    expectAccepted(R"([a\-c\]]+[-x][x-])", {"a-c]-x"});
    expectAccepted("[.*(]+", {".*(", "(("});
    expectRefused("[.*(]+", {"a", ")"});
    expectAccepted("[ \n]a", {" a", "\na"});
    expectAccepted("\u00E9{n}e{n}", {"", "\u00E9e", "\u00E9\u00E9ee"});
    expectRefused("\u00E9{n}e{n}", {"\u00E9ee", "\u00E9\u00E9"});
    expectAccepted(R"(\u{E9}\.\(\<\\\ )", {"\u00E9.(<\\ "});
    expectAccepted("a{n}b{ 2*n + 1 }", {"b", "abbb"});
    expectEqual(kernelTextOf("a{ 2*n + 1 }(){n}"), kernelTextOf("a{2*n+1}(){n}"));
}

TEST_CASE(documentedRefusalOfWhatARegularExpressionWouldAccept)
{
    expectRefusal("^a", "expression, column 1", "a pattern always matches the whole word, so `^` has no use; write \\^ to match the character");
    expectRefusal("a$", "expression, column 2", "a pattern always matches the whole word, so `$` has no use; write \\$ to match the character");
    for (const char* expression : {"(?:a)", "(?=a)", "(?i)"}) {
        expectRefusal(expression, "expression, column 1",
            "`(?` starts a capture, a lookahead or an option in a regular expression, and none of them exists here; a group is written ( ), and \\(\\? matches the two characters");
    }
    for (const char* expression : {"a+?", "a*+"}) {
        expectRefusal(expression, "expression, column 3",
            "a suffix cannot follow a suffix: a repetition is neither lazy nor possessive here, and two counts do not multiply. Put the first one in parentheses, as in (a+)?");
    }
    expectRefusal("a{2}{3}", "expression, column 5", "a suffix cannot follow a suffix");
    expectRefusal(R"(\b)", "expression, column 1",
        "unknown escape \\b; the escapes are \\n \\r \\t \\0 \\u{\u2026} \\d \\w \\s \\D \\W \\S and a backslash before a punctuation character");
    expectRefusal(R"(\1)", "expression, column 1", "unknown escape \\1");
    expectRefusal(R"(\x41)", "expression, column 1", "unknown escape \\x");
    expectRefusal(R"(\033)", "expression, column 1",
        "a digit cannot follow \\0: a regular expression reads an octal number there. Write the number of the character in hexadecimal, as \\u{1B} for \\033, or \\u{0} for U+0000");
    expectAccepted(R"(\0[\0-\t]\u{1B})", {std::string_view("\0\t\x1B", 3)});
}

TEST_CASE(documentedCountsAndConditions)
{
    expectAccepted("a{n}b{n}", {"", "aabb"});
    expectRefused("a{n}b{n}", {"aab"});
    expectAccepted({"a{n}b{m}", "0 < n <= m"}, {"ab", "abb"});
    expectRefused({"a{n}b{m}", "0 < n <= m"}, {"b", "aab"});
    expectAccepted({"a{n}b{m}c{p}", "p == n - m"}, {"aabc", "ab"});
    expectRefused({"a{n}b{m}c{p}", "p == n - m"}, {"abb", "b"});
    expectAccepted({"a{n}b{m}", "(n - m) % 2 == 1"}, {"a", "b", "abb", "aab", "abbbb"});
    expectRefused({"a{n}b{m}", "(n - m) % 2 == 1"}, {"", "ab", "abbb", "aaab"});
    expectRefusal({"a{n}", "n = 3"}, "condition, column 3", "a comparison is written `==`");
    expectRefusal({"a{n}", "!(n > 3)"}, "condition, column 1", "write `not` to negate a condition");
    expectRefusal({"a{n}", "n > 3 && n < 5"}, "condition, column 7", "write `and` to join two conditions");
    expectRefusal({"a{n}", "n < 3 || n > 5"}, "condition, column 7", "write `or` to choose between two conditions");
    expectRefusal({"a{n}", "n < 9223372036854775807 + 1"}, "condition, column 5", "this number leaves the range of 64-bit integers");
}

TEST_CASE(documentedRuleOfItsOwn)
{
    const TestedRules lines{{"Lines", "<Line>*"}, {"Line", "a{n}b{n};"}};
    expectAccepted(lines, {"", "ab;aabb;"});
    expectRefused(lines, {"ab;aab;", "ab"});
}

TEST_CASE(documentedTranslations)
{
    expectEqual(kernelTextOf({{"A", "a?"}}), "A = a|()\n");
    expectEqual(kernelTextOf({{"A", "(ab)*"}}), "A = <A#1>\nA#1 = (ab){#1}\n");
    expectEqual(kernelTextOf("(ab)*"), "<#1>\n#1 = (ab){#1}\n");
    expectEqual(kernelTextOf({{"A", "[a-z]+"}}), "A = <A#1>\nA#1 = [a-z]{#1} where -#1 + 1 <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{3}"}}), "A = <A#1>\nA#1 = a{#1} where -#1 + 3 <= 0 and #1 - 3 <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{2,}"}}), "A = <A#1>\nA#1 = a{#1} where -#1 + 2 <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{,4}"}}), "A = <A#1>\nA#1 = a{#1} where #1 - 4 <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{2,4}"}}), "A = <A#1>\nA#1 = a{#1} where -#1 + 2 <= 0 and #1 - 4 <= 0\n");
    expectEqual(kernelTextOf({{"A", "(a{n}b){3}"}}), "A = a{n}ba{n}ba{n}b\n");
    expectEqual(kernelTextOf({{"A", "(a{n}b){1,3}"}}), "A = a{n}b(a{n}b|())(a{n}b|())\n");
    expectEqual(kernelTextOf({{"A", "a{n}b{2*n+1}"}}), "A = a{n}b{#1} where 2*n - #1 + 1 <= 0 and -2*n + #1 - 1 <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{n}b{n,}"}}), "A = a{n}b{#1} where n - #1 <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{n}b{,n}"}}), "A = a{n}b{#1} where -n + #1 <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{n}b{n,m}c{m}"}}), "A = a{n}b{#1}c{m} where n - #1 <= 0 and -m + #1 <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{n}b{m}", "n <= m"}}), "A = a{n}b{m} where n - m <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{n}b{m}", "n < m"}}), "A = a{n}b{m} where n - m + 1 <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{n}b{m}", "n == m"}}), "A = a{n}b{m} where n - m <= 0 and -n + m <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{n}b{m}", "n != m"}}), "A = a{n}b{m} where n - m + 1 <= 0 or -n + m + 1 <= 0\n");
    expectEqual(kernelTextOf({{"A", "a{n}", "n % 3 == 1"}}),
        "A = a{n}(){#1}(){#2} where #1 - 1 <= 0 and -#1 + 1 <= 0 and n - #1 - 3*#2 <= 0 and -n + #1 + 3*#2 <= 0 and #1 - 2 <= 0\n");
}

TEST_CASE(documentedRefusals)
{
    expectRefusal({{"A", "(a{n}b{n})*"}}, "expression of rule A, column 2",
        "a repetition counted by a variable cannot be inside a loop: every turn would need its own value. Give the loop body its own rule");
    expectRefusal({{"A", "(a{n}){m}"}}, "expression of rule A, column 1", "cannot be inside a loop");
    expectRefusal({{"A", "a{n}|x", "n >= 5"}}, "condition of rule A, column 1",
        "variable n has no value on some path: a branch of this rule goes through no repetition {n}. Give the branch that uses n its own rule");
    expectRefusal({{"A", "a{n}", "m > 0"}}, "condition of rule A, column 1",
        "variable m counts nothing: no repetition of this rule is written {m}, and the variables of another rule are not seen from here. A variable that only helps a condition is declared by (){m}");
    expectRefusal({{"A", "a{n}x|a{n}b{n-2}"}}, "expression of rule A, column 11",
        "a computed count is a condition on the whole rule, and some path of the rule does not go through this repetition. Give the branch that holds it its own rule");
    expectRefusal({{"A", "a{n}b{m}", "n * m == 6"}}, "condition of rule A, column 1", "conditions are linear: one side of `*` must be a constant");
    expectAccepted("(a{n}|x)c{n}", {"xc", "aacc"});
}

TEST_CASE(documentedWaysOutOfARefusal)
{
    expectAccepted({{"Pairs", "<Pair>*"}, {"Pair", "a{n}b{n}"}}, {"", "abaabb"});
    expectRefused({{"Pairs", "<Pair>*"}, {"Pair", "a{n}b{n}"}}, {"aab"});
    expectAccepted({{"A", "<Long>|x"}, {"Long", "a{n}", "n >= 5"}}, {"x", "aaaaa"});
    expectRefused({{"A", "<Long>|x"}, {"Long", "a{n}", "n >= 5"}}, {"aaaa"});
    expectAccepted({{"Coins", "a{n}(){q}(){r}", "n == 3*q + 5*r"}}, {"", "aaa", "aaaaa", "aaaaaa", "aaaaaaaa"});
    expectRefused({{"Coins", "a{n}(){q}(){r}", "n == 3*q + 5*r"}}, {"a", "aa", "aaaa", "aaaaaaa"});
    expectAccepted({{"A", "a{n}x|<B>"}, {"B", "a{n}b{n-2}"}}, {"ax", "aa", "aaab"});
    expectRefused({{"A", "a{n}x|<B>"}, {"B", "a{n}b{n-2}"}}, {"ab", "a"});
}

TEST_CASE(documentedWarnings)
{
    Rule line("Line", "a{n}b{n};");
    Rules lines("Lines", "Line*", line);
    const Diagnostics warnings = warningsOf(Pattern::compile(lines));
    expectDiagnosticAt(warnings, "expression of rule Lines, column 1", "`Line` is the name of a rule: write <Line> to call it");
    expectDiagnosticAt(warnings, "", "rule Line is never used: Lines is given it and never calls it");
    expectTrue(Pattern::compile(lines)->accepts("Lin") && Pattern::compile(lines)->accepts("Line") && Pattern::compile(lines)->accepts("Lineee"), "the words of the example");

    for (const char* expression : {"Liner<Line>", "aLine<Line>", "[Line]<Line>", "[L]ine*<Line>"}) {
        lines.setExpression(expression);
        expectTrue(warningsOf(Pattern::compile(lines)).empty(), "whole words only, written without escape and outside sets");
    }
    lines.setExpression("[L]ine*");
    const Diagnostics lettersKept = warningsOf(Pattern::compile(lines));
    expectTrue(Pattern::compile(lines)->accepts("Lineee") && lettersKept.size() == 1 && lettersKept[0].message.contains("is never used"), "the letters, without the warning about them");

    Rules text("Text", "Line <Lines>", lines);
    lines.setExpression("<Line>*");
    expectTrue(warningsOf(Pattern::compile(text)).empty(), "Line was given to Lines: in Text it is a word like any other");

    text.add(line);
    const Diagnostics givenToTwo = warningsOf(Pattern::compile(text));
    expectTrue(givenToTwo.size() == 2 && givenToTwo[0].message == "`Line` is the name of a rule: write <Line> to call it"
            && givenToTwo[1].message == "rule Line is never used: Text is given it and never calls it",
        "a rule given to two Rules and called by one of them is reported for the other");
}

TEST_CASE(documentedNameOfTheRuleInItsOwnExpression)
{
    for (const Rule& forgottenCall : {Rule("S", R"(\(S\)S|())"), Rule("Group", R"(\[Group*\])"), Rule("List", "List,x|x"), Rule("if", R"((if|IF) \w+)")}) {
        expectTrue(!warningsOf(Pattern::compile(forgottenCall)).empty(), "a call that lost its brackets: " + forgottenCall.expression());
    }
    for (const Rule& ordinaryWord : {Rule("if", "if"), Rule("if", "if|IF"), Rule("print", R"(print \w+)"), Rule("and", R"(\s*and\s*)")}) {
        expectTrue(warningsOf(Pattern::compile(ordinaryWord)).empty(), "a word like any other: " + ordinaryWord.expression());
    }
}

TEST_CASE(documentedInvisibleCharacter)
{
    const Rule word("Word", "[a-z]+");
    const Rules line("Line", "<Word>:\u00A0<Word>", word);
    const Pattern pattern = PatternTesting::patternOf(Pattern::compile(line));
    expectEqual(pattern.warnings().size(), std::size_t{1});
    expectDiagnosticAt(pattern.warnings(), "expression of rule Line, column 8", "a no-break space (U+00A0) stands here, where it cannot be seen; write \\u{A0} if it is meant");
    expectTrue(!pattern.accepts("key: value") && pattern.accepts("key:\u00A0value"), "the two spaces are two characters");
}

// ─── docs/decisions.md ───────────────────────────────────────────────────────

TEST_CASE(documentedAssignmentsToARule)
{
    Rule word("Word", "[a-z]+");
    const Rules line("Line", "<Word>", word);
    word = Rule("Word", "[0-9]+");
    expectTrue(Pattern::compile(line)->accepts("123"), "assigning to a rule changes it");
    Rule other("Word", "[A-Z]+");
    const Rules otherLine("Line", "<Word>", other);
    word = std::move(other);
    expectTrue(Pattern::compile(line)->accepts("123") && Pattern::compile(otherLine)->accepts("ABC"), "a rule that was given moves as itself, and the one it replaces stays with its Rules");
}

TEST_CASE(documentedNamesOfRulesThatShareANameTwoLevelsDeep)
{
    Rule lower("Word", "[a-z]+");
    Rule digits("Word", "[0-9]+");
    Rules keyOfSection("Key", "<Word>", lower);
    Rules keyOfEntry("Key", "<Word>", digits);
    Rules section("Section", "<Key>", keyOfSection);
    Rules entry("Entry", "<Key>", keyOfEntry);
    Rules file("File", "<Section>=<Entry>", section, entry);
    const auto pattern = Pattern::compile(file);
    expectTrue(pattern && pattern->accepts("abc=123") && !pattern->accepts("123=abc"), "each Key calls its own Word");
    expectEqual(pattern->_show(),
        "File = <Section>=<Entry>\n"
        "Section = <File.Section.Key>\n"
        "File.Section.Key = <File.Section.Key.Word>\n"
        "File.Section.Key.Word = <File.Section.Key.Word#1>\n"
        "Entry = <File.Entry.Key>\n"
        "File.Entry.Key = <File.Entry.Key.Word>\n"
        "File.Entry.Key.Word = <File.Entry.Key.Word#1>\n"
        "File.Section.Key.Word#1 = [a-z]{#1} where -#1 + 1 <= 0\n"
        "File.Entry.Key.Word#1 = \\d{#1} where -#1 + 1 <= 0\n");
}

TEST_CASE(documentedRulesThatCallThemselves)
{
    std::vector<std::string> wordsOfBrackets{""};
    for (std::size_t first = 0; wordsOfBrackets[first].size() < 8; ++first) {
        wordsOfBrackets.push_back(wordsOfBrackets[first] + "[");
        wordsOfBrackets.push_back(wordsOfBrackets[first] + "]");
    }
    const auto matchesSomeWord = [&](const Rule& group) {
        const Pattern pattern = *Pattern::compile(group);
        return std::ranges::any_of(wordsOfBrackets, [&](const std::string& word) { return pattern.accepts(word); });
    };
    const auto isReported = [](const Rule& group) { return !Pattern::compile(group)->warnings().empty(); };
    for (const Rule& withWords : {Rule("Group", R"(\[<Group>*\])"), Rule("Group", R"(\[<Group>?\])"), Rule("Group", R"(\[<Group>{n}\])", "n < 8")}) {
        expectTrue(matchesSomeWord(withWords) && !isReported(withWords), "zero calls is possible: " + withWords.expression());
    }
    expectTrue(Pattern::compile(Rule("Group", R"(\[<Group>\]|x)"))->accepts("[[x]]") && !isReported(Rule("Group", R"(\[<Group>\]|x)")), "one branch makes no call");
    expectTrue(Pattern::compile(Rule("Group", R"(\[<Group>*\])"))->accepts("[[][[]]]"), "groups inside groups");
    for (const Rule& withoutWord :
        {Rule("Group", R"(\[<Group>\])"), Rule("Group", R"(\[<Group>+\])"), Rule("Group", R"(\[<Group>{7}\])"), Rule("Group", R"(\[<Group>{n}\])", "1 <= n < 8")}) {
        expectTrue(!matchesSomeWord(withoutWord) && isReported(withoutWord), "every word would need a shorter one: " + withoutWord.expression());
    }
}

TEST_CASE(documentedRulesThatMatchNoWord)
{
    const auto onlyWarningOf = [](const std::expected<Pattern, Diagnostics>& pattern) {
        expectEqual(pattern->warnings().size(), std::size_t{1});
        return pattern->warnings()[0].message;
    };
    constexpr std::string_view advice = "a rule that calls itself needs a way that does not";
    expectEqual(onlyWarningOf(Pattern::compile(Rule("Group", R"(\[<Group>\])"))),
        std::format("rule Group matches no word: every way through it calls <Group> again; {}", advice));
    expectEqual(onlyWarningOf(Pattern::compile(Rule("Group", R"(\[<Group>{n}\])", "1 <= n < 8"))),
        std::format("rule Group matches no word: every way through it that its condition allows calls <Group> again; {}", advice));
    expectEqual(onlyWarningOf(Pattern::compile("a{n}b{m}", "n < m and m < n")), "the pattern matches no word: its condition has no solution");
    expectEqual(onlyWarningOf(Pattern::compile("a{n}b{n-2}", "n < 2")),
        "the pattern matches no word: its condition and its computed counts have no solution together: a count is never negative");

    Rule word("Word", "[a-z]+");
    Rule nothing("Nothing", "[]");
    Rules needsNothing("A", "<Word><Nothing>", word, nothing);
    const Diagnostics warnings = warningsOf(Pattern::compile(needsNothing));
    expectEqual(warnings.size(), std::size_t{2});
    expectDiagnosticAt(warnings, "", "rule A matches no word: every way through it goes through <Nothing>, which matches no word");
    expectDiagnosticAt(warnings, "", "rule Nothing matches no word: every way through it goes through a character set that holds no character");

    Rules doesWithout("A", "<Word>|<Nothing>?", word, nothing);
    expectEqual(warningsOf(Pattern::compile(doesWithout)).size(), std::size_t{1});
    expectTrue(Pattern::compile("[]*")->accepts("") && Pattern::compile("[]*")->warnings().empty(), "zero turns of what matches nothing is the empty word");
    expectTrue(Pattern::compile("a{n}b{m}", "1000003*n == 999983*m + 1")->warnings().empty(), "a question beyond the budget of the solver gets no answer");
}

TEST_CASE(documentedTableWithAFixedNumberOfRows)
{
    const TestedRules table{{"Table", "(<Cell>{c}<Last>){3}"}, {"Cell", R"(\w+,)"}, {"Last", R"(\w+\n)"}};
    expectAccepted(table, {"a,b,c\nd,e,f\ng,h,i\n", "a,b\nc,d\ne,f\n", "a\nb\nc\n"});
    expectRefused(table, {"a,b\nc\ne,f\n", "a,b\nc,d\n"});
}

TEST_CASE(documentedSplitOfARuleIntoOneRulePerPath)
{
    const Pattern oneRule = compiled({{"A", "a{n}b|a{n}c{n}", "n >= 2"}});
    const Pattern onePerPath = compiled({{"A", "<A1>|<A2>"}, {"A1", "a{n}b", "n >= 2"}, {"A2", "a{n}c{n}", "n >= 2"}});
    for (const std::string_view word : {"ab", "aab", "aaab", "aacc", "ac", "aaccc", ""}) {
        expectTrue(oneRule.accepts(word) == onePerPath.accepts(word), "a rule and its split agree");
    }
}

TEST_CASE(documentedSpacesAreCharacters)
{
    expectAccepted({{"Line", "<Word>: <Word>"}, {"Word", "[a-z]+"}}, {"key: value"});
    expectRefused({{"Line", "<Word>: <Word>"}, {"Word", "[a-z]+"}}, {"key:value", "key : value"});
}
