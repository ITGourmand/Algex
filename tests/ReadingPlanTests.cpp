#include "Algex/Algex.hpp"
#include "Algex/ReadingPlan.hpp"
#include "tools/PatternTesting.hpp"

#include <cstddef>
#include <source_location>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using namespace Algex;
using PatternTesting::kernelOf;
using PatternTesting::repeated;
using PatternTesting::TestedRules;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

// The names of the rules that are called, in the order of the rules.
std::string rulesCalledIn(const TestedRules& rules)
{
    const KernelPattern kernel = kernelOf(rules);
    const ReadingPlan plan(kernel, kernel.startRule, ReadingPurpose::Answer);
    std::string names;
    for (RuleIndex rule = 0; rule < kernel.rules.size(); ++rule) {
        if (plan.isCalled(rule)) {
            names += (names.empty() ? "" : " ") + kernel.rules[rule].name;
        }
    }
    return names;
}

// How the turns of each repetition are read, in the order of the expressions.
std::string waysToReadTurnsIn(const TestedRules& rules)
{
    const KernelPattern kernel = kernelOf(rules);
    const ReadingPlan plan(kernel, kernel.startRule, ReadingPurpose::Answer);
    std::string ways;
    for (ExpressionIndex expression = 0; expression < kernel.expressions.size(); ++expression) {
        if (std::holds_alternative<BoundRepetition>(kernel.expressions[expression])) {
            constexpr std::string_view names[] = {"turn by turn", "as a block", "counted"};
            ways += (ways.empty() ? "" : ", ") + std::string(names[static_cast<std::size_t>(plan.turnsOfRepetition(expression).way)]);
        }
    }
    return ways;
}

std::vector<Integer> mostTurnsIn(const TestedRules& rules)
{
    const KernelPattern kernel = kernelOf(rules);
    const ReadingPlan plan(kernel, kernel.startRule, ReadingPurpose::Answer);
    std::vector<Integer> mostTurns;
    for (ExpressionIndex expression = 0; expression < kernel.expressions.size(); ++expression) {
        if (std::holds_alternative<BoundRepetition>(kernel.expressions[expression])) {
            mostTurns.push_back(plan.turnsOfRepetition(expression).most);
        }
    }
    return mostTurns;
}

void expectCounts(const TestedRules& rules, std::size_t variablesCounted, bool conditionIsToBeChecked, std::source_location location = std::source_location::current())
{
    const KernelPattern kernel = kernelOf(rules, location);
    const ReadingPlan plan(kernel, kernel.startRule, ReadingPurpose::Answer);
    const CountsOfRule& counts = plan.countsOfRule(kernel.startRule);
    expectEqual(counts.variables.size(), variablesCounted, location);
    expectEqual(counts.conditionIsToBeChecked(), conditionIsToBeChecked, location);
}

}

TEST_CASE(planCallsOnlyTheRulesThatComeBackToThemselves)
{
    expectEqual(rulesCalledIn({{"Report", "(<Line>|<Comment>)*"}, {"Line", "<Word>: <Word>;"}, {"Comment", "#[^;]*;"}, {"Word", "[a-z]+"}}), "Report");
    expectEqual(rulesCalledIn({{"S", R"(\(<S>\)<S>|())"}}), "S");
    expectEqual(rulesCalledIn({{"E", R"(<E>\+<T>|<T>)"}, {"T", R"(<T>\*<F>|<F>)"}, {"F", R"(\(<E>\)|[0-9])"}}), "E T");
    expectEqual(rulesCalledIn({{"Text", "<Value>;"}, {"Value", "[a-z]|<List>"}, {"List", R"(\[(<Value>,)*\])"}}), "Text Value");
}

TEST_CASE(planCallsARuleTooLongToBeWrittenAtEachCall)
{
    expectEqual(rulesCalledIn({{"A", "<B><B>"}, {"B", repeated("b", 100)}}), "A");
    expectEqual(rulesCalledIn({{"A", "<B><B>"}, {"B", repeated("b", 5000)}}), "A B");
}

TEST_CASE(planReadsTurnsInTheCheapestWay)
{
    expectEqual(waysToReadTurnsIn("(ab)*"), "turn by turn");
    expectEqual(waysToReadTurnsIn("(ab)+c{2,5}"), "turn by turn, turn by turn");
    expectEqual(waysToReadTurnsIn({"(ab){n}", "n < 8 or n > 20"}), "turn by turn");
    expectEqual(waysToReadTurnsIn("a{n}(b|c){n}"), "as a block, as a block");
    expectEqual(waysToReadTurnsIn({{"A", "<Digit>{n}[.,]{n}"}, {"Digit", "[0-9]"}}), "as a block, as a block");
    expectEqual(waysToReadTurnsIn("(ab){n}(c?){n}"), "counted, counted");
    expectEqual(waysToReadTurnsIn("a{5000}"), "counted");
}

TEST_CASE(planCountsWhatAConditionOrAnotherRepetitionAsksFor)
{
    expectCounts("a{n}b{m}", 0, false);
    expectCounts("a{n}b{n}", 1, false);
    expectCounts({"a{n}b{m}", "n < m"}, 2, true);
    expectCounts({"a{n}b", "n < 8"}, 0, false);
    expectCounts({"a{n}b{m}", "n < 8 and m < 8"}, 0, false);
    expectCounts({"a{n}b{m}", "n < 8 or m < 8"}, 2, true);
    expectCounts({"a{n}b{m}c{p}", "n < 8 and m < p"}, 2, true);
    expectCounts({"a{n}b{m}", "n % 2 == 0 and m % 3 != 1"}, 0, false);
    expectCounts({"a{n}b{m}", "n % 2 == m % 2"}, 2, true);
    expectCounts({"a{n}(){q}", "n == 2*q"}, 1, true);
    expectCounts({"a{n}b{m}", "0 > 1"}, 0, true);
}

TEST_CASE(planKnowsTheMostTurnsThatAConditionAllows)
{
    expectTrue(mostTurnsIn({R"(={n}-{m})", "n + m == 10"}) == std::vector<Integer>{10, 10}, "each count up to their sum");
    expectTrue(mostTurnsIn({"a{n}b{m}", "3*n <= 100 and n < m"}) == std::vector<Integer>{33, AllowedValues::withoutLimit}, "a bound on one, none on the other");
    expectTrue(mostTurnsIn("a{2,5}") == std::vector<Integer>{5} && mostTurnsIn("a{2,}") == std::vector<Integer>{AllowedValues::withoutLimit}, "the bounds of a repetition");
    expectTrue(mostTurnsIn({"a{n}", "n < 1000000 and n % 2 == 1"}).front() == 999'999, "the greatest odd number below a million");
    expectTrue(mostTurnsIn({"a{n}", "n < 0"}) == std::vector<Integer>{0}, "a condition that never holds");
}

// Copies of copies: however they are nested, the steps stay few.
TEST_CASE(planKeepsTheStepsFew)
{
    std::string nested = "a";
    for (int depth = 0; depth < 12; ++depth) {
        nested = "(" + nested + "b){1,30}";
    }
    const KernelPattern kernel = kernelOf(nested);
    expectTrue(readingStepsOf(kernel, kernel.startRule).steps.size() < 20'000, "thirty copies of thirty copies, twelve times over");
    const KernelPattern many = kernelOf(repeated("(ab){900}", 3000));
    expectTrue(readingStepsOf(many, many.startRule).steps.size() < 2'000'000, "three thousand times nine hundred copies");
}
