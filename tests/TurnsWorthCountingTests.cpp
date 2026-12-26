#include "Algex/Algex.hpp"
#include "Algex/TurnsWorthCounting.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <source_location>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using namespace Algex;
using PatternTesting::kernelOf;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;
using Testing::expectTrue;

namespace {

// For each repetition of the kernel, in the order of the expressions: the number from which its turns are not told apart,
// "3 by 2" when a number from 3 on is worth the one that is 2 more, or "end" when they are counted to the end.
std::string turnsCountedIn(const KernelPattern& kernel)
{
    std::string found;
    const std::vector<std::optional<WorthOfTurns>> turns = turnsWorthCounting(kernel);
    for (std::size_t expression = 0; expression < kernel.expressions.size(); ++expression) {
        const std::optional<WorthOfTurns>& worth = turns[expression];
        if (!std::holds_alternative<BoundRepetition>(kernel.expressions[expression])) {
            expectTrue(!worth, "only a repetition has turns");
            continue;
        }
        found += found.empty() ? "" : ", ";
        found += !worth ? "end" : worth->period == 1 ? std::format("{}", worth->from) : std::format("{} by {}", worth->from, worth->period);
    }
    return found;
}

void expectTurns(const TestedRules& rules, std::string_view expected, std::source_location location = std::source_location::current())
{
    const KernelPattern kernel = kernelOf(rules, location);
    const std::string found = turnsCountedIn(kernel);
    expectTrue(found == expected, std::format("the turns worth counting are {} in\n{}", found, describeKernelPattern(kernel)), location);
}

}

TEST_CASE(turnsAreCountedAsFarAsTheConditionTellsThemApart)
{
    expectTurns("a*", "0");
    expectTurns("a+", "1");
    expectTurns("a{3,}", "3");
    expectTurns("a{n}", "0");
    expectTurns({"a{n}", "n >= 3"}, "3");
    expectTurns({"a{n}", "n > 3"}, "4");
    expectTurns({"a{n}", "n <= 3"}, "4");
    expectTurns({"a{n}", "n < 3"}, "3");
    expectTurns({"a{n}", "n == 3"}, "4");
    expectTurns({"a{n}", "n != 3"}, "4");
    expectTurns({"a{n}", "2*n >= 5"}, "3");
    expectTurns({"a{n}", "2*n <= 5"}, "3");
    expectTurns({"a{n}", "2*n <= 6"}, "4");
    expectTurns({"a{n}", "n == 1 or n == 7 or not (n < 4)"}, "8");
}

TEST_CASE(turnsAreNotCountedForAComparisonThatEveryValuePassesOrFails)
{
    expectTurns({"a{n}", "n >= 0"}, "0");
    expectTurns({"a{n}", "n > 0-5"}, "0");
    expectTurns({"a{n}", "n < 0"}, "0");
    expectTurns({"a{n}", "n < 0-5"}, "0");
    expectTurns({"a{n}", "n <= 0"}, "1");
    expectTurns({"a{n}", "1 == 1"}, "0");
}

TEST_CASE(turnsAreCountedToTheEndWhenAnotherCountDependsOnThem)
{
    expectTurns("a{n}b{n}", "end, end");
    expectTurns("(a{n}b){3}", "end");
    expectTurns("a{n}|b{n}x", "end, end");
    expectTurns({"a{n}b{m}", "n < m"}, "end, end");
    expectTurns({"a{n}b{m}", "n <= 2 and m < n"}, "end, end");
    expectTurns({"a{n}b{m}c{p}", "n >= 2 and m == p"}, "2, end, end");
}

// The variables of the remainder and of the quotient come after n: they count the turns of the empty word.
TEST_CASE(turnsComeRoundUnderAConditionOnTheirRemainder)
{
    expectTurns({"a{n}", "n % 3 == 1"}, "0 by 3, 3, 0");
    expectTurns({"a{n}", "n % 2 == 0 and n > 5"}, "6 by 2, 2, 0");
    expectTurns({"a{n}", "n % 4 == 1 or n % 6 == 2"}, "0 by 12, 4, 0, 6, 0");
    expectTurns({"a{n}", "(2*n + 1) % 6 == 3"}, "0 by 3, 6, 0");
    expectTurns({"a{n}", "(5 - n) % 3 == 0"}, "0 by 3, 3, 0, 0");
    expectTurns({"a{n}", "n % 1 == 0"}, "0, 1, 0");
    expectTurns({"a{n}", "(n % 6 + n) % 4 == 0"}, "0 by 12, 6 by 4, 0, 4, 0");
    expectTurns({"a{n}b{m}", "n % 2 == 0 and m % 3 != 1"}, "0 by 2, 0 by 3, 2, 0, 3, 0");
    expectTurns({"a{n}b{m}", "n % 2 == m % 3"}, "end, end, end, 0, end, 0");
    expectTurns({"a{n}b{m}", "(n + m) % 2 == 0"}, "end, end, 2, 0");
    expectTurns({"a{n}b{m}", "n % 2 == 0 or m > 3"}, "end, 4, 2, 0");
    expectTurns({"a{n}b{m}", "n % 2 == 0 and n < m"}, "end, end, 2, 0");
    expectTurns({"a{n}b{n}", "n % 2 == 0"}, "end, end, 2, 0");
    expectTurns({"a{n}", "n % 9223372036854775807 == 1 and n % 2 == 0"}, "end, 9223372036854775807, 0, 2, 0");
}

TEST_CASE(turnsOfEachRuleDependOnItsOwnCondition)
{
    // The loops first, since their rules come after the others, then the two counts of the second rule.
    expectTurns({{"A", "<B>*x+", "1 == 1"}, {"B", "a{n}b{m}", "n >= 5"}}, "0, 1, 5, 0");
}

TEST_CASE(turnsOfARepetitionThatNoRuleHoldsAreNotWorthANumber)
{
    KernelPattern kernel = kernelOf("a{n}");
    kernel.add(BoundRepetition{kernel.rules.front().body - 1, 0});
    expectTrue(turnsCountedIn(kernel) == "0, end", "the repetition that was added belongs to no rule, and does not count for the one that does");
}

TEST_CASE(turnsAreCountedToTheEndWhereTheNumberLeavesTheRange)
{
    expectTurns({"a{n}", "n < 9223372036854775807"}, "9223372036854775807");
    expectTurns({"a{n}", "n <= 9223372036854775807"}, "end");
    expectTurns({"a{n}", "n >= 9223372036854775807"}, "9223372036854775807");
    expectTurns({"a{n}", "n >= 0-9223372036854775807-1"}, "0");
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
        const WorthOfTurns worth = turnsWorthCounting(kernel)[kernel.rules.front().body].value();
        const auto answerFor = [&](Integer value) { return LanguageEnumeration::conditionHolds(kernel, kernel.rules.front().condition, {value}); };
        expectTrue(worth.period == 1, "no remainder is asked for");
        for (Integer value = worth.from; value < farEnough; ++value) {
            expectTrue(answerFor(value) == answerFor(worth.from), std::format("{} gives {} turns and {} the same answer", condition, worth.from, value));
        }
    }
}

// The same when the condition asks for remainders: a number from there on is worth the one that is a period more.
TEST_CASE(turnsWorthCountingTellEveryAnswerOfRandomRemainders)
{
    constexpr Integer farEnough = 80;
    RepeatableRandom random(23122026);
    for (int trial = 0; trial < 300; ++trial) {
        std::string condition;
        for (int comparison = 0, comparisonCount = random.between(1, 3); comparison < comparisonCount; ++comparison) {
            constexpr const char* comparators[] = {"<", "<=", ">", ">=", "==", "!="};
            const std::string term = random.oneTimeIn(3) ? std::format("{}*n", random.between(1, 3)) : std::format("({}*n + {}) % {}", random.between(1, 5), random.between(0, 4), random.between(1, 6));
            condition += comparison == 0 ? "" : random.oneTimeIn(2) ? " and " : " or ";
            condition += std::format("{} {} {}", term, comparators[random.below(6)], random.between(0, 6));
        }
        const KernelPattern kernel = kernelOf({"a{n}", condition});
        const std::vector<std::optional<WorthOfTurns>> turns = turnsWorthCounting(kernel);
        const auto countsN = [&](const KernelExpression& expression) { return std::holds_alternative<BoundRepetition>(expression) && std::get<BoundRepetition>(expression).countVariable == 0; };
        const WorthOfTurns worth = turns[static_cast<std::size_t>(std::ranges::find_if(kernel.expressions, countsN) - kernel.expressions.begin())].value();
        const auto answerFor = [&](Integer value) {
            ValuationBox box(kernel.rules.front().variableNames.size());
            box[0] = AllowedValues::exactly(value);
            return conditionHasSolution(kernel, kernel.rules.front().condition, box);
        };
        for (Integer value = worth.from; value + worth.period < farEnough; ++value) {
            expectTrue(answerFor(value) == answerFor(value + worth.period), std::format("{} gives {} turns and {} the same answer", condition, value, value + worth.period));
        }
    }
}
