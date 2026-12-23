#pragma once

#include "Algex/Algex.hpp"
#include "PatternTesting.hpp"

#include <cstddef>
#include <cstdint>
#include <format>
#include <utility>
#include <vector>

namespace RandomKernels {

using PatternTesting::RepeatableRandom;

// A condition on the first variables of a rule: comparisons of linear terms with small coefficients, joined at random.
inline Algex::ConditionIndex randomCondition(Algex::KernelPattern& pattern, RepeatableRandom& random, std::size_t variableCount, int depth)
{
    if (depth == 0 || random.oneTimeIn(3)) {
        Algex::LinearExpression expression;
        expression.constant = random.between(-9, 9);
        for (Algex::VariableIndex variable = 0; variable < variableCount; ++variable) {
            const int coefficient = random.oneTimeIn(3) ? 0 : random.between(-4, 4);
            if (coefficient != 0) {
                expression.scaledVariables.push_back({variable, coefficient});
            }
        }
        return pattern.add(Algex::AtMostZero{std::move(expression)});
    }
    if (random.oneTimeIn(5)) {
        return pattern.add(Algex::Negation{randomCondition(pattern, random, variableCount, depth - 1)});
    }
    std::vector<Algex::ConditionIndex> operands;
    const int operandCount = random.between(2, 3);
    for (int operand = 0; operand < operandCount; ++operand) {
        operands.push_back(randomCondition(pattern, random, variableCount, depth - 1));
    }
    return random.oneTimeIn(2) ? pattern.add(Algex::Conjunction{std::move(operands)}) : pattern.add(Algex::Disjunction{std::move(operands)});
}

// Writes well-formed kernels of a few rules that call each other at random, with what the notation of rules rarely
// writes: sets without character, alternatives without branch, repetitions of what matches nothing, parts held twice
// or shared between rules. A condition lets no variable go above the largest value, so that trying every value up to
// it settles any question about the rule.
class RandomKernelWriter {
public:
    RandomKernelWriter(RepeatableRandom& randomSource, Algex::Integer largestValueOfAVariable)
        : random(randomSource)
        , largestValue(largestValueOfAVariable)
    {
    }

    Algex::KernelPattern writeKernel()
    {
        Algex::KernelPattern pattern;
        expressionsThatCanBeHeldAnywhere.clear();
        ruleCount = static_cast<std::uint32_t>(random.between(1, 4));
        for (std::uint32_t rule = 0; rule < ruleCount; ++rule) {
            pattern.rules.push_back(writeRule(pattern, rule));
        }
        return pattern;
    }

private:
    enum class Place : unsigned char {
        OutsideBoundRepetitions,
        InsideABoundRepetition,
    };

    Algex::KernelRule writeRule(Algex::KernelPattern& pattern, std::uint32_t number)
    {
        Algex::KernelRule rule;
        rule.name = std::format("R{}", number);
        rule.isGenerated = number > 0 && random.oneTimeIn(4);
        variableCount = random.below(4);
        for (std::uint32_t variable = 0; variable < variableCount; ++variable) {
            rule.variableNames.push_back(std::format("v{}", variable));
        }
        rule.body = writeExpression(pattern, 3, Place::OutsideBoundRepetitions);
        rule.condition = writeCondition(pattern);
        return rule;
    }

    // No condition, a condition that asks some variables for one turn at least, or any condition.
    Algex::ConditionIndex writeCondition(Algex::KernelPattern& pattern)
    {
        const std::uint32_t kindOfCondition = random.below(3);
        if (kindOfCondition == 0) {
            return pattern.add(Algex::Conjunction{});
        }
        std::vector<Algex::ConditionIndex> requirements;
        if (kindOfCondition == 1) {
            requirements.push_back(randomCondition(pattern, random, variableCount, 2));
        }
        for (Algex::VariableIndex variable = 0; variable < variableCount; ++variable) {
            if (kindOfCondition == 2 && random.oneTimeIn(2)) {
                requirements.push_back(pattern.add(Algex::AtMostZero{Algex::LinearExpression{1, {{variable, -1}}}}));
            }
            requirements.push_back(pattern.add(Algex::AtMostZero{Algex::LinearExpression{-largestValue, {{variable, 1}}}}));
        }
        return pattern.add(Algex::Conjunction{std::move(requirements)});
    }

    std::vector<Algex::ExpressionIndex> writeExpressions(Algex::KernelPattern& pattern, int depth, Place place)
    {
        std::vector<Algex::ExpressionIndex> expressions;
        for (int count = random.between(2, 3); count > 0; --count) {
            expressions.push_back(writeExpression(pattern, depth, place));
        }
        return expressions;
    }

    // One time in six, an expression written earlier, in this rule or in another: one that holds no bound repetition,
    // which is what can be held anywhere.
    Algex::ExpressionIndex writeExpression(Algex::KernelPattern& pattern, int depth, Place place)
    {
        if (!expressionsThatCanBeHeldAnywhere.empty() && random.oneTimeIn(6)) {
            return expressionsThatCanBeHeldAnywhere[random.below(static_cast<std::uint32_t>(expressionsThatCanBeHeldAnywhere.size()))];
        }
        const std::uint32_t boundRepetitionCountBefore = boundRepetitionCount;
        const Algex::ExpressionIndex expression = writeNewExpression(pattern, depth, place);
        if (boundRepetitionCount == boundRepetitionCountBefore) {
            expressionsThatCanBeHeldAnywhere.push_back(expression);
        }
        return expression;
    }

    Algex::ExpressionIndex writeNewExpression(Algex::KernelPattern& pattern, int depth, Place place)
    {
        const bool canHoldABoundRepetition = place == Place::OutsideBoundRepetitions && variableCount > 0;
        switch (random.below(depth == 0 ? 8 : 16)) {
        case 0:
        case 1:
        case 2: return pattern.add(Algex::OneCharacter{Algex::CharacterSet::ofCharacter(U'a')});
        case 3: return pattern.add(Algex::OneCharacter{Algex::CharacterSet::none()});
        case 4: return pattern.add(Algex::Concatenation{});
        case 5: return random.oneTimeIn(3) ? pattern.add(Algex::Alternative{}) : pattern.add(Algex::Concatenation{});
        case 6:
        case 7: return pattern.add(Algex::RuleCall{random.below(ruleCount)});
        case 8:
        case 9:
        case 10: return pattern.add(Algex::Concatenation{writeExpressions(pattern, depth - 1, place)});
        case 11:
        case 12: return pattern.add(Algex::Alternative{writeExpressions(pattern, depth - 1, place)});
        default:
            if (!canHoldABoundRepetition) {
                return pattern.add(Algex::Alternative{writeExpressions(pattern, depth - 1, place)});
            }
            ++boundRepetitionCount;
            return pattern.add(Algex::BoundRepetition{writeExpression(pattern, depth - 1, Place::InsideABoundRepetition), random.below(variableCount)});
        }
    }

    RepeatableRandom& random;
    Algex::Integer largestValue;
    std::uint32_t ruleCount = 1;
    std::uint32_t variableCount = 0;
    std::uint32_t boundRepetitionCount = 0;
    std::vector<Algex::ExpressionIndex> expressionsThatCanBeHeldAnywhere;
};

}
