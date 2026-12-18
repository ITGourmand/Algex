#include "Algex/Kernel.hpp"

#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

ExpressionIndex KernelPattern::add(KernelExpression expression)
{
    expressions.push_back(std::move(expression));
    return static_cast<ExpressionIndex>(expressions.size() - 1);
}

ConditionIndex KernelPattern::add(KernelCondition condition)
{
    conditions.push_back(std::move(condition));
    return static_cast<ConditionIndex>(conditions.size() - 1);
}

std::optional<RuleIndex> KernelPattern::indexOfRuleNamed(std::string_view name) const
{
    const auto found = std::ranges::find(rules, name, &KernelRule::name);
    if (found == rules.end()) {
        return std::nullopt;
    }
    return static_cast<RuleIndex>(found - rules.begin());
}

std::vector<bool> variablesBoundOnEveryPath(const KernelPattern& pattern, const KernelRule& rule, ExpressionIndex expression)
{
    const std::size_t variableCount = rule.variableNames.size();
    return std::visit(
        Overloaded{
            [&](const OneCharacter&) { return std::vector<bool>(variableCount, false); },
            [&](const RuleCall&) { return std::vector<bool>(variableCount, false); },
            [&](const Concatenation& concatenation) {
                std::vector<bool> boundBySomePart(variableCount, false);
                for (const ExpressionIndex part : concatenation.parts) {
                    const std::vector<bool> boundByThisPart = variablesBoundOnEveryPath(pattern, rule, part);
                    for (std::size_t variable = 0; variable < variableCount; ++variable) {
                        boundBySomePart[variable] = boundBySomePart[variable] || boundByThisPart[variable];
                    }
                }
                return boundBySomePart;
            },
            [&](const Alternative& alternative) {
                std::vector<bool> boundByEveryBranch(variableCount, true);
                for (const ExpressionIndex branch : alternative.branches) {
                    const std::vector<bool> boundByThisBranch = variablesBoundOnEveryPath(pattern, rule, branch);
                    for (std::size_t variable = 0; variable < variableCount; ++variable) {
                        boundByEveryBranch[variable] = boundByEveryBranch[variable] && boundByThisBranch[variable];
                    }
                }
                return boundByEveryBranch;
            },
            [&](const BoundRepetition& repetition) {
                std::vector<bool> boundHere(variableCount, false);
                boundHere[repetition.countVariable] = true;
                return boundHere;
            },
        },
        pattern.expressions[expression]);
}

bool containsBoundRepetition(const KernelPattern& pattern, ExpressionIndex expression)
{
    const auto anyContains = [&](const std::vector<ExpressionIndex>& children) {
        return std::ranges::any_of(children, [&](ExpressionIndex child) { return containsBoundRepetition(pattern, child); });
    };
    return std::visit(
        Overloaded{
            [](const OneCharacter&) { return false; },
            [](const RuleCall&) { return false; },
            [&](const Concatenation& concatenation) { return anyContains(concatenation.parts); },
            [&](const Alternative& alternative) { return anyContains(alternative.branches); },
            [](const BoundRepetition&) { return true; },
        },
        pattern.expressions[expression]);
}

namespace {

// ─── Well-formedness ─────────────────────────────────────────────────────────

class WellFormednessChecker {
public:
    explicit WellFormednessChecker(const KernelPattern& pattern)
        : pattern(pattern)
    {
    }

    std::vector<std::string> violations()
    {
        checkThatReferencesPointBackwards();
        if (!found.empty()) {
            return found;
        }
        std::set<std::string_view> ruleNames;
        ruleOfBoundRepetition.assign(pattern.expressions.size(), nullptr);
        for (const KernelRule& rule : pattern.rules) {
            if (!ruleNames.insert(rule.name).second) {
                found.push_back(std::format("rule {} is defined twice", rule.name));
            }
            checkExpressionOfRule(rule, rule.body, false);
            checkConditionOfRule(rule, rule.condition);
        }
        return found;
    }

private:
    void checkThatReferencesPointBackwards()
    {
        if (pattern.rules.empty()) {
            found.push_back("the pattern has no rule");
        } else if (pattern.startRule >= pattern.rules.size()) {
            found.push_back("the start rule does not exist");
        }
        for (std::size_t index = 0; index < pattern.expressions.size(); ++index) {
            const auto requireEarlier = [&](ExpressionIndex child) {
                if (child >= index) {
                    found.push_back(std::format("expression {} refers to expression {}, which does not come before it", index, child));
                }
            };
            std::visit(
                Overloaded{
                    [](const OneCharacter&) {},
                    [&](const Concatenation& concatenation) { std::ranges::for_each(concatenation.parts, requireEarlier); },
                    [&](const Alternative& alternative) { std::ranges::for_each(alternative.branches, requireEarlier); },
                    [&](const RuleCall& call) {
                        if (call.rule >= pattern.rules.size()) {
                            found.push_back(std::format("expression {} calls rule {}, which does not exist", index, call.rule));
                        }
                    },
                    [&](const BoundRepetition& repetition) { requireEarlier(repetition.body); },
                },
                pattern.expressions[index]);
        }
        for (std::size_t index = 0; index < pattern.conditions.size(); ++index) {
            const auto requireEarlier = [&](ConditionIndex operand) {
                if (operand >= index) {
                    found.push_back(std::format("condition {} refers to condition {}, which does not come before it", index, operand));
                }
            };
            std::visit(
                Overloaded{
                    [](const AtMostZero&) {},
                    [&](const Conjunction& conjunction) { std::ranges::for_each(conjunction.operands, requireEarlier); },
                    [&](const Disjunction& disjunction) { std::ranges::for_each(disjunction.operands, requireEarlier); },
                    [&](const Negation& negation) { requireEarlier(negation.operand); },
                },
                pattern.conditions[index]);
        }
        for (const KernelRule& rule : pattern.rules) {
            if (rule.body >= pattern.expressions.size()) {
                found.push_back(std::format("the body of rule {} does not exist", rule.name));
            }
            if (rule.condition >= pattern.conditions.size()) {
                found.push_back(std::format("the condition of rule {} does not exist", rule.name));
            }
        }
    }

    void checkExpressionOfRule(const KernelRule& rule, ExpressionIndex expression, bool isInsideBoundRepetition)
    {
        const auto checkEach = [&](const std::vector<ExpressionIndex>& children) {
            for (const ExpressionIndex child : children) {
                checkExpressionOfRule(rule, child, isInsideBoundRepetition);
            }
        };
        std::visit(
            Overloaded{
                [](const OneCharacter&) {},
                [](const RuleCall&) {},
                [&](const Concatenation& concatenation) { checkEach(concatenation.parts); },
                [&](const Alternative& alternative) { checkEach(alternative.branches); },
                [&](const BoundRepetition& repetition) {
                    if (repetition.countVariable >= rule.variableNames.size()) {
                        found.push_back(std::format("rule {} repeats an expression with variable {}, which it does not have", rule.name, repetition.countVariable));
                    } else if (isInsideBoundRepetition) {
                        found.push_back(std::format("rule {}: the repetition bound to {} lies inside the body of another bound repetition", rule.name,
                            rule.variableNames[repetition.countVariable]));
                    }
                    const KernelRule*& ruleThatHoldsIt = ruleOfBoundRepetition[expression];
                    if (ruleThatHoldsIt != nullptr && ruleThatHoldsIt != &rule) {
                        found.push_back(std::format("rule {} and rule {} hold the same bound repetition, expression {}: its variable belongs to one rule only", ruleThatHoldsIt->name,
                            rule.name, expression));
                    }
                    ruleThatHoldsIt = &rule;
                    checkExpressionOfRule(rule, repetition.body, true);
                },
            },
            pattern.expressions[expression]);
    }

    void checkConditionOfRule(const KernelRule& rule, ConditionIndex condition)
    {
        const auto checkEach = [&](const std::vector<ConditionIndex>& operands) {
            for (const ConditionIndex operand : operands) {
                checkConditionOfRule(rule, operand);
            }
        };
        std::visit(
            Overloaded{
                [&](const AtMostZero& atMostZero) {
                    const std::vector<ScaledVariable>& scaledVariables = atMostZero.expression.scaledVariables;
                    for (std::size_t position = 0; position < scaledVariables.size(); ++position) {
                        if (scaledVariables[position].variable >= rule.variableNames.size()) {
                            found.push_back(std::format("the condition of rule {} uses variable {}, which the rule does not have", rule.name, scaledVariables[position].variable));
                        }
                        const bool comesInOrder = position == 0 || scaledVariables[position - 1].variable < scaledVariables[position].variable;
                        if (!comesInOrder || scaledVariables[position].coefficient == 0) {
                            found.push_back(std::format("the condition of rule {} holds a linear expression that is not in normal form: its variables must be sorted, each "
                                                        "written once, with a coefficient other than zero",
                                rule.name));
                        }
                    }
                },
                [&](const Conjunction& conjunction) { checkEach(conjunction.operands); },
                [&](const Disjunction& disjunction) { checkEach(disjunction.operands); },
                [&](const Negation& negation) { checkConditionOfRule(rule, negation.operand); },
            },
            pattern.conditions[condition]);
    }

    const KernelPattern& pattern;
    std::vector<std::string> found;
    std::vector<const KernelRule*> ruleOfBoundRepetition;
};

// ─── Description ─────────────────────────────────────────────────────────────

enum class Surroundings : unsigned char {
    RuleBody,
    ConcatenationPart,
    RepetitionBody,
};

class KernelDescriber {
public:
    explicit KernelDescriber(const KernelPattern& pattern)
        : pattern(pattern)
    {
    }

    std::string describe() const
    {
        std::string text;
        for (const KernelRule& rule : pattern.rules) {
            text += std::format("{} = {}", rule.name, expressionText(rule, rule.body, Surroundings::RuleBody));
            if (!isAlwaysTrue(rule.condition)) {
                text += std::format(" where {}", conditionText(rule, rule.condition, false));
            }
            text.push_back('\n');
        }
        return text;
    }

private:
    std::optional<char32_t> singleCharacterOf(ExpressionIndex expression) const
    {
        const OneCharacter* oneCharacter = std::get_if<OneCharacter>(&pattern.expressions[expression]);
        if (oneCharacter == nullptr || oneCharacter->allowedCharacters.ranges().size() != 1) {
            return std::nullopt;
        }
        const CharacterRange onlyRange = oneCharacter->allowedCharacters.ranges().front();
        return onlyRange.first == onlyRange.last ? std::optional(onlyRange.first) : std::nullopt;
    }

    bool isWrittenAsOneLiteral(const Concatenation& concatenation) const
    {
        return std::ranges::all_of(concatenation.parts, [&](ExpressionIndex part) { return singleCharacterOf(part).has_value(); });
    }

    std::string concatenationText(const KernelRule& rule, const Concatenation& concatenation) const
    {
        std::string text;
        std::string pendingLiteral;
        const auto appendPiece = [&](std::string_view piece) {
            if (!text.empty()) {
                text.push_back(' ');
            }
            text += piece;
        };
        const auto flushPendingLiteral = [&] {
            if (!pendingLiteral.empty()) {
                appendPiece(std::format("'{}'", pendingLiteral));
                pendingLiteral.clear();
            }
        };
        for (const ExpressionIndex part : concatenation.parts) {
            if (const std::optional<char32_t> character = singleCharacterOf(part)) {
                appendCharacterWithEscapes(pendingLiteral, *character, U'\'');
            } else {
                flushPendingLiteral();
                appendPiece(expressionText(rule, part, Surroundings::ConcatenationPart));
            }
        }
        flushPendingLiteral();
        return text.empty() ? "''" : text;
    }

    std::string expressionText(const KernelRule& rule, ExpressionIndex expression, Surroundings surroundings) const
    {
        const auto parenthesizedWhen = [](bool needsParentheses, std::string text) { return needsParentheses ? std::format("({})", text) : text; };
        return std::visit(
            Overloaded{
                [&](const OneCharacter& oneCharacter) { return oneCharacter.allowedCharacters.describe(); },
                [&](const RuleCall& call) { return pattern.rules[call.rule].name; },
                [&](const Concatenation& concatenation) {
                    const bool needsParentheses = surroundings == Surroundings::RepetitionBody && !isWrittenAsOneLiteral(concatenation);
                    return parenthesizedWhen(needsParentheses, concatenationText(rule, concatenation));
                },
                [&](const Alternative& alternative) {
                    if (alternative.branches.empty()) {
                        return std::string("[]");
                    }
                    std::string text;
                    for (const ExpressionIndex branch : alternative.branches) {
                        if (!text.empty()) {
                            text += " | ";
                        }
                        text += expressionText(rule, branch, Surroundings::RuleBody);
                    }
                    return parenthesizedWhen(surroundings != Surroundings::RuleBody, text);
                },
                [&](const BoundRepetition& repetition) {
                    return std::format("{}{{{}}}", expressionText(rule, repetition.body, Surroundings::RepetitionBody), rule.variableNames[repetition.countVariable]);
                },
            },
            pattern.expressions[expression]);
    }

    static std::string magnitudeText(Integer value)
    {
        const std::uint64_t magnitude = value < 0 ? 0 - static_cast<std::uint64_t>(value) : static_cast<std::uint64_t>(value);
        return std::format("{}", magnitude);
    }

    static std::string linearExpressionText(const KernelRule& rule, const LinearExpression& expression)
    {
        std::string text;
        for (const ScaledVariable& scaledVariable : expression.scaledVariables) {
            const bool isNegative = scaledVariable.coefficient < 0;
            text += text.empty() ? (isNegative ? "-" : "") : (isNegative ? " - " : " + ");
            if (scaledVariable.coefficient != 1 && scaledVariable.coefficient != -1) {
                text += magnitudeText(scaledVariable.coefficient) + "*";
            }
            text += rule.variableNames[scaledVariable.variable];
        }
        if (text.empty()) {
            return std::format("{}", expression.constant);
        }
        if (expression.constant != 0) {
            text += (expression.constant < 0 ? " - " : " + ") + magnitudeText(expression.constant);
        }
        return text;
    }

    bool isAlwaysTrue(ConditionIndex condition) const
    {
        const Conjunction* conjunction = std::get_if<Conjunction>(&pattern.conditions[condition]);
        return conjunction != nullptr && conjunction->operands.empty();
    }

    std::string operandsText(const KernelRule& rule, const std::vector<ConditionIndex>& operands, std::string_view connective, std::string_view textWithoutOperand,
        bool operandsAreInsideConjunction) const
    {
        if (operands.empty()) {
            return std::string(textWithoutOperand);
        }
        std::string text;
        for (const ConditionIndex operand : operands) {
            if (!text.empty()) {
                text += connective;
            }
            text += conditionText(rule, operand, operandsAreInsideConjunction && operands.size() > 1);
        }
        return text;
    }

    std::string conditionText(const KernelRule& rule, ConditionIndex condition, bool isInsideConjunction) const
    {
        return std::visit(
            Overloaded{
                [&](const AtMostZero& atMostZero) { return linearExpressionText(rule, atMostZero.expression) + " <= 0"; },
                [&](const Conjunction& conjunction) { return operandsText(rule, conjunction.operands, " and ", "true", true); },
                [&](const Disjunction& disjunction) {
                    const std::string text = operandsText(rule, disjunction.operands, " or ", "false", false);
                    return isInsideConjunction && disjunction.operands.size() > 1 ? std::format("({})", text) : text;
                },
                [&](const Negation& negation) { return std::format("not ({})", conditionText(rule, negation.operand, false)); },
            },
            pattern.conditions[condition]);
    }

    const KernelPattern& pattern;
};

}

std::vector<std::string> wellFormednessViolations(const KernelPattern& pattern)
{
    return WellFormednessChecker(pattern).violations();
}

std::string describeKernelPattern(const KernelPattern& pattern)
{
    return KernelDescriber(pattern).describe();
}

}
