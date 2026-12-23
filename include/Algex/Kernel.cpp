#include "Algex/Kernel.hpp"

#include "Algex/Overloaded.hpp"
#include "Algex/RuleSource.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <optional>
#include <set>
#include <span>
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

std::span<const ExpressionIndex> partsOf(const KernelExpression& expression)
{
    using Parts = std::span<const ExpressionIndex>;
    return std::visit(
        Overloaded{
            [](const OneCharacter&) { return Parts(); },
            [](const RuleCall&) { return Parts(); },
            [](const Concatenation& concatenation) { return Parts(concatenation.parts); },
            [](const Alternative& alternative) { return Parts(alternative.branches); },
            [](const BoundRepetition& repetition) { return Parts(&repetition.body, 1); },
        },
        expression);
}

bool isTheEmptyWord(const KernelPattern& pattern, ExpressionIndex expression)
{
    const Concatenation* concatenation = std::get_if<Concatenation>(&pattern.expressions[expression]);
    return concatenation != nullptr && std::ranges::all_of(concatenation->parts, [&](ExpressionIndex part) { return isTheEmptyWord(pattern, part); });
}

// An expression is visited once, however many expressions hold it.
std::vector<RuleIndex> rulesReachableFrom(const KernelPattern& pattern, RuleIndex startRule)
{
    std::vector<bool> ruleIsReached(pattern.rules.size(), false);
    std::vector<bool> expressionIsReached(pattern.expressions.size(), false);
    std::vector<RuleIndex> reached;
    std::vector<ExpressionIndex> toVisit;
    const auto reachExpression = [&](ExpressionIndex expression) {
        if (!expressionIsReached[expression]) {
            expressionIsReached[expression] = true;
            toVisit.push_back(expression);
        }
    };
    const auto reachRule = [&](RuleIndex rule) {
        if (!ruleIsReached[rule]) {
            ruleIsReached[rule] = true;
            reached.push_back(rule);
            reachExpression(pattern.rules[rule].body);
        }
    };
    reachRule(startRule);
    while (!toVisit.empty()) {
        const KernelExpression& expression = pattern.expressions[toVisit.back()];
        toVisit.pop_back();
        std::ranges::for_each(partsOf(expression), reachExpression);
        if (const RuleCall* call = std::get_if<RuleCall>(&expression)) {
            reachRule(call->rule);
        }
    }
    return reached;
}

std::vector<std::vector<ExpressionIndex>> expressionsOfEachRule(const KernelPattern& pattern, std::span<const RuleIndex> rules)
{
    // For each expression, the last of these rules that was found to be made of it.
    std::vector<std::optional<RuleIndex>> lastHolderOf(pattern.expressions.size());
    std::vector<std::vector<ExpressionIndex>> expressionsOf;
    for (const RuleIndex rule : rules) {
        std::vector<ExpressionIndex>& found = expressionsOf.emplace_back();
        const auto find = [&](ExpressionIndex expression) {
            if (lastHolderOf[expression] != rule) {
                lastHolderOf[expression] = rule;
                found.push_back(expression);
            }
        };
        find(pattern.rules[rule].body);
        for (std::size_t next = 0; next < found.size(); ++next) {
            std::ranges::for_each(partsOf(pattern.expressions[found[next]]), find);
        }
        std::ranges::sort(found);
    }
    return expressionsOf;
}

// The rules that call no other are set aside, then those that only call these, and so on: what is left goes round in
// circles.
bool reachesARuleThatCallsItself(const KernelPattern& pattern, RuleIndex startRule)
{
    const std::vector<RuleIndex> rules = rulesReachableFrom(pattern, startRule);
    const std::vector<std::vector<ExpressionIndex>> expressionsOf = expressionsOfEachRule(pattern, rules);
    std::vector<std::vector<RuleIndex>> callersOf(pattern.rules.size());
    std::vector<std::size_t> callsLeftIn(pattern.rules.size(), 0);
    for (std::size_t place = 0; place < rules.size(); ++place) {
        for (const ExpressionIndex expression : expressionsOf[place]) {
            if (const RuleCall* call = std::get_if<RuleCall>(&pattern.expressions[expression])) {
                callersOf[call->rule].push_back(rules[place]);
                ++callsLeftIn[rules[place]];
            }
        }
    }
    std::vector<RuleIndex> setAside;
    std::ranges::copy_if(rules, std::back_inserter(setAside), [&](RuleIndex rule) { return callsLeftIn[rule] == 0; });
    for (std::size_t next = 0; next < setAside.size(); ++next) {
        for (const RuleIndex caller : callersOf[setAside[next]]) {
            if (--callsLeftIn[caller] == 0) {
                setAside.push_back(caller);
            }
        }
    }
    return setAside.size() < rules.size();
}

bool isConditionWithoutRequirement(const KernelPattern& pattern, ConditionIndex condition)
{
    const Conjunction* conjunction = std::get_if<Conjunction>(&pattern.conditions[condition]);
    return conjunction != nullptr && conjunction->operands.empty();
}

namespace {

// The variables that every path through an expression binds, in increasing order; or every variable there is, when
// no path goes through the expression at all.
struct VariablesBoundOnEveryPath {
    bool isEveryVariable = false;
    std::vector<VariableIndex> variables;
};

// A path through a concatenation goes through every part: it binds what some part binds.
VariablesBoundOnEveryPath boundBySomeOf(const std::vector<VariablesBoundOnEveryPath>& boundByEachPart)
{
    VariablesBoundOnEveryPath bound;
    for (const VariablesBoundOnEveryPath& boundByThePart : boundByEachPart) {
        bound.isEveryVariable = bound.isEveryVariable || boundByThePart.isEveryVariable;
        bound.variables.insert(bound.variables.end(), boundByThePart.variables.begin(), boundByThePart.variables.end());
    }
    std::ranges::sort(bound.variables);
    const auto repeatedVariables = std::ranges::unique(bound.variables);
    bound.variables.erase(repeatedVariables.begin(), repeatedVariables.end());
    return bound;
}

// A path through an alternative goes through one branch: it binds what every branch binds.
VariablesBoundOnEveryPath boundByEachOf(std::vector<VariablesBoundOnEveryPath> boundByEachBranch)
{
    VariablesBoundOnEveryPath bound{.isEveryVariable = true, .variables = {}};
    for (VariablesBoundOnEveryPath& boundByTheBranch : boundByEachBranch) {
        if (boundByTheBranch.isEveryVariable) {
            continue;
        }
        if (bound.isEveryVariable) {
            bound = std::move(boundByTheBranch);
            continue;
        }
        std::vector<VariableIndex> boundByBoth;
        std::ranges::set_intersection(bound.variables, boundByTheBranch.variables, std::back_inserter(boundByBoth));
        bound.variables = std::move(boundByBoth);
    }
    return bound;
}

VariablesBoundOnEveryPath variablesBoundOnEveryPathOf(const KernelPattern& pattern, ExpressionIndex expression)
{
    const auto boundByEach = [&](const std::vector<ExpressionIndex>& parts) {
        std::vector<VariablesBoundOnEveryPath> bound;
        for (const ExpressionIndex part : parts) {
            bound.push_back(variablesBoundOnEveryPathOf(pattern, part));
        }
        return bound;
    };
    return std::visit(
        Overloaded{
            [](const OneCharacter&) { return VariablesBoundOnEveryPath{}; },
            [](const RuleCall&) { return VariablesBoundOnEveryPath{}; },
            [](const BoundRepetition& repetition) { return VariablesBoundOnEveryPath{.isEveryVariable = false, .variables = {repetition.countVariable}}; },
            [&](const Concatenation& concatenation) { return boundBySomeOf(boundByEach(concatenation.parts)); },
            [&](const Alternative& alternative) { return boundByEachOf(boundByEach(alternative.branches)); },
        },
        pattern.expressions[expression]);
}

}

std::vector<bool> variablesBoundOnEveryPath(const KernelPattern& pattern, const KernelRule& rule, ExpressionIndex expression)
{
    const VariablesBoundOnEveryPath bound = variablesBoundOnEveryPathOf(pattern, expression);
    std::vector<bool> isBoundOnEveryPath(rule.variableNames.size(), bound.isEveryVariable);
    for (const VariableIndex variable : bound.variables) {
        isBoundOnEveryPath[variable] = true;
    }
    return isBoundOnEveryPath;
}

namespace {

// ─── Well-formedness ─────────────────────────────────────────────────────────

class WellFormednessChecker {
public:
    explicit WellFormednessChecker(const KernelPattern& checkedPattern)
        : pattern(checkedPattern)
    {
    }

    // The rules are followed only once every reference leads somewhere.
    std::vector<std::string> violations()
    {
        checkTheReferencesOfExpressions();
        checkTheReferencesOfConditions();
        checkTheReferencesOfRules();
        if (found.empty()) {
            checkEachRule();
        }
        return found;
    }

private:
    enum class Place : unsigned char {
        OutsideBoundRepetitions,
        InsideABoundRepetition,
    };

    struct LastRuleCheckedInEachPlace {
        const KernelRule* outsideBoundRepetitions = nullptr;
        const KernelRule* insideABoundRepetition = nullptr;
    };

    void checkTheReferencesOfExpressions()
    {
        for (std::size_t index = 0; index < pattern.expressions.size(); ++index) {
            const auto requireEarlier = [&](ExpressionIndex part) {
                if (part >= index) {
                    found.push_back(std::format("expression {} refers to expression {}, which does not come before it", index, part));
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
    }

    void checkTheReferencesOfConditions()
    {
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
    }

    void checkTheReferencesOfRules()
    {
        if (pattern.rules.empty()) {
            found.push_back("the pattern has no rule");
        } else if (pattern.startRule >= pattern.rules.size()) {
            found.push_back("the start rule does not exist");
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

    void checkEachRule()
    {
        std::set<std::string_view> ruleNames;
        ruleOfBoundRepetition.assign(pattern.expressions.size(), nullptr);
        lastRuleCheckedOfExpression.assign(pattern.expressions.size(), {});
        lastRuleCheckedOfCondition.assign(pattern.conditions.size(), nullptr);
        for (const KernelRule& rule : pattern.rules) {
            if (!ruleNames.insert(rule.name).second) {
                found.push_back(std::format("rule {} is defined twice", rule.name));
            }
            checkExpressionOfRule(rule, rule.body, Place::OutsideBoundRepetitions);
            checkConditionOfRule(rule, rule.condition);
        }
    }

    // An expression that the rule holds at several places is checked once: twice when one of the places is inside a
    // bound repetition and another is not.
    bool isCheckedForTheFirstTime(const KernelRule& rule, ExpressionIndex expression, Place place)
    {
        LastRuleCheckedInEachPlace& lastRules = lastRuleCheckedOfExpression[expression];
        const KernelRule*& lastRuleChecked = place == Place::InsideABoundRepetition ? lastRules.insideABoundRepetition : lastRules.outsideBoundRepetitions;
        return std::exchange(lastRuleChecked, &rule) != &rule;
    }

    void checkExpressionOfRule(const KernelRule& rule, ExpressionIndex expression, Place place)
    {
        if (!isCheckedForTheFirstTime(rule, expression, place)) {
            return;
        }
        const auto checkEach = [&](const std::vector<ExpressionIndex>& parts) {
            for (const ExpressionIndex part : parts) {
                checkExpressionOfRule(rule, part, place);
            }
        };
        std::visit(
            Overloaded{
                [](const OneCharacter&) {},
                [](const RuleCall&) {},
                [&](const Concatenation& concatenation) { checkEach(concatenation.parts); },
                [&](const Alternative& alternative) { checkEach(alternative.branches); },
                [&](const BoundRepetition& repetition) {
                    checkBoundRepetitionOfRule(rule, expression, repetition, place);
                    checkExpressionOfRule(rule, repetition.body, Place::InsideABoundRepetition);
                },
            },
            pattern.expressions[expression]);
    }

    void checkBoundRepetitionOfRule(const KernelRule& rule, ExpressionIndex expression, const BoundRepetition& repetition, Place place)
    {
        if (repetition.countVariable >= rule.variableNames.size()) {
            found.push_back(std::format("rule {} repeats an expression with variable {}, which it does not have", rule.name, repetition.countVariable));
        } else if (place == Place::InsideABoundRepetition) {
            found.push_back(
                std::format("rule {}: the repetition bound to {} lies inside the body of another bound repetition", rule.name, rule.variableNames[repetition.countVariable]));
        }
        const KernelRule*& ruleThatHoldsIt = ruleOfBoundRepetition[expression];
        if (ruleThatHoldsIt != nullptr && ruleThatHoldsIt != &rule) {
            found.push_back(std::format("rule {} and rule {} hold the same bound repetition, expression {}: its variable belongs to one rule only", ruleThatHoldsIt->name,
                rule.name, expression));
        }
        ruleThatHoldsIt = &rule;
    }

    void checkConditionOfRule(const KernelRule& rule, ConditionIndex condition)
    {
        const bool wasCheckedAlready = std::exchange(lastRuleCheckedOfCondition[condition], &rule) == &rule;
        if (wasCheckedAlready) {
            return;
        }
        const auto checkEach = [&](const std::vector<ConditionIndex>& operands) {
            for (const ConditionIndex operand : operands) {
                checkConditionOfRule(rule, operand);
            }
        };
        std::visit(
            Overloaded{
                [&](const AtMostZero& atMostZero) { checkLinearExpressionOfRule(rule, atMostZero.expression); },
                [&](const Conjunction& conjunction) { checkEach(conjunction.operands); },
                [&](const Disjunction& disjunction) { checkEach(disjunction.operands); },
                [&](const Negation& negation) { checkConditionOfRule(rule, negation.operand); },
            },
            pattern.conditions[condition]);
    }

    void checkLinearExpressionOfRule(const KernelRule& rule, const LinearExpression& expression)
    {
        const std::vector<ScaledVariable>& scaledVariables = expression.scaledVariables;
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
    }

    const KernelPattern& pattern;
    std::vector<std::string> found;
    std::vector<const KernelRule*> ruleOfBoundRepetition;
    std::vector<LastRuleCheckedInEachPlace> lastRuleCheckedOfExpression;
    std::vector<const KernelRule*> lastRuleCheckedOfCondition;
};

// ─── Description ─────────────────────────────────────────────────────────────

// What stands around an expression decides whether it is written in parentheses.
enum class Surroundings : unsigned char {
    RuleBody,
    ConcatenationPart,
    RepetitionBody,
};

// How tightly the text of a condition holds together: "or" holds less than "and", which holds less than a comparison.
// Among the operands of a connective, a text that holds less than the connective is written in parentheses.
enum class Binding : unsigned char {
    Or,
    And,
    Whole,
};

struct ConditionText {
    std::string text;
    Binding binding = Binding::Whole;
};

class KernelDescriber {
public:
    explicit KernelDescriber(const KernelPattern& describedPattern)
        : pattern(describedPattern)
    {
    }

    std::string describe() const
    {
        std::string text;
        for (const KernelRule& rule : pattern.rules) {
            const std::string condition = isConditionWithoutRequirement(pattern, rule.condition) ? std::string() : describedCondition(rule, rule.condition).text;
            text += shownOnOneLine(rule.name, expressionText(rule, rule.body, Surroundings::RuleBody), condition);
            text.push_back('\n');
        }
        return text;
    }

private:
    static std::string parenthesizedWhen(bool needsParentheses, std::string text)
    {
        return needsParentheses ? std::format("({})", text) : text;
    }

    std::string concatenationText(const KernelRule& rule, const Concatenation& concatenation, Surroundings surroundings) const
    {
        if (concatenation.parts.empty()) {
            return "()";
        }
        if (concatenation.parts.size() == 1) {
            return expressionText(rule, concatenation.parts.front(), surroundings);
        }
        std::string text;
        for (const ExpressionIndex part : concatenation.parts) {
            text += expressionText(rule, part, Surroundings::ConcatenationPart);
        }
        return parenthesizedWhen(surroundings == Surroundings::RepetitionBody, std::move(text));
    }

    std::string alternativeText(const KernelRule& rule, const Alternative& alternative, Surroundings surroundings) const
    {
        if (alternative.branches.empty()) {
            return "[]";
        }
        if (alternative.branches.size() == 1) {
            return expressionText(rule, alternative.branches.front(), surroundings);
        }
        std::string text;
        for (const ExpressionIndex branch : alternative.branches) {
            if (!text.empty()) {
                text.push_back('|');
            }
            text += expressionText(rule, branch, Surroundings::RuleBody);
        }
        return parenthesizedWhen(surroundings != Surroundings::RuleBody, std::move(text));
    }

    std::string expressionText(const KernelRule& rule, ExpressionIndex expression, Surroundings surroundings) const
    {
        return std::visit(
            Overloaded{
                [&](const OneCharacter& oneCharacter) { return oneCharacter.allowedCharacters.describe(); },
                [&](const RuleCall& call) { return std::format("<{}>", pattern.rules[call.rule].name); },
                [&](const Concatenation& concatenation) { return concatenationText(rule, concatenation, surroundings); },
                [&](const Alternative& alternative) { return alternativeText(rule, alternative, surroundings); },
                [&](const BoundRepetition& repetition) {
                    const std::string body = expressionText(rule, repetition.body, Surroundings::RepetitionBody);
                    const std::string text = std::format("{}{{{}}}", body, rule.variableNames[repetition.countVariable]);
                    return parenthesizedWhen(surroundings == Surroundings::RepetitionBody, text);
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

    // No operand is written as the word that is given for it, and one operand as that operand alone.
    ConditionText joinedConditions(const KernelRule& rule, const std::vector<ConditionIndex>& operands, Binding binding, std::string_view connective,
        std::string_view textWithoutOperand) const
    {
        if (operands.empty()) {
            return {std::string(textWithoutOperand)};
        }
        if (operands.size() == 1) {
            return describedCondition(rule, operands.front());
        }
        std::string text;
        for (const ConditionIndex operand : operands) {
            const ConditionText operandText = describedCondition(rule, operand);
            if (!text.empty()) {
                text += connective;
            }
            text += parenthesizedWhen(operandText.binding < binding, operandText.text);
        }
        return {std::move(text), binding};
    }

    ConditionText describedCondition(const KernelRule& rule, ConditionIndex condition) const
    {
        return std::visit(
            Overloaded{
                [&](const AtMostZero& atMostZero) { return ConditionText{linearExpressionText(rule, atMostZero.expression) + " <= 0"}; },
                [&](const Conjunction& conjunction) { return joinedConditions(rule, conjunction.operands, Binding::And, " and ", "true"); },
                [&](const Disjunction& disjunction) { return joinedConditions(rule, disjunction.operands, Binding::Or, " or ", "false"); },
                [&](const Negation& negation) { return ConditionText{std::format("not ({})", describedCondition(rule, negation.operand).text)}; },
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
