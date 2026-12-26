#include "Algex/Algex.hpp"
#include "Algex/ConditionAnswers.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"
#include "tools/RandomKernels.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::kernelOf;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;
using RandomKernels::randomCondition;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

// A rule whose variables are all bound to the empty word, so that only its condition matters.
TestedRules ruleOfCondition(std::string_view variables, std::string_view condition)
{
    std::string expression = "()";
    for (const char variable : variables) {
        expression += std::format("(){{{}}}", variable);
    }
    return {std::move(expression), std::string(condition)};
}

bool hasSolution(std::string_view variables, std::string_view condition, const ValuationBox& box, std::source_location location = std::source_location::current())
{
    const KernelPattern kernel = kernelOf(ruleOfCondition(variables, condition), location);
    const KernelRule& rule = kernel.rules[0];
    ValuationBox boxOfEveryVariable(rule.variableNames.size());
    std::ranges::copy(box, boxOfEveryVariable.begin());
    return conditionHasSolution(kernel, rule.condition, boxOfEveryVariable);
}

bool hasSolution(std::string_view variables, std::string_view condition, std::source_location location = std::source_location::current())
{
    return hasSolution(variables, condition, ValuationBox(variables.size()), location);
}

constexpr AllowedValues exactly(Integer value)
{
    return AllowedValues::exactly(value);
}

constexpr AllowedValues atLeast(Integer value)
{
    return AllowedValues::atLeast(value);
}

// Tries every valuation of the box whose values stay at or below the limit.
bool someValuationUpToHolds(const KernelPattern& pattern, const KernelRule& rule, const ValuationBox& box, Integer limit)
{
    std::vector<Integer> values(box.size());
    for (std::size_t variable = 0; variable < box.size(); ++variable) {
        values[variable] = box[variable].least;
        if (box[variable].least > limit) {
            return false;
        }
    }
    for (;;) {
        if (LanguageEnumeration::conditionHolds(pattern, rule.condition, values)) {
            return true;
        }
        std::size_t variable = 0;
        while (variable < box.size() && values[variable] == std::min(box[variable].most, limit)) {
            values[variable] = box[variable].least;
            ++variable;
        }
        if (variable == box.size()) {
            return false;
        }
        ++values[variable];
    }
}

}

// ─── Boxes ───────────────────────────────────────────────────────────────────

TEST_CASE(boxesIntersectVariableByVariable)
{
    expectTrue(intersectionOf({exactly(3), atLeast(0)}, {atLeast(2), atLeast(5)}) == ValuationBox{exactly(3), atLeast(5)}, "an exact value inside the other range");
    expectTrue(intersectionOf({atLeast(1)}, {atLeast(4)}) == ValuationBox{atLeast(4)}, "the higher of two minimums");
    expectTrue(intersectionOf({exactly(2)}, {exactly(2)}) == ValuationBox{exactly(2)}, "the same exact value");
    expectTrue(!intersectionOf({exactly(2)}, {exactly(3)}), "two different exact values");
    expectTrue(!intersectionOf({exactly(2)}, {atLeast(3)}) && !intersectionOf({atLeast(3)}, {exactly(2)}), "an exact value below the minimum");
    expectTrue(intersectionOf({{2, 6}}, {{4, 9}}) == ValuationBox{{4, 6}} && intersectionOf({{2, 6}}, {{6, 9}}) == ValuationBox{exactly(6)}, "what two ranges share");
    expectTrue(intersectionOf({{2, 6}}, {atLeast(3)}) == ValuationBox{{3, 6}} && !intersectionOf({{2, 6}}, {atLeast(7)}), "a range and a minimum");
    expectTrue(intersectionOf({}, {}) == ValuationBox{}, "no variable at all");
}

TEST_CASE(valuesOfTwoRanges)
{
    expectTrue(valuesInBoth({2, 6}, {4, 9}) == AllowedValues{4, 6} && valuesInBoth(atLeast(3), exactly(3)) == exactly(3), "what both allow");
    expectTrue(!valuesInBoth({2, 6}, atLeast(7)) && !valuesInBoth(exactly(2), exactly(3)), "nothing");
    expectTrue(valuesInEither({2, 6}, {4, 9}) == AllowedValues{2, 9} && valuesInEither(exactly(3), exactly(2)) == AllowedValues{2, 3}, "ranges that share values or follow each other");
    expectTrue(valuesInEither(atLeast(5), {0, 4}) == atLeast(0) && valuesInEither({1, 9}, {2, 3}) == AllowedValues{1, 9}, "a range without end, and one inside the other");
    expectTrue(!valuesInEither(exactly(2), exactly(4)) && !valuesInEither(atLeast(6), {0, 4}), "a value between them is in neither");
}

TEST_CASE(allowedValuesTellWhatTheyAre)
{
    expectTrue(exactly(3).isExact() && !atLeast(3).isExact() && !AllowedValues{3, 4}.isExact(), "one value, or several");
    expectTrue(AllowedValues{}.isEveryValue() && atLeast(0).isEveryValue() && !atLeast(1).isEveryValue() && !AllowedValues{0, 7}.isEveryValue(), "every natural number, or some of them");
}

// ─── Conditions with a known answer ──────────────────────────────────────────

TEST_CASE(solverDecidesConditionsWithoutUnknown)
{
    expectTrue(hasSolution("n", "n == 3", {exactly(3)}), "3 == 3");
    expectTrue(!hasSolution("n", "n == 3", {exactly(4)}), "4 == 3");
    expectTrue(hasSolution("nm", "n < m and not (m == 5)", {exactly(2), exactly(4)}), "2 < 4 and 4 != 5");
    expectTrue(!hasSolution("nm", "n < m and not (m == 5)", {exactly(2), exactly(5)}), "m is 5");
    expectTrue(hasSolution("", "1 <= 2") && !hasSolution("", "2 <= 1"), "constants only");
}

TEST_CASE(solverFindsValuesForUnboundedVariables)
{
    expectTrue(hasSolution("n", "n >= 1000000"), "a large value exists");
    expectTrue(!hasSolution("n", "n < 0"), "no natural number is negative");
    expectTrue(hasSolution("n", "n == 0") && hasSolution("n", "n <= 0"), "zero is a natural number");
    expectTrue(!hasSolution("n", "n == 2", {atLeast(3)}), "the minimum of the box excludes 2");
    expectTrue(hasSolution("n", "n != 3", {atLeast(3)}), "4 is allowed");
    expectTrue(hasSolution("n", "n >= 5", {{2, 5}}) && !hasSolution("n", "n >= 6", {{2, 5}}), "the maximum of the box is 5");
    expectTrue(hasSolution("nm", "n == 2*m", {{3, 5}, atLeast(0)}) && !hasSolution("nm", "n == 6*m", {{1, 5}, atLeast(0)}), "4 is even, and nothing from 1 to 5 is a multiple of 6");
    expectTrue(!hasSolution("n", "n < 5 and n > 5"), "an empty interval");
    expectTrue(hasSolution("n", "n > 4 and n < 6"), "the interval that holds 5 only");
    expectTrue(!hasSolution("n", "n > 4 and n < 5"), "no integer strictly between 4 and 5");
}

TEST_CASE(solverRespectsIntegerDivisibility)
{
    expectTrue(!hasSolution("nm", "2*n == 2*m + 1"), "an even number is never odd");
    expectTrue(hasSolution("nm", "2*n == 2*m + 2"), "n = m + 1");
    expectTrue(!hasSolution("nm", "3*n + 5*m == 7"), "7 is not 3n + 5m over the naturals");
    expectTrue(hasSolution("nm", "3*n + 5*m == 8"), "8 = 3 + 5");
    expectTrue(hasSolution("nm", "3*n - 5*m == 1"), "3·2 - 5·1 = 1");
    expectTrue(!hasSolution("nm", "6*n - 9*m == 2"), "a multiple of 3 is never 2");
    expectTrue(!hasSolution("n", "2*n > 4 and 2*n < 6"), "no even number strictly between 4 and 6");
    expectTrue(hasSolution("n", "3*n >= 4 and 3*n <= 6"), "6 is a multiple of 3");
    expectTrue(!hasSolution("n", "3*n >= 4 and 3*n <= 5"), "no multiple of 3 between 4 and 5");
}

TEST_CASE(solverHandlesRemainders)
{
    expectTrue(hasSolution("n", "n % 3 == 1", {exactly(7)}) && !hasSolution("n", "n % 3 == 1", {exactly(8)}), "7 and 8 modulo 3");
    expectTrue(hasSolution("n", "n % 2 == 0 and n % 3 == 0 and n > 0", {atLeast(1)}), "6 is a multiple of 2 and 3");
    expectTrue(!hasSolution("n", "n % 2 == 0 and n % 2 == 1"), "no number is even and odd");
    expectTrue(!hasSolution("n", "n % 4 == 1 and n % 2 == 0"), "a number that is 1 modulo 4 is odd");
    expectTrue(hasSolution("n", "n % 4 == 3 and n % 6 == 5 and n < 12"), "11");
    expectTrue(!hasSolution("n", "n % 4 == 3 and n % 6 == 5 and n < 11"), "11 is the smallest");
    expectTrue(hasSolution("nm", "(n - m) % 5 == 4", {exactly(1), exactly(2)}), "the remainder of -1 by 5 is 4, never negative");
    expectTrue(!hasSolution("nm", "(n - m) % 5 == 1", {exactly(1), exactly(2)}), "and it is not 1");
    expectTrue(hasSolution("n", "n % 1000 == 999 and n > 5000"), "a large modulus");
}

TEST_CASE(solverCombinesConnectives)
{
    expectTrue(hasSolution("nm", "(n == 1 or n == 2) and (m == n + 1 or m == 0) and n + m == 5"), "n = 2, m = 3");
    expectTrue(!hasSolution("nm", "(n == 1 or n == 2) and (m == n + 1 or m == 0) and n + m == 4"), "no combination sums to 4");
    expectTrue(hasSolution("nm", "not (n <= m) and not (n >= m + 2)"), "n = m + 1");
    expectTrue(!hasSolution("nm", "not (n <= m) and not (n >= m + 1)"), "nothing strictly between m and m + 1");
    expectTrue(hasSolution("abc", "a < b < c and c - a == 2"), "three consecutive numbers");
    expectTrue(!hasSolution("abc", "a < b < c and c - a == 1"), "no room for b");
}

TEST_CASE(solverLeavesVariablesTheConditionDoesNotMentionAlone)
{
    expectTrue(hasSolution("nm", "n == 2", {atLeast(0), atLeast(1000)}), "m plays no part");
    expectTrue(hasSolution("nm", "1 <= 2", {atLeast(7), exactly(3)}), "no variable plays a part");
}

TEST_CASE(solverReportsNumbersThatLeaveTheSixtyFourBitRange)
{
    bool overflowWasReported = false;
    try {
        (void)hasSolution("nm", "4611686018427387904 * n - 3 * m == 1 and 3 * n - 4611686018427387904 * m == 2");
    } catch (const std::overflow_error&) {
        overflowWasReported = true;
    }
    expectTrue(overflowWasReported, "the solver does not wrap silently");
}

TEST_CASE(solverRefusesAConditionWithTooManyUnknowns)
{
    const auto patternWhoseConditionSums = [](std::size_t variableCount) {
        std::string expression = "()";
        std::string sum = "0";
        for (std::size_t variable = 0; variable < variableCount; ++variable) {
            expression += std::format("(){{v{}}}", variable);
            sum += std::format(" + v{}", variable);
        }
        return compiled({std::move(expression), sum + " == 7"});
    };
    expectTrue(patternWhoseConditionSums(maximumUnknownsOfOneCondition).accepts(""), "as many unknowns as the limit allows");
    bool limitWasReported = false;
    try {
        (void)patternWhoseConditionSums(maximumUnknownsOfOneCondition + 1).accepts("");
    } catch (const SolverLimitExceeded& refusal) {
        limitWasReported = std::string_view(refusal.what()).contains("too many unknowns");
    }
    expectTrue(limitWasReported, "one unknown more is refused");
}

TEST_CASE(solverStopsAsSoonAsWhatIsRequiredHasNoSolution)
{
    std::string manyExcludedValues = "n >= 5";
    for (int excluded = 5; excluded < 65; ++excluded) {
        manyExcludedValues += std::format(" and n != {}", excluded);
    }
    expectTrue(hasSolution("n", manyExcludedValues), "the first value that is not excluded, 65, is found without trying every combination");
    expectTrue(!hasSolution("n", manyExcludedValues + " and n <= 64"), "and with it excluded too, nothing is left");

    std::string severalRemainders = "0 == 0";
    for (int divisor = 2; divisor <= 5; ++divisor) {
        severalRemainders += std::format(" and n % {} != 1 and m % {} != 0", divisor, divisor);
    }
    expectTrue(hasSolution("nm", severalRemainders), "n = 0 and m = 1 satisfy eight conditions on remainders");
    expectTrue(hasSolution("n", "n % 2 == 1 and n % 3 == 2 and n % 5 == 4 and n % 7 == 6"), "209 has these four remainders");
    expectTrue(!hasSolution("n", "n % 6 == 1 and n % 4 == 2"), "an odd number is not twice an odd number");
}

TEST_CASE(solverRefusesAConditionWithTooManyDisjunctions)
{
    std::string condition = "n >= 0";
    for (int excluded = 0; excluded < 1100; ++excluded) {
        condition += std::format(" and n != {}", 2 * excluded);
    }
    bool limitWasReported = false;
    bool answer = false;
    try {
        answer = hasSolution("n", condition);
    } catch (const SolverLimitExceeded&) {
        limitWasReported = true;
    }
    expectTrue(limitWasReported || answer, "eleven hundred excluded values: the solver finds n = 1, or says that it gives up");
}

TEST_CASE(solverGivesUpOnAConditionThatTakesTooManySteps)
{
    constexpr std::string_view variables = "abcdefgh";
    std::string condition = "0 == 0";
    for (const char variable : variables) {
        condition += std::format(" and {} <= 1", variable);
    }
    for (std::size_t first = 0; first < variables.size(); ++first) {
        for (std::size_t second = first + 1; second < variables.size(); ++second) {
            condition += std::format(" and {} != {}", variables[first], variables[second]);
        }
    }
    bool limitWasReported = false;
    bool answer = true;
    try {
        answer = hasSolution(variables, condition);
    } catch (const SolverLimitExceeded& refusal) {
        limitWasReported = std::string_view(refusal.what()).contains("too many steps");
    }
    expectTrue(limitWasReported || !answer, "eight values among 0 and 1 cannot all differ: the solver says no, or says that it gives up");
}

// ─── The answers that a computation remembers ────────────────────────────────

TEST_CASE(conditionAnswersAreThoseOfTheSolverForEachRule)
{
    const KernelPattern kernel = kernelOf({{"A", "a{n}b{m}<B><C>", "n < m"}, {"B", "b{n}", "n == 3"}, {"C", "c{n}"}});
    ConditionAnswers answers(kernel);
    for (int time = 0; time < 2; ++time) {
        expectTrue(answers.conditionHoldsSomewhereIn({exactly(4), atLeast(0)}, 0) && !answers.conditionHoldsSomewhereIn({exactly(4), {0, 4}}, 0), "4 < m");
        expectTrue(!answers.conditionHoldsSomewhereIn({exactly(4)}, 1) && answers.conditionHoldsSomewhereIn({atLeast(0)}, 1), "the variable of another rule");
        expectTrue(answers.conditionHoldsSomewhereIn({exactly(4)}, 2), "a rule without condition allows everything");
        expectTrue(answers.answerWithinReach({exactly(4), exactly(5)}, 0) == true && answers.answerWithinReach({exactly(5), exactly(5)}, 0) == false, "one valuation");
    }
}

TEST_CASE(conditionAnswersTellWhatIsBeyondTheSolver)
{
    constexpr Integer fewSteps = 100;
    const KernelPattern hard = kernelOf({"a{n}b{m}", "1000003*n == 999983*m + 1"});
    ConditionAnswers answers(hard, fewSteps);
    for (int time = 0; time < 2; ++time) {
        expectTrue(!answers.answerWithinReach({atLeast(0), atLeast(0)}, 0).has_value(), "no answer comes in a hundred steps");
        bool limitWasReported = false;
        try {
            static_cast<void>(answers.conditionHoldsSomewhereIn({atLeast(0), atLeast(0)}, 0));
        } catch (const SolverLimitExceeded&) {
            limitWasReported = true;
        }
        expectTrue(limitWasReported, "and whoever needs one is told why there is none");
        expectTrue(answers.answerWithinReach({exactly(1), exactly(1)}, 0) == false, "two numbers are no trouble");
    }
    const KernelPattern large = kernelOf({"a{n}b{m}", "n + m >= 0"});
    ConditionAnswers answersThatLeaveTheRange(large);
    expectTrue(!answersThatLeaveTheRange.answerWithinReach({exactly(9223372036854775806), exactly(9223372036854775806)}, 0).has_value(), "a sum that leaves the range is no answer either");
}

// ─── Against the enumeration of every valuation ──────────────────────────────

TEST_CASE(solverAgreesWithTheEnumerationOnRandomConditions)
{
    constexpr Integer limit = 9;
    RepeatableRandom random(20261218);
    int satisfiableCount = 0;
    for (int trial = 0; trial < 1500; ++trial) {
        KernelPattern pattern;
        const std::size_t variableCount = static_cast<std::size_t>(random.between(1, 3));
        std::vector<ConditionIndex> requirements{randomCondition(pattern, random, variableCount, 3)};
        ValuationBox box(variableCount);
        std::vector<std::string> names;
        for (VariableIndex variable = 0; variable < variableCount; ++variable) {
            names.push_back(std::format("v{}", variable));
            const Integer least = random.oneTimeIn(2) ? 0 : random.between(0, 6);
            box[variable] = random.oneTimeIn(4) ? exactly(least) : random.oneTimeIn(3) ? AllowedValues{least, least + random.between(1, 4)} : atLeast(least);
            requirements.push_back(pattern.add(AtMostZero{LinearExpression{-limit, {{variable, 1}}}}));
        }
        const ExpressionIndex body = pattern.add(Concatenation{});
        const ConditionIndex condition = pattern.add(Conjunction{std::move(requirements)});
        pattern.rules.push_back(KernelRule{"C", false, body, condition, names});

        const bool expected = someValuationUpToHolds(pattern, pattern.rules[0], box, limit);
        const bool actual = conditionHasSolution(pattern, pattern.rules[0].condition, box);
        satisfiableCount += expected ? 1 : 0;
        expectTrue(actual == expected, std::format("trial {}: the solver says {} for {}", trial, actual, describeKernelPattern(pattern)));
    }
    expectTrue(satisfiableCount > 300 && satisfiableCount < 1200, std::format("the trials mix both answers ({} satisfiable)", satisfiableCount));
}

// ─── Answers without elimination ─────────────────────────────────────────────

TEST_CASE(extremeValuesAnswerAsTheSolverDoes)
{
    constexpr const char* comparators[] = {"<", "<=", ">", ">=", "==", "!="};
    RepeatableRandom random(26122026);
    int answeredCount = 0;
    int exactCount = 0;
    int singleCount = 0;
    for (int trial = 0; trial < 2000; ++trial) {
        std::string condition;
        int partCount = 0;
        for (int comparison = 0, comparisonCount = random.between(1, 4); comparison < comparisonCount; ++comparison) {
            const char* const comparator = comparators[random.below(6)];
            // The kernel writes an equality with two comparisons.
            partCount += comparator[1] == '=' && comparator[0] != '<' && comparator[0] != '>' ? 2 : 1;
            condition += comparison == 0 ? "" : random.oneTimeIn(2) ? " and " : " or ";
            condition += std::format("{}({}*n - {}*m + {} {} 0)", random.oneTimeIn(4) ? "not " : "", random.between(0, 3), random.between(0, 3), random.between(0, 12), comparator);
        }
        const KernelPattern kernel = PatternTesting::kernelOf({"a{n}b{m}", condition});
        const KernelPattern opposite = PatternTesting::kernelOf({"a{n}b{m}", "not (" + condition + ")"});
        ValuationBox box(2);
        for (AllowedValues& values : box) {
            const Integer least = random.between(0, 10);
            values = random.oneTimeIn(2) ? AllowedValues::exactly(least) : random.oneTimeIn(2) ? AllowedValues::atLeast(least) : AllowedValues{least, least + random.between(0, 5)};
        }
        const TruthOfACondition truth = truthByTheExtremeValues(kernel, kernel.rules.front().condition, box);
        const bool isExact = box[0].isExact() && box[1].isExact();
        answeredCount += truth.holdsSomewhere && truth.failsSomewhere ? 1 : 0;
        exactCount += isExact ? 1 : 0;
        singleCount += partCount == 1 && !isExact ? 1 : 0;
        expectTrue((truth.holdsSomewhere && truth.failsSomewhere) || (partCount > 1 && !isExact), std::format("{} is a calculation when it is one comparison, or once n and m are known", condition));
        expectTrue(!truth.holdsSomewhere || *truth.holdsSomewhere == conditionHasSolution(kernel, kernel.rules.front().condition, box), std::format("the extreme values and the solver do not agree on {}", condition));
        expectTrue(!truth.failsSomewhere || *truth.failsSomewhere == conditionHasSolution(opposite, opposite.rules.front().condition, box), std::format("the extreme values and the solver do not agree on the opposite of {}", condition));
    }
    expectTrue(exactCount > 300 && singleCount > 100 && answeredCount > exactCount + singleCount + 200, std::format("{} answers, {} for numbers that are known and {} for one comparison", answeredCount, exactCount, singleCount));
}

TEST_CASE(extremeValuesSayNothingBeyondTheIntegers)
{
    const KernelPattern kernel = PatternTesting::kernelOf({"a{n}b{m}", "4*n - 4*m > 0"});
    constexpr Integer great = Integer{1} << 62;
    const auto truthFor = [&](AllowedValues n, AllowedValues m) { return truthByTheExtremeValues(kernel, kernel.rules.front().condition, ValuationBox{n, m}); };
    constexpr TruthOfACondition everywhere{.holdsSomewhere = true, .failsSomewhere = false};
    constexpr TruthOfACondition nowhere{.holdsSomewhere = false, .failsSomewhere = true};
    constexpr TruthOfACondition inPlaces{.holdsSomewhere = true, .failsSomewhere = true};
    expectTrue(truthFor(AllowedValues::exactly(great), AllowedValues::exactly(0)) == TruthOfACondition{}, "four times this number is out of range");
    expectTrue(truthFor(AllowedValues::exactly(5), AllowedValues::exactly(4)) == everywhere && truthFor(AllowedValues::atLeast(5), AllowedValues::exactly(4)) == everywhere, "any number from five on is more than four");
    expectTrue(truthFor(AllowedValues::exactly(4), AllowedValues::atLeast(4)) == nowhere && truthFor(AllowedValues::atLeast(4), AllowedValues::exactly(4)) == inPlaces, "four is not more than four, and a greater number would be");
    expectTrue(truthFor(AllowedValues{0, 9}, AllowedValues::atLeast(9)) == nowhere && truthFor(AllowedValues{0, 9}, AllowedValues::atLeast(8)) == inPlaces, "nine may be more than eight and no more");
}
