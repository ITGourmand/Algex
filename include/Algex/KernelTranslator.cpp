#include "Algex/KernelTranslator.hpp"

#include "Algex/EmptinessWarnings.hpp"
#include "Algex/Overloaded.hpp"
#include "Algex/SyntaxWarnings.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

namespace {

constexpr std::string_view loopRefusal = "a repetition counted by a variable cannot be inside a loop: every turn would need its own value. "
                                         "Give the loop body its own rule";

constexpr std::string_view rangeRefusal = "this number leaves the range of 64-bit integers";

struct VariableMention {
    VariableIndex variable = 0;
    SourceSpan span;
};

// A repetition whose count is computed, as in b{n+1}: the generated variable that counts its turns.
struct ComputedCount {
    VariableIndex turns = 0;
    SourceSpan span;
};

// What is known of a written rule while its expression and its condition are being translated.
struct RuleInTranslation {
    RuleIndex kernelRule = 0;
    std::vector<std::string> variableNames;
    std::map<std::string, VariableIndex> variableOfName;
    std::vector<bool> variableCountsSomeRepetition;
    std::size_t generatedVariableCount = 0;
    std::size_t generatedRuleCount = 0;
    std::vector<VariableMention> mentionsInConditions;
    std::vector<ComputedCount> computedCounts;
    std::vector<ConditionIndex> generatedConditions;
    std::vector<Remainder> remainders;
    std::vector<ExpressionIndex> repetitionsOfTheEmptyWord;
    // The rule that each name leads to when the expression writes it between < and >.
    std::map<std::string_view, RuleIndex> callableRuleOfName;
    bool holdsARefusedLoop = false;
};

// An expression is closed when it holds no repetition counted by a variable, and open otherwise: only a closed
// expression may be the body of a loop.
struct TranslatedExpression {
    ExpressionIndex expression = 0;
    std::optional<SourceSpan> firstRepetitionCountedByVariable;
    // How many times the expression holds its most copied part, once its constant repetitions are written out.
    std::size_t copiesWrittenOut = 1;
    bool copyLimitIsAlreadyRefused = false;

    [[nodiscard]] static TranslatedExpression closed(ExpressionIndex expression) { return {expression, std::nullopt}; }
    [[nodiscard]] static TranslatedExpression openAt(SourceSpan repetitionCountedByVariable, ExpressionIndex expression) { return {expression, repetitionCountedByVariable}; }

    [[nodiscard]] bool isClosed() const { return !firstRepetitionCountedByVariable.has_value(); }

    // A sequence or a choice holds what its parts hold.
    void holdAlso(const TranslatedExpression& part)
    {
        if (!firstRepetitionCountedByVariable) {
            firstRepetitionCountedByVariable = part.firstRepetitionCountedByVariable;
        }
        copiesWrittenOut = std::max(copiesWrittenOut, part.copiesWrittenOut);
        copyLimitIsAlreadyRefused = copyLimitIsAlreadyRefused || part.copyLimitIsAlreadyRefused;
    }

    [[nodiscard]] TranslatedExpression wrappedIn(ExpressionIndex wrappingExpression) const
    {
        TranslatedExpression wrapped = *this;
        wrapped.expression = wrappingExpression;
        return wrapped;
    }
};

bool canBeNegative(const LinearExpression& expression)
{
    return expression.constant < 0 || std::ranges::any_of(expression.scaledVariables, [](const ScaledVariable& scaledVariable) { return scaledVariable.coefficient < 0; });
}

// The counts of a repetition; a bound that is not written is absent.
struct CountBounds {
    std::optional<LinearExpression> least;
    std::optional<LinearExpression> most;

    [[nodiscard]] bool areConstant() const { return (!least || least->isConstant()) && (!most || most->isConstant()); }
};

class Translator {
public:
    explicit Translator(const PatternSyntax& patternSyntax)
        : syntax(patternSyntax)
    {
    }

    std::expected<TranslatedPattern, std::vector<Diagnostic>> translate()
    {
        declareWrittenRules();
        for (RuleIndex writtenRule = 0; writtenRule < syntax.rules.size(); ++writtenRule) {
            translateWrittenRule(writtenRule);
        }
        if (!refusals.empty()) {
            return std::unexpected(inReadingOrder(std::move(refusals)));
        }
        if (const std::vector<std::string> violations = wellFormednessViolations(kernel); !violations.empty()) {
            throw std::logic_error("Algex: the translation produced an ill-formed kernel: " + violations.front());
        }
        std::vector<Diagnostic> warnings = warningsAboutWhatIsWritten(syntax);
        std::ranges::move(warningsAboutRulesThatMatchNoWord(syntax, kernel, writtenRuleHoldsAComputedCount), std::back_inserter(warnings));
        return TranslatedPattern{std::move(kernel), inReadingOrder(std::move(warnings))};
    }

private:
    void refuse(SourceSpan span, std::string message)
    {
        refusals.push_back({span, std::move(message)});
    }

    // Rule after rule, and in a rule its name, its expression, then its condition.
    static std::vector<Diagnostic> inReadingOrder(std::vector<Diagnostic> diagnostics)
    {
        std::ranges::stable_sort(diagnostics, {}, [](const Diagnostic& diagnostic) { return std::tuple(diagnostic.span.rule, diagnostic.span.part, diagnostic.span.begin); });
        return diagnostics;
    }

    [[nodiscard]] SourceSpan spanOf(SyntaxIndex node) const { return syntax.nodes[node].span; }

    // ─── Rules ───────────────────────────────────────────────────────────────

    // The written rules come first in the kernel, each under its own number: the first one is the start rule.
    void declareWrittenRules()
    {
        for (const RuleSyntax& writtenRule : syntax.rules) {
            kernel.rules.emplace_back().name = writtenRule.fullName;
        }
    }

    // Named after the written rule whose translation needs it: Lines#1
    RuleIndex addGeneratedRule()
    {
        std::string name = std::format("{}#{}", kernel.rules[currentRule.kernelRule].name, ++currentRule.generatedRuleCount);
        KernelRule& generated = kernel.rules.emplace_back();
        generated.name = std::move(name);
        generated.isGenerated = true;
        return static_cast<RuleIndex>(kernel.rules.size() - 1);
    }

    [[nodiscard]] const RuleSyntax& writtenRuleInTranslation() const { return syntax.rules[currentRule.kernelRule]; }

    void translateWrittenRule(RuleIndex writtenRule)
    {
        currentRule = RuleInTranslation{};
        currentRule.kernelRule = writtenRule;
        declareCallableRules();
        translateBodyAndCondition();
        if (!currentRule.holdsARefusedLoop) {
            refuseConditionsOnUnboundVariables();
        }
        writtenRuleHoldsAComputedCount.push_back(!currentRule.computedCounts.empty());
    }

    // The rule of the kernel is filled last: translating the body may add rules to the kernel, which moves them.
    void translateBodyAndCondition()
    {
        const RuleSyntax& written = writtenRuleInTranslation();
        const ExpressionIndex writtenBody = translateExpression(written.body).expression;
        const std::optional<ConditionIndex> writtenCondition = written.condition ? std::optional(translateCondition(*written.condition)) : std::nullopt;
        const ExpressionIndex body = bodyFollowedByTheRepetitionsOfTheEmptyWord(writtenBody);
        const ConditionIndex condition = conditionJoinedToTheGeneratedOnes(writtenCondition);
        KernelRule& rule = kernel.rules[currentRule.kernelRule];
        rule.body = body;
        rule.condition = condition;
        rule.variableNames = currentRule.variableNames;
        rule.remainders = currentRule.remainders;
    }

    // Between < and >, a name must lead to one rule: the first rule that bears a name answers to it, and a second one
    // is refused, once for the name.
    void declareCallableRules()
    {
        std::set<std::string_view> namesAlreadyRefused;
        for (const RuleIndex callable : writtenRuleInTranslation().callableRules) {
            const std::string_view name = syntax.rules[callable].name;
            const auto [firstOfItsName, isTheFirstOfItsName] = currentRule.callableRuleOfName.try_emplace(name, callable);
            if (!isTheFirstOfItsName && namesAlreadyRefused.insert(name).second) {
                refuseTheNameThatLeadsToTwoRules(name, firstOfItsName->second);
            }
        }
    }

    // A rule comes first among the rules that it may call.
    void refuseTheNameThatLeadsToTwoRules(std::string_view name, RuleIndex firstRuleOfThatName)
    {
        const RuleSyntax& written = writtenRuleInTranslation();
        const bool isItsOwnName = firstRuleOfThatName == currentRule.kernelRule;
        const std::string whatItIsGiven = isItsOwnName ? "a rule that bears its own name" : std::format("two rules named {}", name);
        refuse(written.nameSpan, std::format("{} is given {}: <{}> could be either", nameInAMessage(written, "rule "), whatItIsGiven, name));
    }

    // A variable that only helps a condition, such as the quotient of a remainder, counts the turns of the empty word.
    ExpressionIndex bodyFollowedByTheRepetitionsOfTheEmptyWord(ExpressionIndex writtenBody)
    {
        if (currentRule.repetitionsOfTheEmptyWord.empty()) {
            return writtenBody;
        }
        std::vector<ExpressionIndex> parts{writtenBody};
        parts.insert(parts.end(), currentRule.repetitionsOfTheEmptyWord.begin(), currentRule.repetitionsOfTheEmptyWord.end());
        return kernel.add(Concatenation{std::move(parts)});
    }

    ConditionIndex conditionJoinedToTheGeneratedOnes(std::optional<ConditionIndex> writtenCondition)
    {
        std::vector<ConditionIndex> requirements;
        if (writtenCondition) {
            requirements.push_back(*writtenCondition);
        }
        requirements.insert(requirements.end(), currentRule.generatedConditions.begin(), currentRule.generatedConditions.end());
        return requirements.size() == 1 ? requirements.front() : kernel.add(Conjunction{std::move(requirements)});
    }

    // A condition holds for the whole rule, whatever the path: its variables need a value on every path. A computed
    // count is such a condition, on the generated variable that counts its turns.
    void refuseConditionsOnUnboundVariables()
    {
        const KernelRule& rule = kernel.rules[currentRule.kernelRule];
        const std::vector<bool> isBoundOnEveryPath = variablesBoundOnEveryPath(kernel, rule, rule.body);
        refuseComputedCountsOffSomePath(isBoundOnEveryPath);
        refuseVariablesWithoutValueOnSomePath(rule, isBoundOnEveryPath);
    }

    void refuseComputedCountsOffSomePath(const std::vector<bool>& isBoundOnEveryPath)
    {
        for (const ComputedCount& computedCount : currentRule.computedCounts) {
            if (!isBoundOnEveryPath[computedCount.turns]) {
                refuse(computedCount.span, "a computed count is a condition on the whole rule, and some path of the rule does not go through this repetition. "
                                           "Give the branch that holds it its own rule");
            }
        }
    }

    // Once per variable, where a condition mentions it first.
    void refuseVariablesWithoutValueOnSomePath(const KernelRule& rule, const std::vector<bool>& isBoundOnEveryPath)
    {
        std::vector<bool> isAlreadyRefused(rule.variableNames.size(), false);
        for (const VariableMention& mention : currentRule.mentionsInConditions) {
            if (isBoundOnEveryPath[mention.variable] || isAlreadyRefused[mention.variable]) {
                continue;
            }
            isAlreadyRefused[mention.variable] = true;
            const std::string& name = rule.variableNames[mention.variable];
            if (currentRule.variableCountsSomeRepetition[mention.variable]) {
                refuse(mention.span, std::format("variable {0} has no value on some path: a branch of this rule goes through no repetition {{{0}}}. "
                                                 "Give the branch that uses {0} its own rule",
                                         name));
            } else {
                refuse(mention.span, std::format("variable {0} counts nothing: no repetition of this rule is written {{{0}}}, and the variables of another rule are not seen "
                                                 "from here. A variable that only helps a condition is declared by (){{{0}}}",
                                         name));
            }
        }
    }

    // ─── Variables ───────────────────────────────────────────────────────────

    // The variable of that name, which is a new one when the rule has none yet.
    VariableIndex variableNamed(const std::string& name)
    {
        const auto [known, isNew] = currentRule.variableOfName.try_emplace(name, static_cast<VariableIndex>(currentRule.variableNames.size()));
        if (isNew) {
            currentRule.variableNames.push_back(name);
            currentRule.variableCountsSomeRepetition.push_back(false);
        }
        return known->second;
    }

    // A name that no rule can write tells it apart from the variables of the rule.
    VariableIndex addGeneratedVariable()
    {
        return variableNamed(std::format("#{}", ++currentRule.generatedVariableCount));
    }

    VariableIndex addVariableBoundToTheEmptyWord()
    {
        const VariableIndex variable = addGeneratedVariable();
        currentRule.variableCountsSomeRepetition[variable] = true;
        currentRule.repetitionsOfTheEmptyWord.push_back(kernel.add(BoundRepetition{emptyWord(), variable}));
        return variable;
    }

    // ─── Expressions ─────────────────────────────────────────────────────────

    ExpressionIndex emptyWord()
    {
        return kernel.add(Concatenation{});
    }

    TranslatedExpression translateExpression(SyntaxIndex node)
    {
        const SourceSpan span = spanOf(node);
        return std::visit(
            Overloaded{
                [&](const LiteralCharacterSyntax& literal) { return TranslatedExpression::closed(kernel.add(OneCharacter{CharacterSet::ofCharacter(literal.character)})); },
                [&](const EmptyWordSyntax&) { return TranslatedExpression::closed(emptyWord()); },
                [&](const CharacterSetSyntax& characterSet) { return TranslatedExpression::closed(kernel.add(OneCharacter{characterSet.characters})); },
                [&](const RuleCallSyntax& call) { return translateRuleCall(call, span); },
                [&](const SequenceSyntax& sequence) { return translateSequence(sequence); },
                [&](const ChoiceSyntax& choice) { return translateChoice(choice); },
                [&](const StarSyntax& star) { return translateUnboundedLoop(star.body, 0); },
                [&](const PlusSyntax& plus) { return translateUnboundedLoop(plus.body, 1); },
                [&](const OptionalSyntax& optional) { return translateOptional(optional); },
                [&](const CountedRepetitionSyntax& repetition) { return translateCountedRepetition(repetition, span); },
                [](const auto&) -> TranslatedExpression { throw std::logic_error("Algex: a count or a condition stands where an expression is expected"); },
            },
            syntax.nodes[node].content);
    }

    TranslatedExpression translateRuleCall(const RuleCallSyntax& call, SourceSpan span)
    {
        const auto called = currentRule.callableRuleOfName.find(call.ruleName);
        if (called == currentRule.callableRuleOfName.end()) {
            refuse(span, std::format("rule {} is not defined: {}", call.ruleName, whyNoRuleBearsThatName()));
            return TranslatedExpression::closed(emptyWord());
        }
        return TranslatedExpression::closed(kernel.add(RuleCall{called->second}));
    }

    [[nodiscard]] std::string whyNoRuleBearsThatName() const
    {
        const RuleSyntax& written = writtenRuleInTranslation();
        if (written.canBeGivenRules) {
            return std::format("{} was not given a rule of that name", nameInAMessage(written));
        }
        if (written.name.empty()) {
            return "a rule without a name calls no rule. To call rules, make it a Rules and give them to it";
        }
        return "a Rule calls no rule but itself. To call another rule, make it a Rules and give it that rule";
    }

    struct TranslatedExpressions {
        std::vector<ExpressionIndex> expressions;
        TranslatedExpression whatTheyHold;
    };

    TranslatedExpressions translateEach(const std::vector<SyntaxIndex>& nodes)
    {
        TranslatedExpressions translated;
        for (const SyntaxIndex node : nodes) {
            const TranslatedExpression one = translateExpression(node);
            translated.expressions.push_back(one.expression);
            translated.whatTheyHold.holdAlso(one);
        }
        return translated;
    }

    TranslatedExpression translateSequence(const SequenceSyntax& sequence)
    {
        TranslatedExpressions items = translateEach(sequence.items);
        return items.whatTheyHold.wrappedIn(kernel.add(Concatenation{std::move(items.expressions)}));
    }

    TranslatedExpression translateChoice(const ChoiceSyntax& choice)
    {
        TranslatedExpressions branches = translateEach(choice.branches);
        return branches.whatTheyHold.wrappedIn(kernel.add(Alternative{std::move(branches.expressions)}));
    }

    TranslatedExpression translateOptional(const OptionalSyntax& optional)
    {
        const TranslatedExpression body = translateExpression(optional.body);
        return body.wrappedIn(kernel.add(Alternative{{body.expression, emptyWord()}}));
    }

    // The mistake is reported where the repetition counted by a variable stands, and what is returned counts as closed:
    // the loops around this one do not report it again. Which paths bind which variables is no longer told for this rule.
    TranslatedExpression refusedInsideALoop(const TranslatedExpression& openBody)
    {
        refuse(*openBody.firstRepetitionCountedByVariable, std::string(loopRefusal));
        currentRule.holdsARefusedLoop = true;
        return TranslatedExpression::closed(openBody.expression);
    }

    TranslatedExpression translateUnboundedLoop(SyntaxIndex bodyNode, Integer leastCount)
    {
        const TranslatedExpression body = translateExpression(bodyNode);
        if (!body.isClosed()) {
            return refusedInsideALoop(body);
        }
        return TranslatedExpression::closed(callToGeneratedLoop(body.expression, leastCount, std::nullopt));
    }

    // A rule of its own:  R = body{#1} where leastCount <= #1 and #1 <= mostCount
    ExpressionIndex callToGeneratedLoop(ExpressionIndex closedBody, Integer leastCount, std::optional<Integer> mostCount)
    {
        constexpr VariableIndex turns = 0;
        const RuleIndex rule = addGeneratedRule();
        std::vector<ConditionIndex> bounds;
        if (leastCount > 0) {
            bounds.push_back(kernel.add(AtMostZero{LinearExpression{leastCount, {{turns, -1}}}}));
        }
        if (mostCount) {
            bounds.push_back(kernel.add(AtMostZero{LinearExpression{-*mostCount, {{turns, 1}}}}));
        }
        const ExpressionIndex body = kernel.add(BoundRepetition{closedBody, turns});
        const ConditionIndex condition = bounds.size() == 1 ? bounds.front() : kernel.add(Conjunction{std::move(bounds)});
        KernelRule& generated = kernel.rules[rule];
        generated.variableNames = {"#1"};
        generated.body = body;
        generated.condition = condition;
        return kernel.add(RuleCall{rule});
    }

    TranslatedExpression repetitionCountedBy(VariableIndex countVariable, const TranslatedExpression& body, SourceSpan span)
    {
        if (!body.isClosed()) {
            return refusedInsideALoop(body);
        }
        currentRule.variableCountsSomeRepetition[countVariable] = true;
        return TranslatedExpression::openAt(span, kernel.add(BoundRepetition{body.expression, countVariable}));
    }

    TranslatedExpression translateCountedRepetition(const CountedRepetitionSyntax& repetition, SourceSpan span)
    {
        const TranslatedExpression body = translateExpression(repetition.body);
        if (const VariableSyntax* countVariable = variableThatIsTheWholeCount(repetition)) {
            return repetitionCountedBy(variableNamed(countVariable->name), body, span);
        }
        const std::optional<CountBounds> bounds = translateBounds(repetition);
        if (!bounds) {
            return body;
        }
        if (!bounds->areConstant()) {
            return translateComputedRepetition(body, *bounds, span);
        }
        const Integer leastCount = bounds->least ? bounds->least->constant : 0;
        const std::optional<Integer> mostCount = bounds->most ? std::optional(bounds->most->constant) : std::nullopt;
        return translateConstantRepetition(body, leastCount, mostCount, span);
    }

    // The variable of body{n}: a count that is one variable and nothing else.
    [[nodiscard]] const VariableSyntax* variableThatIsTheWholeCount(const CountedRepetitionSyntax& repetition) const
    {
        return repetition.isExactCount ? std::get_if<VariableSyntax>(&syntax.nodes[*repetition.leastCount].content) : nullptr;
    }

    // Nothing when one of the counts is refused; both are read, so that each one says its own mistakes.
    std::optional<CountBounds> translateBounds(const CountedRepetitionSyntax& repetition)
    {
        CountBounds bounds;
        bool someCountIsRefused = false;
        if (repetition.leastCount) {
            bounds.least = translateTerm(*repetition.leastCount);
            someCountIsRefused = !bounds.least;
        }
        if (repetition.isExactCount) {
            bounds.most = bounds.least;
        } else if (repetition.mostCount) {
            bounds.most = translateTerm(*repetition.mostCount);
            someCountIsRefused = someCountIsRefused || !bounds.most;
        }
        return someCountIsRefused ? std::nullopt : std::optional(std::move(bounds));
    }

    // body{n+1} becomes body{#1} with the condition #1 == n + 1: a generated variable counts the turns.
    TranslatedExpression translateComputedRepetition(const TranslatedExpression& body, const CountBounds& bounds, SourceSpan span)
    {
        const VariableIndex turns = addGeneratedVariable();
        const LinearExpression turnCount = LinearExpression::ofVariable(turns);
        const bool boundsAreInRange = (!bounds.least || addGeneratedBound(differenceOf(*bounds.least, turnCount)))
            && (!bounds.most || addGeneratedBound(differenceOf(turnCount, *bounds.most)));
        if (!boundsAreInRange) {
            refuse(span, std::string(rangeRefusal));
        }
        currentRule.computedCounts.push_back({turns, span});
        return repetitionCountedBy(turns, body, span);
    }

    bool addGeneratedBound(std::optional<LinearExpression> mustBeAtMostZero)
    {
        if (!mustBeAtMostZero) {
            return false;
        }
        currentRule.generatedConditions.push_back(kernel.add(AtMostZero{std::move(*mustBeAtMostZero)}));
        return true;
    }

    TranslatedExpression translateConstantRepetition(const TranslatedExpression& body, Integer leastCount, std::optional<Integer> mostCount, SourceSpan span)
    {
        if (leastCount < 0 || (mostCount && *mostCount < 0)) {
            refuse(span, "a count cannot be negative");
            return body;
        }
        if (mostCount && *mostCount < leastCount) {
            refuse(span, std::format("the largest count, {}, is below the smallest, {}", *mostCount, leastCount));
            return body;
        }
        if (body.isClosed()) {
            return TranslatedExpression::closed(callToGeneratedLoop(body.expression, leastCount, mostCount));
        }
        if (!mostCount) {
            return refusedInsideALoop(body);
        }
        return copiesOfOpenBody(body, leastCount, *mostCount, span);
    }

    // An open body cannot loop, so its repetition is written out: body{2,4} becomes body body (body|()) (body|()).
    TranslatedExpression copiesOfOpenBody(const TranslatedExpression& body, Integer leastCount, Integer mostCount, SourceSpan span)
    {
        if (mostCount == 0) {
            return TranslatedExpression::closed(emptyWord());
        }
        if (body.copyLimitIsAlreadyRefused) {
            return body;
        }
        if (static_cast<std::uint64_t>(mostCount) > maximumCopiesOfOneRepetition / body.copiesWrittenOut) {
            return refusedForItsCopies(body, mostCount, span);
        }
        std::vector<ExpressionIndex> copies(static_cast<std::size_t>(leastCount), body.expression);
        if (mostCount > leastCount) {
            const ExpressionIndex optionalCopy = kernel.add(Alternative{{body.expression, emptyWord()}});
            copies.insert(copies.end(), static_cast<std::size_t>(mostCount - leastCount), optionalCopy);
        }
        TranslatedExpression everyCopy = body.wrappedIn(copies.size() == 1 ? copies.front() : kernel.add(Concatenation{std::move(copies)}));
        everyCopy.copiesWrittenOut = static_cast<std::size_t>(mostCount) * body.copiesWrittenOut;
        return everyCopy;
    }

    // The body is returned without its copies, and marked: the repetitions around this one neither copy it nor report it again.
    TranslatedExpression refusedForItsCopies(const TranslatedExpression& body, Integer mostCount, SourceSpan span)
    {
        constexpr std::string_view reason = "because it holds a repetition counted by a variable";
        if (body.copiesWrittenOut == 1) {
            refuse(span, std::format("this repetition is written out as {} copies of its body, {}; the limit is {}", mostCount, reason, maximumCopiesOfOneRepetition));
        } else {
            refuse(span, std::format("this repetition is written out as {} copies of a body that is already {} copies, {}; the limit is {} copies in all", mostCount,
                             body.copiesWrittenOut, reason, maximumCopiesOfOneRepetition));
        }
        TranslatedExpression refused = body;
        refused.copyLimitIsAlreadyRefused = true;
        return refused;
    }

    // ─── Counts ──────────────────────────────────────────────────────────────

    std::optional<LinearExpression> inRange(std::optional<LinearExpression> result, SourceSpan span)
    {
        if (!result) {
            refuse(span, std::string(rangeRefusal));
        }
        return result;
    }

    std::optional<LinearExpression> translateTerm(SyntaxIndex node)
    {
        const SourceSpan span = spanOf(node);
        return std::visit(
            Overloaded{
                [](const IntegerSyntax& integer) -> std::optional<LinearExpression> { return LinearExpression::ofConstant(integer.value); },
                [&](const VariableSyntax& variable) -> std::optional<LinearExpression> {
                    const VariableIndex index = variableNamed(variable.name);
                    currentRule.mentionsInConditions.push_back({index, span});
                    return LinearExpression::ofVariable(index);
                },
                [&](const OppositeSyntax& opposite) -> std::optional<LinearExpression> {
                    const std::optional<LinearExpression> operand = translateTerm(opposite.operand);
                    return operand ? inRange(productOf(*operand, -1), span) : std::nullopt;
                },
                [&](const ArithmeticSyntax& arithmetic) { return translateArithmetic(arithmetic, span); },
                [](const auto&) -> std::optional<LinearExpression> { throw std::logic_error("Algex: an expression or a condition stands where a count is expected"); },
            },
            syntax.nodes[node].content);
    }

    std::optional<LinearExpression> translateArithmetic(const ArithmeticSyntax& arithmetic, SourceSpan span)
    {
        const std::optional<LinearExpression> left = translateTerm(arithmetic.left);
        const std::optional<LinearExpression> right = translateTerm(arithmetic.right);
        if (!left || !right) {
            return std::nullopt;
        }
        switch (arithmetic.operation) {
        case ArithmeticOperation::Sum: return inRange(sumOf(*left, *right), span);
        case ArithmeticOperation::Difference: return inRange(differenceOf(*left, *right), span);
        case ArithmeticOperation::Product: return translateProduct(*left, *right, span);
        case ArithmeticOperation::Remainder: return translateRemainder(*left, *right, spanOf(arithmetic.right), span);
        }
        std::unreachable();
    }

    std::optional<LinearExpression> translateProduct(const LinearExpression& left, const LinearExpression& right, SourceSpan span)
    {
        if (left.isConstant()) {
            return inRange(productOf(right, left.constant), span);
        }
        if (right.isConstant()) {
            return inRange(productOf(left, right.constant), span);
        }
        refuse(span, "conditions are linear: one side of `*` must be a constant");
        return std::nullopt;
    }

    std::optional<LinearExpression> translateRemainder(const LinearExpression& dividend, const LinearExpression& divisor, SourceSpan divisorSpan, SourceSpan span)
    {
        if (!divisor.isConstant() || divisor.constant <= 0) {
            refuse(divisorSpan, "the right side of `%` must be a positive integer constant");
            return std::nullopt;
        }
        if (dividend.isConstant()) {
            return LinearExpression::ofConstant(flooredRemainder(dividend.constant, divisor.constant));
        }
        return remainderAsAVariable(dividend, divisor.constant, span);
    }

    // dividend % divisor becomes a variable r with  dividend == divisor × quotient + r  and  0 <= r < divisor.
    // The quotient is a variable too, or the difference of two when the dividend can be negative.
    std::optional<LinearExpression> remainderAsAVariable(const LinearExpression& dividend, Integer divisor, SourceSpan span)
    {
        Remainder definition{.variable = addVariableBoundToTheEmptyWord(), .dividend = dividend, .divisor = divisor, .quotient = {addVariableBoundToTheEmptyWord()}};
        const LinearExpression remainder = LinearExpression::ofVariable(definition.variable);
        std::optional<LinearExpression> quotient = LinearExpression::ofVariable(definition.quotient.front());
        if (canBeNegative(dividend)) {
            definition.quotient.push_back(addVariableBoundToTheEmptyWord());
            quotient = differenceOf(*quotient, LinearExpression::ofVariable(definition.quotient.back()));
        }
        const std::optional<LinearExpression> divisorTimesQuotient = productOf(*quotient, divisor);
        const std::optional<LinearExpression> withoutQuotient = divisorTimesQuotient ? differenceOf(dividend, *divisorTimesQuotient) : std::nullopt;
        const std::optional<LinearExpression> mustBeZero = withoutQuotient ? differenceOf(*withoutQuotient, remainder) : std::nullopt;
        const std::optional<LinearExpression> oppositeMustBeZero = mustBeZero ? productOf(*mustBeZero, -1) : std::nullopt;
        if (!oppositeMustBeZero) {
            refuse(span, std::string(rangeRefusal));
            return std::nullopt;
        }
        addGeneratedBound(mustBeZero);
        addGeneratedBound(oppositeMustBeZero);
        addGeneratedBound(differenceOf(remainder, LinearExpression::ofConstant(divisor - 1)));
        currentRule.remainders.push_back(std::move(definition));
        return remainder;
    }

    // ─── Conditions ──────────────────────────────────────────────────────────

    ConditionIndex translateCondition(SyntaxIndex node)
    {
        const SourceSpan span = spanOf(node);
        return std::visit(
            Overloaded{
                [&](const ComparisonSyntax& comparison) { return translateComparison(comparison, span); },
                [&](const AllOfSyntax& allOf) { return kernel.add(Conjunction{translateEachCondition(allOf.operands)}); },
                [&](const AnyOfSyntax& anyOf) { return kernel.add(Disjunction{translateEachCondition(anyOf.operands)}); },
                [&](const NotSyntax& negation) { return kernel.add(Negation{translateCondition(negation.operand)}); },
                [](const auto&) -> ConditionIndex { throw std::logic_error("Algex: an expression or a count stands where a condition is expected"); },
            },
            syntax.nodes[node].content);
    }

    std::vector<ConditionIndex> translateEachCondition(const std::vector<SyntaxIndex>& nodes)
    {
        std::vector<ConditionIndex> conditions;
        conditions.reserve(nodes.size());
        for (const SyntaxIndex node : nodes) {
            conditions.push_back(translateCondition(node));
        }
        return conditions;
    }

    ConditionIndex translateComparison(const ComparisonSyntax& comparison, SourceSpan span)
    {
        std::vector<std::optional<LinearExpression>> terms;
        terms.reserve(comparison.terms.size());
        for (const SyntaxIndex term : comparison.terms) {
            terms.push_back(translateTerm(term));
        }
        std::vector<ConditionIndex> links;
        for (std::size_t link = 0; link < comparison.comparators.size(); ++link) {
            if (!terms[link] || !terms[link + 1]) {
                continue;
            }
            if (const std::optional<ConditionIndex> condition = comparisonBetween(*terms[link], comparison.comparators[link], *terms[link + 1])) {
                links.push_back(*condition);
            } else {
                refuse(span, std::string(rangeRefusal));
            }
        }
        return links.size() == 1 ? links.front() : kernel.add(Conjunction{std::move(links)});
    }

    // difference + slack <= 0
    std::optional<ConditionIndex> atMostZero(const std::optional<LinearExpression>& difference, Integer slack)
    {
        const std::optional<LinearExpression> withSlack = difference ? sumOf(*difference, LinearExpression::ofConstant(slack)) : std::nullopt;
        return withSlack ? std::optional(kernel.add(AtMostZero{*withSlack})) : std::nullopt;
    }

    // The two conditions under one connective; nothing when one of them left the range of integers.
    template <class Connection>
    std::optional<ConditionIndex> joinedBy(std::optional<ConditionIndex> first, std::optional<ConditionIndex> second)
    {
        return first && second ? std::optional(kernel.add(Connection{{*first, *second}})) : std::nullopt;
    }

    std::optional<ConditionIndex> comparisonBetween(const LinearExpression& left, Comparator comparator, const LinearExpression& right)
    {
        const std::optional<LinearExpression> leftMinusRight = differenceOf(left, right);
        const std::optional<LinearExpression> rightMinusLeft = differenceOf(right, left);
        switch (comparator) {
        case Comparator::LessOrEqual: return atMostZero(leftMinusRight, 0);
        case Comparator::Less: return atMostZero(leftMinusRight, 1);
        case Comparator::GreaterOrEqual: return atMostZero(rightMinusLeft, 0);
        case Comparator::Greater: return atMostZero(rightMinusLeft, 1);
        case Comparator::Equal: return joinedBy<Conjunction>(atMostZero(leftMinusRight, 0), atMostZero(rightMinusLeft, 0));
        case Comparator::NotEqual: return joinedBy<Disjunction>(atMostZero(leftMinusRight, 1), atMostZero(rightMinusLeft, 1));
        }
        std::unreachable();
    }

    const PatternSyntax& syntax;
    KernelPattern kernel;
    std::vector<Diagnostic> refusals;
    std::vector<bool> writtenRuleHoldsAComputedCount;
    RuleInTranslation currentRule;
};

}

std::expected<TranslatedPattern, std::vector<Diagnostic>> translateToKernel(const PatternSyntax& syntax)
{
    return Translator(syntax).translate();
}

}
