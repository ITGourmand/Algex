#include "Algex/ConditionParts.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <set>
#include <variant>

namespace Algex {

namespace {

void addTheVariablesOf(const LinearExpression& expression, std::set<VariableIndex>& variables)
{
    for (const ScaledVariable& scaled : expression.scaledVariables) {
        variables.insert(scaled.variable);
    }
}

void addTheVariablesOf(ConditionIndex part, const KernelPattern& pattern, std::set<VariableIndex>& variables)
{
    forEachComparisonIn(pattern, part, [&](const LinearExpression& comparison) { addTheVariablesOf(comparison, variables); });
}

class PartsOfACondition {
public:
    PartsOfACondition(const KernelRule& ruleOfTheCondition, const KernelPattern& kernelPattern)
        : rule(ruleOfTheCondition)
        , pattern(kernelPattern)
    {
        parts.aboutOneVariable.resize(rule.variableNames.size());
        parts.isAmongSeveral.resize(rule.variableNames.size(), false);
        parts.definitionsOf.resize(rule.remainders.size());
    }

    ConditionParts find()
    {
        cut(rule.condition);
        return std::move(parts);
    }

private:
    void cut(ConditionIndex condition)
    {
        if (const Conjunction* conjunction = std::get_if<Conjunction>(&pattern.conditions[condition])) {
            std::ranges::for_each(conjunction->operands, [&](ConditionIndex operand) { cut(operand); });
        } else {
            addPart(condition);
        }
    }

    void addPart(ConditionIndex part)
    {
        std::set<VariableIndex> variables;
        addTheVariablesOf(part, pattern, variables);
        const auto defined = std::ranges::find_if(rule.remainders, [&](const Remainder& remainder) { return variables.contains(remainder.quotient.front()); });
        if (defined != rule.remainders.end()) {
            parts.definitionsOf[static_cast<std::size_t>(defined - rule.remainders.begin())].push_back(part);
            return;
        }
        replaceTheRemaindersIn(variables);
        if (variables.empty()) {
            parts.aboutNone.push_back(part);
        } else if (variables.size() == 1) {
            parts.aboutOneVariable[*variables.begin()].push_back(part);
        } else {
            parts.aboutSeveral.push_back(part);
            for (const VariableIndex variable : variables) {
                parts.isAmongSeveral[variable] = true;
            }
        }
    }

    // The last ones first: their dividends may hold the others.
    void replaceTheRemaindersIn(std::set<VariableIndex>& variables) const
    {
        for (const Remainder& remainder : rule.remainders | std::views::reverse) {
            if (variables.erase(remainder.variable) > 0) {
                addTheVariablesOf(remainder.dividend, variables);
            }
        }
    }

    const KernelRule& rule;
    const KernelPattern& pattern;
    ConditionParts parts;
};

}

ConditionParts partsOfTheConditionOf(const KernelRule& rule, const KernelPattern& pattern)
{
    return PartsOfACondition(rule, pattern).find();
}

std::vector<ConditionIndex> withTheirDefinitions(std::vector<ConditionIndex> someParts, const ConditionParts& parts, const KernelRule& rule, const KernelPattern& pattern)
{
    std::set<VariableIndex> variables;
    for (const ConditionIndex part : someParts) {
        addTheVariablesOf(part, pattern, variables);
    }
    for (std::size_t place = rule.remainders.size(); place-- > 0;) {
        if (variables.contains(rule.remainders[place].variable)) {
            addTheVariablesOf(rule.remainders[place].dividend, variables);
            std::ranges::copy(parts.definitionsOf[place], std::back_inserter(someParts));
        }
    }
    return someParts;
}

}
