#pragma once

#include "Algex/CharacterSet.hpp"
#include "Algex/LinearExpression.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The kernel of the language, as docs/semantics.md defines it: five expressions, linear conditions, rules.
// Everything the pattern syntax offers beyond that is translated to these structures (KernelTranslator).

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

// A rule is a scope: its variables take one value per call, chosen so that the condition holds.
struct KernelRule {
    std::string name;
    bool isGenerated = false;
    ExpressionIndex body = 0;
    ConditionIndex condition = 0;
    std::vector<std::string> variableNames;
};

// Expressions and conditions are immutable once added, refer only to earlier ones, and can be shared inside a rule.
// The functions below follow an expression part by part: a part shared twice is visited twice.
struct KernelPattern {
    std::vector<KernelExpression> expressions;
    std::vector<KernelCondition> conditions;
    std::vector<KernelRule> rules;
    RuleIndex startRule = 0;

    ExpressionIndex add(KernelExpression expression);
    ConditionIndex add(KernelCondition condition);

    [[nodiscard]] std::optional<RuleIndex> indexOfRuleNamed(std::string_view name) const;
};

// For each variable of the rule: whether every way through the expression goes through a repetition bound to it.
[[nodiscard]] std::vector<bool> variablesBoundOnEveryPath(const KernelPattern& pattern, const KernelRule& rule, ExpressionIndex expression);

[[nodiscard]] bool containsBoundRepetition(const KernelPattern& pattern, ExpressionIndex expression);

// What makes the pattern ill-formed, in words; empty for a well-formed pattern. Checks the references between
// expressions, conditions, rules and variables, that no bound repetition lies inside the body of another one or
// belongs to two rules, and that the linear expressions are in normal form.
[[nodiscard]] std::vector<std::string> wellFormednessViolations(const KernelPattern& pattern);

// One line per rule, in the notation of the pattern syntax:  SUM = 'a'{n} 'b'{m} 'a'{p} where n + m - p <= 0 and ...
[[nodiscard]] std::string describeKernelPattern(const KernelPattern& pattern);

}
