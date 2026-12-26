#pragma once

#include "PatternTesting.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace RandomRules {

using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRule;
using PatternTesting::TestedRules;

// Writes rules whose every feature the equations can follow with values up to the length of the word: the bodies
// counted by a variable always take at least one character.
class RandomRulesWriter {
public:
    explicit RandomRulesWriter(RepeatableRandom& randomSource)
        : random(randomSource)
    {
    }

    TestedRules writeRules()
    {
        ruleCount = random.between(1, 3);
        std::vector<TestedRule> rules;
        for (int rule = 0; rule < ruleCount; ++rule) {
            rules.push_back(writeRule(std::format("R{}", rule)));
        }
        return TestedRules(std::move(rules));
    }

    // Rules that often begin and end with a call to themselves, so that a word can be read in many ways.
    TestedRules writeAmbiguousRules()
    {
        ruleCount = random.between(1, 2);
        std::vector<TestedRule> rules;
        for (int rule = 0; rule < ruleCount; ++rule) {
            const bool counts = random.oneTimeIn(3);
            std::string expression = counts ? writeTwoCountedLetters() : writeLetters();
            for (int branch = random.between(1, 3); branch > 0; --branch) {
                expression += "|" + writeCallAtAnEnd(rule) + writeExpressionWithoutVariable(1) + (counts ? writeTwoCountedLetters() : "") + writeCallAtAnEnd(rule);
                expression += random.oneTimeIn(3) ? writeLetters() + "*" : "";
            }
            constexpr std::string_view conditions[] = {"x == y", "x != y", "x < y", "x + y == 2", "x > 1 or y == 0"};
            rules.push_back({std::format("R{}", rule), std::move(expression), counts ? std::string(conditions[random.below(5)]) : ""});
        }
        return TestedRules(std::move(rules));
    }

private:
    // The second count may be known only in one of two branches: the first one is then kept to the end of the rule.
    std::string writeTwoCountedLetters()
    {
        const std::string first = writeLetters();
        const std::string second = writeLetters();
        return random.oneTimeIn(3) ? std::format("{}{{x}}({}{{y}}|b(){{y}})", first, second) : std::format("{}{{x}}{}{{y}}", first, second);
    }

    std::string writeCallAtAnEnd(int rule)
    {
        if (random.oneTimeIn(4)) {
            return "";
        }
        return std::format("<R{}>", random.oneTimeIn(5) ? random.between(0, ruleCount - 1) : rule);
    }

    std::string writeLetters()
    {
        constexpr std::string_view choices[] = {"a", "b", "[ab]", "(ab)", "(ba)"};
        return std::string(choices[random.below(5)]);
    }

    std::string writeTwoExpressionsWithoutVariable(int depth, std::string_view separator)
    {
        const std::string first = writeExpressionWithoutVariable(depth);
        const std::string second = writeExpressionWithoutVariable(depth);
        return std::format("({}{}{})", first, separator, second);
    }

    std::string writeExpressionWithoutVariable(int depth)
    {
        switch (random.below(depth == 0 ? 5 : 14)) {
        case 0: return "a";
        case 1: return "b";
        case 2: return "[ab]";
        case 3: return "()";
        case 4: return std::format("<R{}>", random.below(static_cast<std::uint32_t>(ruleCount)));
        case 5: return writeTwoExpressionsWithoutVariable(depth - 1, "");
        case 6: return writeTwoExpressionsWithoutVariable(depth - 1, "|");
        case 7: return std::format("({})*", writeExpressionWithoutVariable(depth - 1));
        case 8: return std::format("({})+", writeExpressionWithoutVariable(depth - 1));
        case 9: return std::format("({})?", writeExpressionWithoutVariable(depth - 1));
        case 10: return std::format("({}){{2}}", writeExpressionWithoutVariable(depth - 1));
        case 11: return std::format("({}){{1,2}}", writeExpressionWithoutVariable(depth - 1));
        case 12: return std::format("({}){{2,1000}}", writeExpressionWithoutVariable(depth - 1));
        default: return std::format("({}){{,2}}", writeExpressionWithoutVariable(depth - 1));
        }
    }

    TestedRule writeRule(std::string name)
    {
        std::vector<std::string> variablesBoundOnEveryPath;
        bool hasGeneratedVariables = false;
        const auto bind = [&](const std::string& variable) {
            if (std::ranges::find(variablesBoundOnEveryPath, variable) == variablesBoundOnEveryPath.end()) {
                variablesBoundOnEveryPath.push_back(variable);
            }
        };
        std::string expression;
        const int itemCount = random.between(1, 4);
        for (int item = 0; item < itemCount; ++item) {
            const std::string variable = random.oneTimeIn(2) ? "x" : "y";
            const std::uint32_t kindOfItem = random.below(8);
            const std::string firstLetters = writeLetters();
            const std::string secondLetters = writeLetters();
            switch (kindOfItem) {
            case 0:
            case 1:
            case 2: expression += writeExpressionWithoutVariable(2); break;
            case 3:
                expression += std::format("{}{{{}}}", firstLetters, variable);
                bind(variable);
                break;
            case 4:
                expression += std::format("({0}{{{2}}}|{1}{{{2}}}{0})", firstLetters, secondLetters, variable);
                bind(variable);
                break;
            case 5: expression += std::format("({}{{{}}}|{})", firstLetters, variable, secondLetters); break;
            case 6:
                expression += std::format("({}{}){{{}}}", writeExpressionWithoutVariable(1), firstLetters, variable);
                bind(variable);
                break;
            default:
                if (variablesBoundOnEveryPath.empty() || hasGeneratedVariables) {
                    expression += writeExpressionWithoutVariable(1);
                } else {
                    const std::string& counted = variablesBoundOnEveryPath[random.below(static_cast<std::uint32_t>(variablesBoundOnEveryPath.size()))];
                    expression += std::format("{}{{{}}}", firstLetters, random.oneTimeIn(2) ? counted + "+1" : "2*" + counted);
                    hasGeneratedVariables = true;
                }
                break;
            }
        }
        std::string condition;
        if (!variablesBoundOnEveryPath.empty() && random.oneTimeIn(2)) {
            condition = writeCondition(variablesBoundOnEveryPath, 2, hasGeneratedVariables);
        }
        return {std::move(name), std::move(expression), std::move(condition)};
    }

    std::string writeTwoConditions(const std::vector<std::string>& variables, int depth, bool& hasGeneratedVariables, std::string_view connective)
    {
        const std::string first = writeCondition(variables, depth, hasGeneratedVariables);
        const std::string second = writeCondition(variables, depth, hasGeneratedVariables);
        return std::format("({} {} {})", first, connective, second);
    }

    std::string writeCondition(const std::vector<std::string>& variables, int depth, bool& hasGeneratedVariables)
    {
        const auto anyVariable = [&] { return variables[random.below(static_cast<std::uint32_t>(variables.size()))]; };
        constexpr std::string_view comparators[] = {"==", "!=", "<", "<=", ">", ">="};
        const std::string_view comparator = comparators[random.below(6)];
        if (depth > 0 && random.oneTimeIn(3)) {
            switch (random.below(3)) {
            case 0: return writeTwoConditions(variables, depth - 1, hasGeneratedVariables, "and");
            case 1: return writeTwoConditions(variables, depth - 1, hasGeneratedVariables, "or");
            default: return std::format("not ({})", writeCondition(variables, depth - 1, hasGeneratedVariables));
            }
        }
        const std::uint32_t kindOfComparison = random.below(5);
        const std::string first = anyVariable();
        const std::string second = anyVariable();
        switch (kindOfComparison) {
        case 0: return std::format("{} {} {}", first, comparator, random.between(0, 3));
        case 1: return std::format("{} {} {} + {}", first, comparator, second, random.between(0, 2));
        case 2: return std::format("2*{} {} {} - {}", first, comparator, second, random.between(0, 2));
        case 3: return std::format("{} + {} {} {}", first, second, comparator, random.between(0, 4));
        default: break;
        }
        if (hasGeneratedVariables) {
            return std::format("{} {} {}", first, comparator, second);
        }
        hasGeneratedVariables = true;
        const std::string subtracted = random.oneTimeIn(2) ? second : "0";
        const int divisor = random.between(2, 3);
        const int remainder = random.between(0, 1);
        return std::format("({} - {}) % {} == {}", first, subtracted, divisor, remainder);
    }

    RepeatableRandom& random;
    int ruleCount = 1;
};

}
