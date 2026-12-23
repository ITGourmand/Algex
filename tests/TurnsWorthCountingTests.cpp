#include "Algex/Algex.hpp"
#include "Algex/TurnsWorthCounting.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"

#include <cstddef>
#include <format>
#include <optional>
#include <source_location>
#include <string>
#include <variant>
#include <vector>

using namespace Algex;
using PatternTesting::kernelOf;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;
using Testing::expectTrue;

namespace {

// What stands for a repetition whose turns are counted to the end.
constexpr Integer toTheEnd = -1;

// The turns worth counting of every repetition of the kernel, in the order of the expressions.
std::vector<Integer> turnsCountedIn(const KernelPattern& kernel)
{
    std::vector<Integer> found;
    const std::vector<std::optional<Integer>> turns = turnsWorthCounting(kernel);
    for (std::size_t expression = 0; expression < kernel.expressions.size(); ++expression) {
        if (std::holds_alternative<BoundRepetition>(kernel.expressions[expression])) {
            found.push_back(turns[expression].value_or(toTheEnd));
        } else {
            expectTrue(!turns[expression], "only a repetition has turns");
        }
    }
    return found;
}

void expectTurns(const TestedRules& rules, const std::vector<Integer>& expected, std::source_location location = std::source_location::current())
{
    const KernelPattern kernel = kernelOf(rules, location);
    const std::vector<Integer> turns = turnsCountedIn(kernel);
    std::string found;
    for (const Integer number : turns) {
        found += std::format(" {}", number);
    }
    expectTrue(turns == expected, std::format("the turns worth counting are{} in\n{}", found, describeKernelPattern(kernel)), location);
}

}

TEST_CASE(turnsAreCountedAsFarAsTheConditionTellsThemApart)
{
    expectTurns("a*", {0});
    expectTurns("a+", {1});
    expectTurns("a{3,}", {3});
    expectTurns("a{n}", {0});
    expectTurns({"a{n}", "n >= 3"}, {3});
    expectTurns({"a{n}", "n > 3"}, {4});
    expectTurns({"a{n}", "n <= 3"}, {4});
    expectTurns({"a{n}", "n < 3"}, {3});
    expectTurns({"a{n}", "n == 3"}, {4});
    expectTurns({"a{n}", "n != 3"}, {4});
    expectTurns({"a{n}", "2*n >= 5"}, {3});
    expectTurns({"a{n}", "2*n <= 5"}, {3});
    expectTurns({"a{n}", "2*n <= 6"}, {4});
    expectTurns({"a{n}", "n == 1 or n == 7 or not (n < 4)"}, {8});
}

TEST_CASE(turnsAreNotCountedForAComparisonThatEveryValuePassesOrFails)
{
    expectTurns({"a{n}", "n >= 0"}, {0});
    expectTurns({"a{n}", "n > 0-5"}, {0});
    expectTurns({"a{n}", "n < 0"}, {0});
    expectTurns({"a{n}", "n < 0-5"}, {0});
    expectTurns({"a{n}", "n <= 0"}, {1});
    expectTurns({"a{n}", "1 == 1"}, {0});
}

TEST_CASE(turnsAreCountedToTheEndWhenAnotherCountDependsOnThem)
{
    expectTurns("a{n}b{n}", {toTheEnd, toTheEnd});
    expectTurns("(a{n}b){3}", {toTheEnd});
    expectTurns("a{n}|b{n}x", {toTheEnd, toTheEnd});
    expectTurns({"a{n}b{m}", "n < m"}, {toTheEnd, toTheEnd});
    expectTurns({"a{n}b{m}", "n <= 2 and m < n"}, {toTheEnd, toTheEnd});
    expectTurns({"a{n}", "n % 3 == 1"}, {toTheEnd, toTheEnd, toTheEnd});
    expectTurns({"a{n}b{m}c{p}", "n >= 2 and m == p"}, {2, toTheEnd, toTheEnd});
}

TEST_CASE(turnsOfEachRuleDependOnItsOwnCondition)
{
    const std::vector<Integer> turns = turnsCountedIn(kernelOf({{"A", "<B>*x+", "1 == 1"}, {"B", "a{n}b{m}", "n >= 5"}}));
    expectTrue(turns.size() == 4 && turns[0] + turns[1] + turns[2] + turns[3] == 0 + 1 + 5 + 0, "a loop of each kind in the first rule, a condition on one of the counts of the second");
}

TEST_CASE(turnsOfARepetitionThatNoRuleHoldsAreNotWorthANumber)
{
    KernelPattern kernel = kernelOf("a{n}");
    kernel.add(BoundRepetition{kernel.rules.front().body - 1, 0});
    expectTrue(turnsCountedIn(kernel) == std::vector<Integer>{0, toTheEnd}, "the repetition that was added belongs to no rule, and does not count for the one that does");
}

TEST_CASE(turnsAreCountedToTheEndWhereTheNumberLeavesTheRange)
{
    expectTurns({"a{n}", "n < 9223372036854775807"}, {9223372036854775807});
    expectTurns({"a{n}", "n <= 9223372036854775807"}, {toTheEnd});
    expectTurns({"a{n}", "n >= 9223372036854775807"}, {9223372036854775807});
    expectTurns({"a{n}", "n >= 0-9223372036854775807-1"}, {0});
}

TEST_CASE(turnCounterStopsWhereNumbersAreNoLongerToldApart)
{
    const KernelPattern kernel = kernelOf({"a{n}b{m}c{m}", "n >= 2"});
    const TurnCounter counter(kernel);
    std::vector<ExpressionIndex> repetitions;
    for (ExpressionIndex expression = 0; expression < kernel.expressions.size(); ++expression) {
        if (std::holds_alternative<BoundRepetition>(kernel.expressions[expression])) {
            repetitions.push_back(expression);
        }
    }
    const ExpressionIndex countedToTwo = repetitions[0];
    const ExpressionIndex countedToTheEnd = repetitions[1];
    expectTrue(counter.turnsOfTheEmptyWord(countedToTwo, false) == AllowedValues::exactly(0) && counter.turnsOfTheEmptyWord(countedToTwo, true) == AllowedValues::atLeast(0), "no turn, or turns that take nothing");
    expectTrue(counter.oneTurnMoreThan(AllowedValues::exactly(0), countedToTwo) == AllowedValues::exactly(1), "one is not enough");
    expectTrue(counter.oneTurnMoreThan(AllowedValues::exactly(1), countedToTwo) == AllowedValues::atLeast(2), "from two on, every number will do");
    expectTrue(counter.oneTurnMoreThan(AllowedValues::atLeast(2), countedToTwo) == AllowedValues::atLeast(2), "and stays so");
    expectTrue(counter.oneTurnMoreThan({3, 5}, countedToTheEnd) == AllowedValues{4, 6} && counter.oneTurnMoreThan({0, 5}, countedToTwo) == AllowedValues{1, 6}, "each value of a range takes one turn more");
    expectTrue(counter.oneTurnMoreThan(AllowedValues::exactly(7), countedToTheEnd) == AllowedValues::exactly(8) && counter.oneTurnMoreThan(AllowedValues::atLeast(7), countedToTheEnd) == AllowedValues::atLeast(8), "the turns of the others are counted to the end");
}

// From the number that is given on, the answer of the condition no longer changes.
TEST_CASE(turnsWorthCountingTellEveryAnswerOfRandomConditions)
{
    constexpr Integer farEnough = 60;
    RepeatableRandom random(22122026);
    for (int trial = 0; trial < 500; ++trial) {
        std::string condition;
        const int comparisonCount = random.between(1, 4);
        for (int comparison = 0; comparison < comparisonCount; ++comparison) {
            constexpr const char* comparators[] = {"<", "<=", ">", ">=", "==", "!="};
            condition += comparison == 0 ? "" : random.oneTimeIn(2) ? " and " : " or ";
            condition += std::format("{}*n {} {}", random.between(1, 5), comparators[random.below(6)], random.between(0, 40));
        }
        const KernelPattern kernel = kernelOf({"a{n}", condition});
        const Integer turns = turnsCountedIn(kernel).front();
        const auto answerFor = [&](Integer value) { return LanguageEnumeration::conditionHolds(kernel, kernel.rules.front().condition, {value}); };
        for (Integer value = turns; value < farEnough; ++value) {
            expectTrue(answerFor(value) == answerFor(turns), std::format("{} gives {} turns and {} the same answer", condition, turns, value));
        }
    }
}
