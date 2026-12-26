#include "Algex/Algex.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <format>
#include <initializer_list>
#include <iterator>
#include <ranges>
#include <source_location>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Algex;
using PatternTesting::expectDiagnosticAt;
using PatternTesting::prefixOf;
using PatternTesting::refusalsOf;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;
using Testing::expectEqual;
using Testing::expectTrue;

// ─── One rule ────────────────────────────────────────────────────────────────

TEST_CASE(patternCompilesAnExpressionAndItsCondition)
{
    const auto pattern = Pattern::compile("a{n}b{m}a{p}", "p == n + m");
    expectTrue(pattern.has_value() && pattern->warnings().empty(), "the pattern is accepted without a warning");
    expectTrue(pattern->accepts("aabaaa") && !pattern->accepts("aabaa"), "the last block is as long as the first two together");
    expectTrue(pattern->accepts(U"aabaaa") && !pattern->accepts(U"aabaa"), "a word can be given character by character");
    expectTrue(Pattern::compile("a{n}b{n}")->accepts("aabb") && !Pattern::compile("a{n}b{n}")->accepts("aab"), "a condition is not needed");
}

TEST_CASE(patternCompilesARule)
{
    const Rule sum("SUM", "a{n}b{m}a{p}", "p == n + m");
    const auto pattern = Pattern::compile(sum);
    expectTrue(pattern.has_value() && pattern->accepts("abaa") && !pattern->accepts("aba"), "a rule alone is a pattern");
    expectEqual(pattern->show(), "SUM = a{n}b{m}a{p} where p == n + m\n");
}

TEST_CASE(patternCompilesARulesThatCallsItself)
{
    const Rules balanced("S", R"(\(<S>\)<S>|())");
    const auto pattern = Pattern::compile(balanced);
    expectTrue(pattern.has_value() && pattern->warnings().empty(), "a Rules that is given nothing may still call itself");
    expectTrue(pattern->accepts("(())()") && pattern->accepts("") && !pattern->accepts("(()"), "balanced parentheses");
}

TEST_CASE(ruleKeepsItsThreeTexts)
{
    Rule rule("Sum", "a{n}b{m}", "n < m");
    expectTrue(rule.name() == "Sum" && rule.expression() == "a{n}b{m}" && rule.condition() == "n < m", "what it was built with");
    rule.setName("Blocks");
    rule.setExpression("a{n}b{n}");
    rule.setCondition("");
    expectTrue(rule.name() == "Blocks" && rule.expression() == "a{n}b{n}" && rule.condition().empty(), "what it was set to");
    expectTrue(Rule("A", "a").condition().empty(), "a rule needs no condition");

    Rules rules("Start", "<Blocks>*", rule);
    expectTrue(rules.name() == "Start" && rules.expression() == "<Blocks>*" && rules.condition().empty(), "a set of rules shows its own rule");
    rules.setName("Lines");
    rules.setExpression("(<Blocks>;){k}");
    rules.setCondition("k >= 2");
    const auto pattern = Pattern::compile(rules);
    expectTrue(pattern && pattern->accepts("ab;aabb;") && !pattern->accepts("ab;"), "and its own rule can be changed");
    expectEqual(pattern->show(), "Lines = (<Blocks>;){k} where k >= 2\n  Blocks = a{n}b{n}\n");
}

// ─── A rule and the rules it comes with ──────────────────────────────────────

TEST_CASE(rulesReferToTheRulesTheyAreGiven)
{
    Rule word("Word", R"(\w+)");
    Rule comment("Comment", R"(#[^\n]*\n)");
    Rule bar("Bar", R"(\[={n}-{m}\])", "n + m == 10");
    Rules line("Line", R"(<Word>: <Bar>\n)", word, bar);
    Rules report("Report", "(<Line>|<Comment>)*", line, comment);

    auto pattern = Pattern::compile(report);
    expectTrue(pattern.has_value() && pattern->warnings().empty(), "the report is accepted without a warning");
    expectTrue(pattern->accepts("# build status\ncpu: [=======---]\ndisk: [==--------]\n") && !pattern->accepts("ram: [=====----]\n"), "a bar of ten signs");
    const Pattern pictureBeforeTheChange = *pattern;

    bar.setCondition("n + m == 20");
    pattern = Pattern::compile(report);
    expectTrue(pattern->accepts("cpu: [==============------]\n") && !pattern->accepts("cpu: [=======---]\n"), "the report refers to the bar: it follows its change");
    expectTrue(pictureBeforeTheChange.accepts("cpu: [=======---]\n"), "a pattern is a picture of the rules when it was compiled");

    word.setExpression("[a-z]+");
    expectTrue(!Pattern::compile(report)->accepts("CPU: [==============------]\n"), "a rule reached through another set of rules is followed too");
}

TEST_CASE(rulesStartWithARuleThatHasACondition)
{
    Rule block("Block", "a{n}b{n}");
    Rules blocks(Rule("Blocks", "(<Block>;){k}", "k % 2 == 0"), block);
    const auto pattern = Pattern::compile(blocks);
    expectTrue(pattern && pattern->accepts("ab;aabb;") && pattern->accepts("") && !pattern->accepts("ab;"), "an even number of blocks");
    expectTrue(blocks.condition() == "k % 2 == 0", "the condition of its own rule");
}

TEST_CASE(rulesAddAndRemoveTheRulesTheyReferTo)
{
    Rule word("Word", "[a-z]+");
    Rule number("Number", "[0-9]+");
    Rule sign("Sign", "[+-]");
    Rules sum("Sum", "<Number>(<Sign><Number>)*");
    expectTrue(!Pattern::compile(sum).has_value(), "nothing was given yet");
    sum.add(number, sign);
    sum.add(number);
    expectTrue(Pattern::compile(sum)->accepts("1+22-3"), "the rules that were added are found");
    expectEqual(Pattern::compile(sum)->show(), "Sum = <Number>(<Sign><Number>)*\n  Number = [0-9]+\n  Sign = [+-]\n");

    expectEqual(sum.remove(sign, word), std::size_t{1});
    expectEqual(sum.remove(sign), std::size_t{0});
    const Diagnostics withoutSign = refusalsOf(Pattern::compile(sum));
    expectTrue(withoutSign.size() == 1 && withoutSign[0].message.starts_with("rule Sign is not defined"), "a rule that was removed is not found any more");

    sum.add(sign);
    expectEqual(sum.remove("Number"), std::size_t{1});
    expectEqual(sum.remove("Number"), std::size_t{0});
    expectTrue(refusalsOf(Pattern::compile(sum))[0].message.starts_with("rule Number is not defined"), "a rule removed by its name");

    Rules inner("Inner", "x");
    Rules outer("Outer", "<Inner>|y", inner, sum);
    expectEqual(outer.remove("Inner"), std::size_t{1});
    expectEqual(outer.remove(sum, inner), std::size_t{1});
    expectEqual(outer.remove(sum), std::size_t{0});
}

namespace {

// How many rules a Rules refers to, itself left out when it was given itself.
std::size_t countOfRulesGivenTo(const Rules& rules)
{
    return rules.sourcesOfTheTree().front().callableRules.size() - 1;
}

// Their names, in the order of the giving.
std::vector<std::string> namesOfTheRulesGivenTo(const Rules& rules)
{
    const std::vector<RuleSource> sources = rules.sourcesOfTheTree();
    std::vector<std::string> names;
    for (const std::uint32_t given : sources.front().callableRules | std::views::drop(1)) {
        names.push_back(sources[given].name);
    }
    return names;
}

std::deque<Rule> rulesNamedByTheirNumber(std::size_t count)
{
    std::deque<Rule> rules;
    for (std::size_t number = 0; number < count; ++number) {
        rules.emplace_back(std::format("R{}", number), "x");
    }
    return rules;
}

}

TEST_CASE(rulesIgnoreARuleGivenTwiceHoweverManyTheyReferTo)
{
    const std::deque<Rule> given = rulesNamedByTheirNumber(300);
    Rules set("Set", "x");
    for (std::size_t number = 0; number < given.size(); ++number) {
        set.add(given[number]);
        set.add(given[number], given[number / 2], given.front());
        if (number < 4 || (number > 120 && number < 136) || number == given.size() - 1) {
            expectEqual(countOfRulesGivenTo(set), number + 1);
        }
    }
    for (const Rule& rule : given | std::views::reverse) {
        set.add(rule);
    }
    expectTrue(std::ranges::equal(namesOfTheRulesGivenTo(set), given, {}, {}, &Rule::name), "the rules stay in the order they were given first");
    set.add(set, set);
    expectEqual(countOfRulesGivenTo(set), given.size());
}

TEST_CASE(rulesRemoveAndTakeBackRulesAmongMany)
{
    const std::deque<Rule> given = rulesNamedByTheirNumber(300);
    const Rule never("Never", "x");
    Rules set("Set", "<R7>|<R299>");
    for (const Rule& rule : given) {
        set.add(rule);
    }
    expectEqual(set.remove(given[7], never, given[7], given[250]), std::size_t{2});
    expectEqual(set.remove(given[7]) + set.remove("R250") + set.remove("Never") + set.remove(""), std::size_t{0});
    expectEqual(countOfRulesGivenTo(set), std::size_t{298});
    expectTrue(!Pattern::compile(set).has_value(), "a rule that was removed among many is not found any more");
    set.add(given[7], given[7]);
    expectEqual(countOfRulesGivenTo(set), std::size_t{299});
    expectTrue(namesOfTheRulesGivenTo(set).back() == "R7" && Pattern::compile(set)->accepts("x"), "taken back, it comes last and is found again");
    expectEqual(set.remove("R299") + set.remove("R299"), std::size_t{1});

    Rules copy = set;
    copy.add(given[299], given[250], given[0]);
    expectTrue(countOfRulesGivenTo(copy) == 300 && countOfRulesGivenTo(set) == 298, "a copy takes rules without the original taking them");
    for (std::size_t number = 10; number < given.size(); ++number) {
        set.remove(given[number]);
    }
    expectEqual(countOfRulesGivenTo(set), std::size_t{10});
    set.add(given[3], given[299], given[3]);
    expectEqual(countOfRulesGivenTo(set), std::size_t{11});
    expectTrue(namesOfTheRulesGivenTo(set).back() == "R299", "few rules are left, and one that was removed can be given again");
    expectEqual(set.remove(given[0], given[1], given[2], given[3], given[4], given[5], given[6], given[7], given[8], given[9], given[299]), std::size_t{11});
    expectEqual(countOfRulesGivenTo(set), std::size_t{0});
    set.add(given[42]);
    expectEqual(countOfRulesGivenTo(set), std::size_t{1});
}

TEST_CASE(rulesKeepTheOrderOfGivingWhateverIsGivenAndRemoved)
{
    PatternTesting::RepeatableRandom random(20261221);
    std::deque<Rule> pool = rulesNamedByTheirNumber(600);
    for (std::size_t number = 0; number < pool.size(); number += 7) {
        pool[number].setName(std::format("Shared{}", number % 5));
    }
    Rules rules("Root", "x");
    std::vector<const Rule*> expected;
    const auto expectTheRulesInTheirOrder = [&](const Rules& checked) {
        expectTrue(std::ranges::equal(namesOfTheRulesGivenTo(checked), expected, {}, {}, &Rule::name), "each rule stands where it was given");
    };
    for (int step = 0; step < 9000; ++step) {
        const std::uint32_t givingsOutOfTen = step < 3000 ? 8 : step < 6000 ? 2 : 5;
        const Rule& rule = pool[random.below(static_cast<std::uint32_t>(pool.size()))];
        if (random.below(10) < givingsOutOfTen) {
            rules.add(rule);
            if (!std::ranges::contains(expected, &rule)) {
                expected.push_back(&rule);
            }
        } else if (random.oneTimeIn(4)) {
            expectEqual(rules.remove(rule.name()), std::erase_if(expected, [&](const Rule* given) { return given->name() == rule.name(); }));
        } else {
            expectEqual(rules.remove(rule), std::erase(expected, &rule));
        }
        if (step % 40 == 0) {
            expectTheRulesInTheirOrder(rules);
        }
        if (step % 900 == 0) {
            Rules copy = rules;
            expectTheRulesInTheirOrder(copy);
            expectEqual(copy.remove(rule), std::size_t{std::ranges::contains(expected, &rule) ? 1U : 0U});
            expectTheRulesInTheirOrder(rules);
            rules = std::move(copy);
            std::erase(expected, &rule);
        }
    }
    expectTheRulesInTheirOrder(rules);
}

TEST_CASE(rulesCountOnceARuleGivenToSeveralRules)
{
    Rule digit("Digit", "[0-9]");
    Rules number("Number", "<Digit>+", digit);
    Rules triple("Triple", R"(\(<Number>,<Number>,<Digit>\))", number, digit, number);
    const auto pattern = Pattern::compile(triple);
    expectTrue(pattern && pattern->warnings().empty() && pattern->accepts("(12,345,6)") && !pattern->accepts("(12,345,67)"), "the rule is the same wherever it is given");
    expectEqual(pattern->_show(), "Triple = \\(<Number>,<Number>,<Digit>\\)\nNumber = <Number#1>\nDigit = \\d\nNumber#1 = <Digit>{#1} where -#1 + 1 <= 0\n");
    expectEqual(pattern->show(), "Triple = \\(<Number>,<Number>,<Digit>\\)\n  Number = <Digit>+\n    Digit = [0-9]\n  Digit = [0-9]\n");
}

TEST_CASE(rulesMayReferToEachOther)
{
    Rules expression("Expression", R"(<Term>(\+<Term>)*)");
    Rules term("Term", R"([0-9]+|\(<Expression>\))", expression);
    expression.add(term);
    const auto pattern = Pattern::compile(expression);
    expectTrue(pattern && pattern->warnings().empty() && pattern->accepts("1+(2+(3))+4") && !pattern->accepts("1+(2"), "two Rules that call each other");
    expectEqual(Pattern::compile(term)->show(),
        "Term = [0-9]+|\\(<Expression>\\)\n"
        "  Expression = <Term>(\\+<Term>)*\n"
        "    Term = [0-9]+|\\(<Expression>\\)\n"
        "      \u2026\n");
    expression.add(expression);
    expectTrue(Pattern::compile(expression)->accepts("1+2") && Pattern::compile(expression)->warnings().empty(), "a Rules that is given itself calls itself as before");
}

namespace {

// Rules R0, R1, … that each call the next one and then match x; the last one may call the first one again.
std::deque<Rules> circleOfRules(std::size_t length)
{
    std::deque<Rules> circle;
    for (std::size_t link = 0; link < length; ++link) {
        circle.emplace_back(std::format("R{}", link), link + 1 == length ? std::string("(<R0>)?x") : std::format("<R{}>x", link + 1));
    }
    for (std::size_t link = 0; link < length; ++link) {
        circle[link].add(circle[(link + 1) % length]);
    }
    return circle;
}

}

TEST_CASE(rulesMayFormACircleOfAnyLength)
{
    for (const std::size_t length : {std::size_t{2}, std::size_t{3}, std::size_t{20}}) {
        const std::deque<Rules> circle = circleOfRules(length);
        const auto pattern = Pattern::compile(circle.front());
        expectTrue(pattern.has_value() && pattern->warnings().empty(), "a circle with a way out compiles without a warning");
        expectTrue(pattern->accepts(std::string(length, 'x')) && pattern->accepts(std::string(2 * length, 'x')), "one turn of the circle, and two");
        expectTrue(!pattern->accepts(std::string(length + 1, 'x')) && !pattern->accepts(std::string(2 * length - 1, 'x')) && !pattern->accepts(""), "a turn is never left half-way");
    }
    const std::deque<Rules> circleOfOne = circleOfRules(1);
    expectTrue(Pattern::compile(circleOfOne.front())->accepts("xxx") && !Pattern::compile(circleOfOne.front())->accepts(""), "a Rules that is given itself is the shortest circle");
    const std::deque<Rules> longCircle = circleOfRules(5000);
    const auto pattern = Pattern::compile(longCircle.back());
    expectTrue(pattern.has_value() && pattern->warnings().empty(), "a circle of thousands of rules, compiled from any of them");
}

TEST_CASE(rulesKeepACopyOfTheirOwnRule)
{
    Rule block("Block", "a{n}b{n}");
    Rules blocks(block);
    block.setExpression("x");
    expectTrue(Pattern::compile(blocks)->accepts("aabb") && !Pattern::compile(blocks)->accepts("x"), "its own rule did not follow the change");
    blocks.setExpression("x");
    expectTrue(Pattern::compile(blocks)->accepts("x"), "its own rule is changed through the Rules");
}

TEST_CASE(renamingARuleDoesNotRewriteTheCallsToIt)
{
    Rule comment("Comment", R"(#[^\n]*\n)");
    Rules report("Report", "<Comment>*", comment);
    expectTrue(Pattern::compile(report).has_value(), "the call finds its rule");
    comment.setName("Remark");
    const Diagnostics refusals = refusalsOf(Pattern::compile(report));
    expectTrue(refusals.size() == 1 && refusals[0].message == "rule Comment is not defined: Report was not given a rule of that name", "the old name is not defined any more");
    report.setExpression("<Remark>*");
    expectTrue(Pattern::compile(report)->accepts("# one\n# two\n"), "the call is rewritten by hand");

    comment.setName("Report");
    report.setExpression("<Report>*");
    const Diagnostics refusalsOfTheSharedName = refusalsOf(Pattern::compile(report));
    expectTrue(refusalsOfTheSharedName.size() == 1 && refusalsOfTheSharedName[0].message == "rule Report is given a rule that bears its own name: <Report> could be either",
        "a rule that takes the name of the Rules it was given to is refused at the next compilation");
}

// ─── What a pattern shows ────────────────────────────────────────────────────

TEST_CASE(patternShowsEachRuleUnderTheRulesThatWasGivenIt)
{
    Rule lower("Word", "[a-z]+");
    Rule shortWord("Word", R"(\w{n})", "1 <= n <= 8");
    Rules group("Group", R"(\[<Group>*\])");
    Rules section("Section", R"(\[<Word>\]\n)", lower);
    Rules key("Key", R"(<Word>(\.<Word>)*)", lower);
    Rules value("Value", "<Word>|<Group>", shortWord, group);
    Rules entry("Entry", R"(<Key>=<Value>\n)", key, value);
    Rules file("File", "(<Section><Entry>*)*", section, entry);

    const auto pattern = Pattern::compile(file);
    expectTrue(pattern.has_value() && pattern->warnings().empty(), "the file compiles without a warning");
    expectTrue(pattern->accepts("[server]\nhost=Alpha_42\ntags=[[][]]\n") && !pattern->accepts("[server]\nHost=alpha\n") && !pattern->accepts("[server]\nhost=alphabetical\n"),
        "a key is in lower case, a value has eight characters at most");
    expectEqual(pattern->show(),
        "File = (<Section><Entry>*)*\n"
        "  Section = \\[<Word>\\]\\n\n"
        "    Word = [a-z]+\n"
        "  Entry = <Key>=<Value>\\n\n"
        "    Key = <Word>(\\.<Word>)*\n"
        "      Word = [a-z]+\n"
        "    Value = <Word>|<Group>\n"
        "      Word = \\w{n} where 1 <= n <= 8\n"
        "      Group = \\[<Group>*\\]\n");
    expectEqual(Pattern::compile("a{n}b{m}a{p}", "p == n + m")->show(), "a{n}b{m}a{p} where p == n + m\n");
    expectEqual(Pattern::compile("a b", " \n")->show(), "a b\n");
    expectEqual(Pattern::compile("a{where}b{if}", "where < if")->show(), "a{where}b{if} where where < if\n");
}

TEST_CASE(patternTellsApartInItsMessagesTheRulesThatShareAName)
{
    Rule lower("Word", "[a-z]+");
    Rule shortWord("Word", R"(\w{n})", "1 <= m <= 8");
    Rules key("Key", "<Word>", lower);
    Rules value("Value", "<Word>", shortWord);
    Rules entry("Entry", "<Key>=<Value>", key, value);
    expectDiagnosticAt(refusalsOf(Pattern::compile(entry)), "condition of rule Entry.Value.Word, column 6", "variable m counts nothing");

    shortWord.setCondition("1 <= n <= 8");
    expectEqual(Pattern::compile(entry)->_show(),
        "Entry = <Key>=<Value>\n"
        "Key = <Entry.Key.Word>\n"
        "Entry.Key.Word = <Entry.Key.Word#1>\n"
        "Value = <Entry.Value.Word>\n"
        "Entry.Value.Word = \\w{n} where -n + 1 <= 0 and n - 8 <= 0\n"
        "Entry.Key.Word#1 = [a-z]{#1} where -#1 + 1 <= 0\n");
}

TEST_CASE(patternNamesARuleGivenToSeveralRulesByTheFirstWayToIt)
{
    Rule lower("Word", "[a-z]+");
    Rule any("Word", R"(\w+)");
    Rules key("Key", "<Word>", lower);
    Rules value("Value", "<Word>(,<Word>)*", lower);
    Rules keyFirst("Line", "<Key>=<Value> <Word>", key, value, any);
    expectEqual(Pattern::compile(keyFirst)->_show(),
        "Line = <Key>=<Value> <Line.Word>\n"
        "Key = <Line.Key.Word>\n"
        "Line.Key.Word = <Line.Key.Word#1>\n"
        "Value = <Line.Key.Word><Value#1>\n"
        "Line.Word = <Line.Word#1>\n"
        "Line.Key.Word#1 = [a-z]{#1} where -#1 + 1 <= 0\n"
        "Value#1 = (,<Line.Key.Word>){#1}\n"
        "Line.Word#1 = \\w{#1} where -#1 + 1 <= 0\n");
    Rules valueFirst("Line", "<Key>=<Value> <Word>", value, key, any);
    expectTrue(Pattern::compile(valueFirst)->_show().contains("Key = <Line.Value.Word>\n"), "given in the other order, the rule is named by the other way");
}

TEST_CASE(patternLeavesOutOfAFullNameTheRulesThatIsCompiledWithoutAName)
{
    Rule lower("Word", "[a-z]+");
    Rule any("Word", R"(\w+)");
    Rules key("Key", "<Word>", lower);
    Rules unnamed("", "<Key>: <Word>", key, any);
    expectEqual(Pattern::compile(unnamed)->_show(),
        "<Key>: <Word>\n"
        "Key = <Key.Word>\n"
        "Key.Word = <Key.Word#1>\n"
        "Word = <Word#1>\n"
        "Key.Word#1 = [a-z]{#1} where -#1 + 1 <= 0\n"
        "Word#1 = \\w{#1} where -#1 + 1 <= 0\n");

    Rule inner("Line", "x");
    Rules holder("Key", "<Line>", inner);
    Rules line("Line", "<Key>y", holder);
    expectEqual(Pattern::compile(line)->_show(), "Line = <Key>y\nKey = <Line.Key.Line>\nLine.Key.Line = x\n");
}

namespace {

// Rules named A and B in turn, each of which calls the next one; the last one matches x.
std::deque<Rules> chainOfTwoNames(std::size_t length)
{
    std::deque<Rules> chain;
    for (std::size_t link = 0; link < length; ++link) {
        const bool isLast = link + 1 == length;
        chain.emplace_back(link % 2 == 0 ? "A" : "B", isLast ? std::string("x") : std::format("<{}>x", link % 2 == 0 ? "B" : "A"));
    }
    for (std::size_t link = 0; link + 1 < length; ++link) {
        chain[link].add(chain[link + 1]);
    }
    return chain;
}

}

TEST_CASE(patternRefusesASharedNameThatLiesTooDeepForAFullName)
{
    const std::deque<Rules> deepestAccepted = chainOfTwoNames(maximumRulesAboveASharedName + 1);
    const auto accepted = Pattern::compile(deepestAccepted.front());
    expectTrue(accepted.has_value() && accepted->warnings().empty(), "a rule that shares its name may lie under 256 rules");
    const std::string kernel = accepted->_show();
    expectTrue(kernel.starts_with("A = <A.B>x\nA.B = <A.B.A>x\nA.B.A = <A.B.A.B>x\n") && kernel.ends_with(".B.A = x\n") && kernel.size() < 200'000,
        "each full name holds the names above it, and the longest one 257 names");

    const std::deque<Rules> oneRuleTooDeep = chainOfTwoNames(maximumRulesAboveASharedName + 2);
    const Diagnostics refusals = refusalsOf(Pattern::compile(oneRuleTooDeep.front()));
    expectEqual(refusals.size(), std::size_t{1});
    expectEqual(refusals[0].message, "rule B shares its name with another rule and lies under more than 256 rules: its full name would be too long. Give it a name of its own");
    expectEqual(refusals.placeOf(refusals[0]), "");
    const std::deque<Rules> manyRulesTooDeep = chainOfTwoNames(5000);
    const Diagnostics manyRefusals = refusalsOf(Pattern::compile(manyRulesTooDeep.front()));
    expectEqual(manyRefusals.size(), maximumDiagnosticsKept + 1);
    expectEqual(manyRefusals[maximumDiagnosticsKept].message, "only the first 100 errors are shown, out of 4743");

    std::deque<Rules> ownNames;
    for (std::size_t link = 0; link < 5000; ++link) {
        ownNames.emplace_back(std::format("R{}", link), link == 4999 ? std::string("x") : std::format("<R{}>x", link + 1));
    }
    for (std::size_t link = 0; link + 1 < ownNames.size(); ++link) {
        ownNames[link].add(ownNames[link + 1]);
    }
    expectTrue(Pattern::compile(ownNames.front()).has_value(), "rules that each have a name of their own may lie as deep as they like");
}

TEST_CASE(patternShowsItsKernelForDebugging)
{
    expectEqual(Pattern::compile("a{n}b{m}a{p}", "p == n + m")->_show(), "a{n}b{m}a{p} where -n - m + p <= 0 and n + m - p <= 0\n");
    Rule line("Line", "a{n}b{n};");
    Rules lines("Lines", "<Line>*", line);
    expectEqual(Pattern::compile(lines)->_show(), "Lines = <Lines#1>\nLine = a{n}b{n};\nLines#1 = <Line>{#1}\n");
}

// ─── Refusals and warnings ───────────────────────────────────────────────────

TEST_CASE(patternReportsTheFirstMistakeOfEachText)
{
    const std::source_location here = std::source_location::current();
    const auto pattern = Pattern::compile("(a|b", "n < 3 && n =", here);
    expectTrue(!pattern.has_value(), "the texts are refused");
    expectEqual(std::format("{}", pattern.error()),
        prefixOf(here, "error") + "expression, column 1: this parenthesis is not closed; write \\( to match the character\n    (a|b\n    ^^^^\n" + prefixOf(here, "error")
            + "condition, column 7: `&&` has no meaning in a condition; write `and` to join two conditions\n    n < 3 && n =\n          ^^\n");
}

TEST_CASE(patternReportsTheMistakesOfNotationBeforeTheOthers)
{
    Rule word("Word", "[a-z");
    Rule number("Number", "[0-9]+", "n > 0");
    Rules line("Line", "<Word>=<Missing>", word, number);
    const Diagnostics mistakesOfNotation = refusalsOf(Pattern::compile(line));
    expectEqual(mistakesOfNotation.size(), std::size_t{1});
    expectDiagnosticAt(mistakesOfNotation, "expression of rule Word, column 1", "this character set is not closed");
    word.setExpression("[a-z]");
    const Diagnostics otherMistakes = refusalsOf(Pattern::compile(line));
    expectEqual(otherMistakes.size(), std::size_t{2});
    expectDiagnosticAt(otherMistakes, "expression of rule Line, column 8", "rule Missing is not defined");
    expectDiagnosticAt(otherMistakes, "condition of rule Number, column 1", "variable n counts nothing");
}

TEST_CASE(patternReportsEveryStaticErrorWithItsLine)
{
    Rule loop("Loop", "(a{k})*");
    Rules rules(Rule("A", "<B>a{n}", "m > 0"), loop);
    const std::source_location here = std::source_location::current();
    const auto pattern = Pattern::compile(rules, here);
    expectTrue(!pattern.has_value(), "the rules are refused");
    const std::string error = prefixOf(here, "error");
    expectEqual(std::format("{}", pattern.error()),
        error + "expression of rule A, column 1: rule B is not defined: A was not given a rule of that name\n"
                "    <B>a{n}\n"
                "    ^^^\n"
            + error
            + "condition of rule A, column 1: variable m counts nothing: no repetition of this rule is written {m}, and the variables of another rule are not seen from here. A variable that only helps a condition is declared by (){m}\n"
              "    m > 0\n"
              "    ^\n"
            + error
            + "expression of rule Loop, column 1: a repetition counted by a variable cannot be inside a loop: every turn would need its own value. Give the loop body its own rule\n"
              "    (a{k})*\n"
              "    ^^^^^^\n");
}

TEST_CASE(patternWarnsWithoutRefusing)
{
    Rule line("Line", "a{n}b{n};");
    Rules lines("Lines", "Line*", line);
    const std::source_location here = std::source_location::current();
    const auto pattern = Pattern::compile(lines, here);
    expectTrue(pattern.has_value(), "the rules are accepted");
    const std::string warning = prefixOf(here, "warning");
    expectEqual(std::format("{}", pattern->warnings()),
        warning + "expression of rule Lines, column 1: `Line` is the name of a rule: write <Line> to call it\n"
                  "    Line*\n"
                  "    ^^^^\n"
            + warning + "rule Line is never used: Lines is given it and never calls it\n");
    expectTrue(pattern->accepts("Lin") && pattern->accepts("Line") && pattern->accepts("Lineee") && !pattern->accepts("ab;"), "the letters stay letters");

    lines.setExpression("<Line>*");
    const auto corrected = Pattern::compile(lines);
    expectTrue(corrected && corrected->warnings().empty() && std::format("{}", corrected->warnings()).empty() && corrected->accepts("ab;aabb;"), "nothing is printed when there is no warning");
}

TEST_CASE(patternKeepsThePlaceOfTheCallThatCompiledIt)
{
    const std::uint_least32_t lineBeforeTheFirstCall = __LINE__;
    const auto refusedExpression = Pattern::compile("^a");
    expectTrue(std::format("{}", refusedExpression.error()).starts_with(std::format("{}:{}:", __FILE__, lineBeforeTheFirstCall + 1)), "an expression: the message points at the call");

    const Rule rule("A", "a$");
    const std::uint_least32_t lineBeforeTheSecondCall = __LINE__;
    const auto refusedRule = Pattern::compile(rule);
    expectTrue(std::format("{}", refusedRule.error()).starts_with(std::format("{}:{}:", __FILE__, lineBeforeTheSecondCall + 1)), "a rule: the message points at the call");

    const Rules rules("B", "<A>*", rule);
    const std::uint_least32_t lineBeforeTheThirdCall = __LINE__;
    const auto refusedRules = Pattern::compile(rules);
    expectTrue(std::format("{}", refusedRules.error()).starts_with(std::format("{}:{}:", __FILE__, lineBeforeTheThirdCall + 1)), "a set of rules: the message points at the call");
}

TEST_CASE(patternCompilationAnswersForAnyText)
{
    constexpr std::string_view anyExpressionPieces[] = {"a", "b", "ab", "()", "[ab]", "[^a]", ".", "\\d", "\\W", "\\.", "(", ")", "|", "*", "+", "?", "{n}", "{m}", "{2}", "{1,2}", "{,2}", "{2,}",
        "{n,}", "{n,m}", "{n+1}", "{n%2}", "{3,1}", "<A>", "<B>", "<", ">", "{", "}", ",", "[", "]", "\\", " ", "\n", "^", "$", "(?", "'", "\"", "#", "A", "\u00E9", "\xFF",
        "{9223372036854775807}", "{1001}", "(){q}", "where"};
    constexpr std::string_view anyConditionPieces[] = {"n", "m", "q", " == ", " != ", " < ", " >= ", " + ", " - ", " * ", " % ", "0", "2", "7", " and ", " or ", " not ", "(", ")", " ", "\n",
        "=", "!", ",", "}", "<A>", "where", "\u00E9", "\xFF", "9223372036854775807"};
    constexpr std::string_view matchingPieces[] = {"a", "(ab)", "()", "[ab]", ".", "<A>", "(a|b)", "<B>", "a{n}", "b{m}", "a{n+1}", "[ab]{n,}"};
    constexpr std::string_view suffixes[] = {"", "", "", "*", "+", "?", "{2}", "{1,2}", "{,2}", "{2,}", "{n}", "{1001}"};
    constexpr std::string_view conditions[] = {"", "", "n >= 1", "n == m + 1", "n % 2 == 0 or m > 3", "q < n"};
    RepeatableRandom random(20261219);
    const auto oneOf = [&](const auto& choices) { return std::string(choices[random.below(static_cast<std::uint32_t>(std::size(choices)))]); };
    const auto textOfAnyPieces = [&](const auto& pieces) {
        std::string text;
        for (int pieceCount = random.between(0, 10); pieceCount > 0; --pieceCount) {
            text += oneOf(pieces);
        }
        return text;
    };
    const auto expressionShapedLikeOne = [&] {
        std::string expression = "a{n}b{m}";
        for (int pieceCount = random.between(1, 5); pieceCount > 0; --pieceCount) {
            const std::string piece = oneOf(matchingPieces);
            const std::string suffix = oneOf(suffixes);
            expression += piece + suffix + (random.oneTimeIn(4) ? "|" : "");
        }
        return expression + "b";
    };

    int compiledCount = 0;
    int refusedCount = 0;
    for (int trial = 0; trial < 4000; ++trial) {
        const bool isShaped = trial % 2 == 1;
        const std::string expression = isShaped ? expressionShapedLikeOne() : textOfAnyPieces(anyExpressionPieces);
        const std::string condition = isShaped ? oneOf(conditions) : textOfAnyPieces(anyConditionPieces);
        const std::string description = std::format("expression \"{}\", condition \"{}\"", expression, condition);
        const TestedRules rules{{"A", expression, condition}, {"B", "b{k}", "k % 2 == 1"}};
        const auto pattern = PatternTesting::compile(rules);
        if (pattern) {
            ++compiledCount;
            expectTrue(wellFormednessViolations(PatternTesting::kernelOf(rules)).empty(), "rules that compile have a well-formed kernel: " + description);
            expectTrue(!pattern->show().empty() && !pattern->_show().empty() && pattern->warnings().empty() == std::format("{}", pattern->warnings()).empty(),
                "what compiles can be shown: " + description);
            continue;
        }
        ++refusedCount;
        expectTrue(!pattern.error().empty() && !std::format("{}", pattern.error()).empty(), "a refusal gives a reason: " + description);
        for (const Diagnostic& diagnostic : pattern.error()) {
            const std::size_t lengthOfTheText = diagnostic.span.part == RulePart::Condition ? condition.size() : diagnostic.span.part == RulePart::Expression ? expression.size() : 1;
            expectTrue(diagnostic.span.rule == 0 && diagnostic.span.begin <= diagnostic.span.end && diagnostic.span.end <= lengthOfTheText && !diagnostic.message.empty(),
                "a refusal shows a place of the text it is about: " + description);
        }
    }
    expectTrue(compiledCount > 400 && refusedCount > 400, std::format("the random texts hold patterns and refused texts ({} and {})", compiledCount, refusedCount));
}

TEST_CASE(patternCanBeCopiedAndMoved)
{
    auto compiled = Pattern::compile("a{n}b{n}");
    Pattern original = std::move(*compiled);
    const Pattern copy = original;
    const Pattern moved = std::move(original);
    for (const Pattern* pattern : std::initializer_list<const Pattern*>{&copy, &moved, &original, &*compiled}) {
        expectTrue(pattern->accepts("aabb") && !pattern->accepts("aab") && pattern->show() == "a{n}b{n}\n", "each of them answers, those that were moved as well");
    }
}

TEST_CASE(libraryVersionIsADottedNumber)
{
    const std::string_view version = libraryVersion();
    expectTrue(!version.empty() && version.find('.') != std::string_view::npos && version.front() >= '0' && version.front() <= '9', "a version such as 0.0.0");
}
