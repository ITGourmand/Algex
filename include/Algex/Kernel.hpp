#pragma once

#include "Algex/CharacterSet.hpp"
#include "Algex/Integer.hpp"
#include "Algex/LinearExpression.hpp"
#include "Algex/Overloaded.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <variant>
#include <vector>

// The kernel of the language, as docs/engine.md defines it: five expressions, linear conditions, rules.
// Everything the notation of rules offers beyond that is translated to these structures (KernelTranslator).

namespace Algex {

using ExpressionIndex = std::uint32_t;
using ConditionIndex = std::uint32_t;
using RuleIndex = std::uint32_t;

struct OneCharacter {
    CharacterSet allowedCharacters;
};

// Zero parts is the empty word.
struct Concatenation {
    std::vector<ExpressionIndex> parts;
};

struct Alternative {
    std::vector<ExpressionIndex> branches;
};

struct RuleCall {
    RuleIndex rule = 0;
};

// The body, repeated as many times as the value of the variable in the rule that holds this expression.
struct BoundRepetition {
    ExpressionIndex body = 0;
    VariableIndex countVariable = 0;
};

using KernelExpression = std::variant<OneCharacter, Concatenation, Alternative, RuleCall, BoundRepetition>;

// expression <= 0
struct AtMostZero {
    LinearExpression expression;
};

// Zero operands is "true".
struct Conjunction {
    std::vector<ConditionIndex> operands;
};

// Zero operands is "false".
struct Disjunction {
    std::vector<ConditionIndex> operands;
};

struct Negation {
    ConditionIndex operand = 0;
};

using KernelCondition = std::variant<AtMostZero, Conjunction, Disjunction, Negation>;

// A variable that stands for  dividend % divisor. The condition of its rule says so: it is less than the divisor, and
// dividend == divisor × quotient + variable.
struct Remainder {
    VariableIndex variable = 0;
    LinearExpression dividend;
    Integer divisor = 1;
    // One variable or, when the dividend may be negative, two whose difference is the quotient. The condition says nothing
    // else of them.
    std::vector<VariableIndex> quotient;
};

// A rule is a scope: its variables take one value per call, chosen so that the condition holds.
struct KernelRule {
    std::string name;
    bool isGenerated = false;
    ExpressionIndex body = 0;
    ConditionIndex condition = 0;
    std::vector<std::string> variableNames;
    // Those that the condition defines. A dividend may hold the remainders that come before it. They add nothing to the
    // meaning of the rule: they spare whoever asks about the condition from finding them again.
    std::vector<Remainder> remainders = {};
};

// Expressions and conditions are immutable once added, refer only to earlier ones, and can be shared inside a rule.
// variablesBoundOnEveryPath, describeKernelPattern and the solver of conditions follow an expression or a condition
// part by part: a part shared twice is visited twice.
struct KernelPattern {
    std::vector<KernelExpression> expressions;
    std::vector<KernelCondition> conditions;
    std::vector<KernelRule> rules;
    RuleIndex startRule = 0;

    ExpressionIndex add(KernelExpression expression);
    ConditionIndex add(KernelCondition condition);
};

// The expressions that an expression is made of. The call of a rule has none: what it calls belongs to that rule.
[[nodiscard]] std::span<const ExpressionIndex> partsOf(const KernelExpression& expression);

// Whether the expression is the empty word and nothing else, as (), which is a concatenation of nothing.
[[nodiscard]] bool isTheEmptyWord(const KernelPattern& pattern, ExpressionIndex expression);

// The rules that a rule of a well-formed pattern reaches by its calls, itself first, in the order they are found.
[[nodiscard]] std::vector<RuleIndex> rulesReachableFrom(const KernelPattern& pattern, RuleIndex startRule);

// For each of these rules, the expressions that it is made of: each one once, after its parts.
[[nodiscard]] std::vector<std::vector<ExpressionIndex>> expressionsOfEachRule(const KernelPattern& pattern, std::span<const RuleIndex> rules);

// Whether one of the rules that a rule of a well-formed pattern reaches calls itself, directly or through others.
[[nodiscard]] bool reachesARuleThatCallsItself(const KernelPattern& pattern, RuleIndex startRule);

// Whether the condition is the one that every valuation satisfies: a conjunction of nothing, which is what a rule
// written without condition has.
[[nodiscard]] bool isConditionWithoutRequirement(const KernelPattern& pattern, ConditionIndex condition);

// Gives the action every comparison that the condition is made of: the linear expression that is at most zero.
template <typename Action>
void forEachComparisonIn(const KernelPattern& pattern, ConditionIndex condition, const Action& action)
{
    const auto lookIntoEach = [&](const std::vector<ConditionIndex>& operands) {
        for (const ConditionIndex operand : operands) {
            forEachComparisonIn(pattern, operand, action);
        }
    };
    std::visit(
        Overloaded{
            [&](const AtMostZero& atMostZero) { action(atMostZero.expression); },
            [&](const Conjunction& conjunction) { lookIntoEach(conjunction.operands); },
            [&](const Disjunction& disjunction) { lookIntoEach(disjunction.operands); },
            [&](const Negation& negation) { forEachComparisonIn(pattern, negation.operand, action); },
        },
        pattern.conditions[condition]);
}

// For each variable of the rule: whether every path through the expression goes through a repetition bound to it.
// The expression is one of a well-formed rule.
[[nodiscard]] std::vector<bool> variablesBoundOnEveryPath(const KernelPattern& pattern, const KernelRule& rule, ExpressionIndex expression);

// What makes the pattern ill-formed, in words; empty for a well-formed pattern. Checks the references between
// expressions, conditions, rules and variables, that no bound repetition lies inside the body of another one or
// belongs to two rules, and that the linear expressions are in normal form.
[[nodiscard]] std::vector<std::string> wellFormednessViolations(const KernelPattern& pattern);

// One line per rule, in the notation of rules:  SUM = a{n}b{m}a{p} where -n - m + p <= 0 and n + m - p <= 0
// A rule without a name is written without "name = ".
[[nodiscard]] std::string describeKernelPattern(const KernelPattern& pattern);

}
