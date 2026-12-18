#include "Algex/Algex.hpp"
#include "Algex/Overloaded.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <optional>
#include <source_location>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace Algex;
using PatternTesting::compiled;
using PatternTesting::RepeatableRandom;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

// A rule whose variables are all bound to the empty word, so that only its condition matters.
Pattern patternOfCondition(std::string_view variables, std::string_view condition, std::source_location location = std::source_location::current())
{
    std::string source = "C = '' ";
    for (const char variable : variables) {
        source += std::format("''{{{}}} ", variable);
    }
    return compiled(source + "where " + std::string(condition), location);
}

bool hasSolution(std::string_view variables, std::string_view condition, const ValuationBox& box, std::source_location location = std::source_location::current())
{
    const Pattern pattern = patternOfCondition(variables, condition, location);
    const KernelRule& rule = pattern.kernel().rules[0];
    ValuationBox boxOfEveryVariable(rule.variableNames.size());
    std::ranges::copy(box, boxOfEveryVariable.begin());
    return conditionHasSolution(pattern.kernel(), rule, boxOfEveryVariable);
}

bool hasSolution(std::string_view variables, std::string_view condition, std::source_location location = std::source_location::current())
{
    return hasSolution(variables, condition, ValuationBox(variables.size()), location);
}

constexpr AllowedValues exactly(Integer value)
{
    return {value, true};
}

constexpr AllowedValues atLeast(Integer value)
{
    return {value, false};
}

bool holds(const KernelPattern& pattern, ConditionIndex condition, const std::vector<Integer>& values)
{
    const auto valueOf = [&](const LinearExpression& expression) {
        Integer value = expression.constant;
        for (const ScaledVariable& scaledVariable : expression.scaledVariables) {
            value += scaledVariable.coefficient * values[scaledVariable.variable];
        }
        return value;
    };
    return std::visit(
        Overloaded{
            [&](const AtMostZero& atMostZero) { return valueOf(atMostZero.expression) <= 0; },
            [&](const Conjunction& conjunction) { return std::ranges::all_of(conjunction.operands, [&](ConditionIndex operand) { return holds(pattern, operand, values); }); },
            [&](const Disjunction& disjunction) { return std::ranges::any_of(disjunction.operands, [&](ConditionIndex operand) { return holds(pattern, operand, values); }); },
            [&](const Negation& negation) { return !holds(pattern, negation.operand, values); },
        },
        pattern.conditions[condition]);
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
        if (holds(pattern, rule.condition, values)) {
            return true;
        }
        std::size_t variable = 0;
        while (variable < box.size() && (box[variable].isExact || values[variable] == limit)) {
            values[variable] = box[variable].least;
            ++variable;
        }
        if (variable == box.size()) {
            return false;
        }
        ++values[variable];
    }
}

ConditionIndex randomCondition(KernelPattern& pattern, RepeatableRandom& random, std::size_t variableCount, int depth)
{
    if (depth == 0 || random.oneTimeIn(3)) {
        LinearExpression expression;
        expression.constant = random.between(-9, 9);
        for (VariableIndex variable = 0; variable < variableCount; ++variable) {
            const int coefficient = random.oneTimeIn(3) ? 0 : random.between(-4, 4);
            if (coefficient != 0) {
                expression.scaledVariables.push_back({variable, coefficient});
            }
        }
        return pattern.add(AtMostZero{std::move(expression)});
    }
    if (random.oneTimeIn(5)) {
        return pattern.add(Negation{randomCondition(pattern, random, variableCount, depth - 1)});
    }
    std::vector<ConditionIndex> operands;
    const int operandCount = random.between(2, 3);
    for (int operand = 0; operand < operandCount; ++operand) {
        operands.push_back(randomCondition(pattern, random, variableCount, depth - 1));
    }
    return random.oneTimeIn(2) ? pattern.add(Conjunction{std::move(operands)}) : pattern.add(Disjunction{std::move(operands)});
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
    expectTrue(intersectionOf({}, {}) == ValuationBox{}, "no variable at all");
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
        std::string source = "C = '' ";
        std::string sum = "0";
        for (std::size_t variable = 0; variable < variableCount; ++variable) {
            source += std::format("''{{v{}}} ", variable);
            sum += std::format(" + v{}", variable);
        }
        return compiled(source + "where " + sum + " == 7");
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
            box[variable] = random.oneTimeIn(4) ? exactly(random.between(0, 6)) : atLeast(random.oneTimeIn(2) ? 0 : random.between(0, 6));
            requirements.push_back(pattern.add(AtMostZero{LinearExpression{-limit, {{variable, 1}}}}));
        }
        const ExpressionIndex body = pattern.add(Concatenation{});
        const ConditionIndex condition = pattern.add(Conjunction{std::move(requirements)});
        pattern.rules.push_back(KernelRule{"C", false, body, condition, names});

        const bool expected = someValuationUpToHolds(pattern, pattern.rules[0], box, limit);
        const bool actual = conditionHasSolution(pattern, pattern.rules[0], box);
        satisfiableCount += expected ? 1 : 0;
        expectTrue(actual == expected, std::format("trial {}: the solver says {} for {}", trial, actual, describeKernelPattern(pattern)));
    }
    expectTrue(satisfiableCount > 300 && satisfiableCount < 1200, std::format("the trials mix both answers ({} satisfiable)", satisfiableCount));
}
