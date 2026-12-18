#include "Algex/KernelTranslator.hpp"

#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

namespace {

constexpr std::string_view loopRefusal = "a repetition counted by a variable cannot be inside a loop: every turn would need its own value. "
                                         "Give the loop body its own rule, or its own scope with ( … where … )";

constexpr std::string_view rangeRefusal = "this number leaves the range of 64-bit integers";

struct VariableMention {
    VariableIndex variable = 0;
    SourceSpan span;
};

// A repetition whose count is computed, as in 'b'{n+1}: the generated variable that counts its turns.
struct ComputedCount {
    VariableIndex turns = 0;
    SourceSpan span;
};

// What is known of a rule while its body and its condition are being translated.
struct Scope {
    RuleIndex rule = 0;
    const Scope* enclosingScope = nullptr;
    std::vector<std::string> variableNames;
    std::vector<SourceSpan> firstMentionOfVariable;
    std::vector<bool> variableIsGenerated;
    std::vector<bool> variableCountsSomeRepetition;
    std::vector<VariableMention> mentionsInConditions;
    std::vector<ComputedCount> computedCounts;
    std::vector<ConditionIndex> generatedConditions;
    std::vector<ExpressionIndex> repetitionsOfTheEmptyWord;
    std::vector<std::unique_ptr<Scope>> innerScopes;
    bool holdsARefusedLoop = false;
};

struct TranslatedExpression {
    ExpressionIndex expression = 0;
    std::optional<SourceSpan> firstRepetitionCountedByVariable;
    // How many times the expression holds its most copied part, once its constant repetitions are written out.
    std::size_t copiesWrittenOut = 1;
    bool copyLimitIsAlreadyRefused = false;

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

constexpr Integer flooredRemainder(Integer dividend, Integer positiveDivisor)
{
    const Integer remainder = dividend % positiveDivisor;
    return remainder < 0 ? remainder + positiveDivisor : remainder;
}

bool canBeNegative(const LinearExpression& expression)
{
    return expression.constant < 0 || std::ranges::any_of(expression.scaledVariables, [](const ScaledVariable& scaledVariable) { return scaledVariable.coefficient < 0; });
}

class Translator {
public:
    explicit Translator(const PatternSyntax& patternSyntax)
        : syntax(patternSyntax)
    {
    }

    std::expected<KernelPattern, std::vector<Diagnostic>> translate()
    {
        const std::vector<std::optional<RuleIndex>> kernelRuleOfEachDefinition = declareNamedRules();
        for (std::size_t definition = 0; definition < syntax.rules.size(); ++definition) {
            if (kernelRuleOfEachDefinition[definition]) {
                translateNamedRule(syntax.rules[definition], *kernelRuleOfEachDefinition[definition]);
            }
        }
        if (!diagnostics.empty()) {
            std::ranges::stable_sort(diagnostics, {}, [](const Diagnostic& diagnostic) { return diagnostic.span.begin; });
            return std::unexpected(std::move(diagnostics));
        }
        if (const std::vector<std::string> violations = wellFormednessViolations(kernel); !violations.empty()) {
            throw std::logic_error("Algex: the translation produced an ill-formed kernel: " + violations.front());
        }
        return std::move(kernel);
    }

private:
    void refuse(SourceSpan span, std::string message)
    {
        diagnostics.push_back({span, std::move(message)});
    }

    [[nodiscard]] SourceSpan spanOf(SyntaxIndex node) const { return syntax.nodes[node].span; }

    // ─── Rules and scopes ────────────────────────────────────────────────────

    std::vector<std::optional<RuleIndex>> declareNamedRules()
    {
        std::vector<std::optional<RuleIndex>> kernelRuleOfEachDefinition;
        for (const RuleSyntax& definition : syntax.rules) {
            if (kernelRuleOfName.contains(definition.name)) {
                refuse(definition.nameSpan, std::format("rule {} is defined twice", definition.name));
                kernelRuleOfEachDefinition.push_back(std::nullopt);
                continue;
            }
            const RuleIndex rule = static_cast<RuleIndex>(kernel.rules.size());
            kernel.rules.push_back(KernelRule{definition.name, false, 0, 0, {}});
            kernelRuleOfName.emplace(definition.name, rule);
            kernelRuleOfEachDefinition.push_back(rule);
        }
        return kernelRuleOfEachDefinition;
    }

    RuleIndex addGeneratedRule()
    {
        kernel.rules.push_back(KernelRule{std::format("{}#{}", nameOfTheNamedRule, ++generatedRuleCountOfTheNamedRule), true, 0, 0, {}});
        return static_cast<RuleIndex>(kernel.rules.size() - 1);
    }

    void translateNamedRule(const RuleSyntax& definition, RuleIndex rule)
    {
        nameOfTheNamedRule = definition.name;
        generatedRuleCountOfTheNamedRule = 0;
        Scope scope;
        scope.rule = rule;
        const TranslatedExpression body = translateExpression(definition.body, scope);
        const std::optional<ConditionIndex> condition = definition.condition ? std::optional(translateCondition(*definition.condition, scope)) : std::nullopt;
        finishRule(scope, body.expression, condition);
        refuseVariablesSharedWithAnEnclosingScope(scope);
    }

    void finishRule(Scope& scope, ExpressionIndex body, std::optional<ConditionIndex> writtenCondition)
    {
        ExpressionIndex completeBody = body;
        if (!scope.repetitionsOfTheEmptyWord.empty()) {
            std::vector<ExpressionIndex> parts{body};
            parts.insert(parts.end(), scope.repetitionsOfTheEmptyWord.begin(), scope.repetitionsOfTheEmptyWord.end());
            completeBody = kernel.add(Concatenation{std::move(parts)});
        }

        std::vector<ConditionIndex> requirements;
        if (writtenCondition) {
            requirements.push_back(*writtenCondition);
        }
        requirements.insert(requirements.end(), scope.generatedConditions.begin(), scope.generatedConditions.end());
        const ConditionIndex completeCondition = requirements.size() == 1 ? requirements.front() : kernel.add(Conjunction{std::move(requirements)});

        KernelRule& rule = kernel.rules[scope.rule];
        rule.body = completeBody;
        rule.condition = completeCondition;
        rule.variableNames = scope.variableNames;
        if (!scope.holdsARefusedLoop) {
            refuseConditionsOnUnboundVariables(scope);
        }
    }

    // A condition holds for the whole rule, whatever the path: its variables need a value on every path. A computed
    // count is such a condition, on the generated variable that counts its turns.
    void refuseConditionsOnUnboundVariables(const Scope& scope)
    {
        const KernelRule& rule = kernel.rules[scope.rule];
        const std::vector<bool> isBoundOnEveryPath = variablesBoundOnEveryPath(kernel, rule, rule.body);
        for (const ComputedCount& computedCount : scope.computedCounts) {
            if (!isBoundOnEveryPath[computedCount.turns]) {
                refuse(computedCount.span, "a computed count is a condition on the whole rule, and some path of the rule does not go through this repetition. "
                                           "Give the branch that holds it its own rule");
            }
        }
        std::vector<bool> isAlreadyRefused(scope.variableNames.size(), false);
        for (const VariableMention& mention : scope.mentionsInConditions) {
            if (isBoundOnEveryPath[mention.variable] || isAlreadyRefused[mention.variable]) {
                continue;
            }
            isAlreadyRefused[mention.variable] = true;
            const std::string& name = scope.variableNames[mention.variable];
            if (scope.variableCountsSomeRepetition[mention.variable]) {
                refuse(mention.span, std::format("variable {0} has no value on some path: a branch of this rule goes through no repetition {{{0}}}. "
                                                 "Give the branch that uses {0} its own rule, or its own scope with ( … where … )",
                                         name));
            } else {
                refuse(mention.span, std::format("variable {0} counts nothing: no repetition of this rule is written {{{0}}}. A variable that only helps a condition is "
                                                 "declared by ''{{{0}}}",
                                         name));
            }
        }
    }

    void refuseVariablesSharedWithAnEnclosingScope(const Scope& scope)
    {
        const auto isWrittenInAnEnclosingScope = [](const Scope& inner, const std::string& name) {
            for (const Scope* enclosing = inner.enclosingScope; enclosing != nullptr; enclosing = enclosing->enclosingScope) {
                for (std::size_t variable = 0; variable < enclosing->variableNames.size(); ++variable) {
                    if (!enclosing->variableIsGenerated[variable] && enclosing->variableNames[variable] == name) {
                        return true;
                    }
                }
            }
            return false;
        };
        for (const std::unique_ptr<Scope>& inner : scope.innerScopes) {
            for (std::size_t variable = 0; variable < inner->variableNames.size(); ++variable) {
                if (!inner->variableIsGenerated[variable] && isWrittenInAnEnclosingScope(*inner, inner->variableNames[variable])) {
                    refuse(inner->firstMentionOfVariable[variable],
                        std::format("variable {} already belongs to the enclosing rule. A parenthesized scope has its own variables: give this one another name",
                            inner->variableNames[variable]));
                }
            }
            refuseVariablesSharedWithAnEnclosingScope(*inner);
        }
    }

    // ─── Variables ───────────────────────────────────────────────────────────

    VariableIndex addVariable(Scope& scope, std::string name, SourceSpan firstMention, bool isGenerated)
    {
        scope.variableNames.push_back(std::move(name));
        scope.firstMentionOfVariable.push_back(firstMention);
        scope.variableIsGenerated.push_back(isGenerated);
        scope.variableCountsSomeRepetition.push_back(false);
        return static_cast<VariableIndex>(scope.variableNames.size() - 1);
    }

    VariableIndex variableNamed(Scope& scope, const std::string& name, SourceSpan mention)
    {
        const auto found = std::ranges::find(scope.variableNames, name);
        if (found != scope.variableNames.end()) {
            return static_cast<VariableIndex>(found - scope.variableNames.begin());
        }
        return addVariable(scope, name, mention, false);
    }

    VariableIndex addGeneratedVariable(Scope& scope, SourceSpan origin)
    {
        const std::size_t generatedCount = static_cast<std::size_t>(std::ranges::count(scope.variableIsGenerated, true));
        return addVariable(scope, std::format("#{}", generatedCount + 1), origin, true);
    }

    VariableIndex addVariableBoundToTheEmptyWord(Scope& scope, SourceSpan origin)
    {
        const VariableIndex variable = addGeneratedVariable(scope, origin);
        scope.variableCountsSomeRepetition[variable] = true;
        scope.repetitionsOfTheEmptyWord.push_back(kernel.add(BoundRepetition{emptyWord(), variable}));
        return variable;
    }

    // ─── Expressions ─────────────────────────────────────────────────────────

    ExpressionIndex emptyWord()
    {
        return kernel.add(Concatenation{});
    }

    ExpressionIndex expressionMatching(const std::u32string& text)
    {
        std::vector<ExpressionIndex> characters;
        characters.reserve(text.size());
        for (const char32_t character : text) {
            characters.push_back(kernel.add(OneCharacter{CharacterSet::ofCharacter(character)}));
        }
        return characters.size() == 1 ? characters.front() : kernel.add(Concatenation{std::move(characters)});
    }

    TranslatedExpression translateExpression(SyntaxIndex node, Scope& scope)
    {
        const SourceSpan span = spanOf(node);
        return std::visit(
            Overloaded{
                [&](const QuotedTextSyntax& quotedText) { return TranslatedExpression{expressionMatching(quotedText.characters), std::nullopt}; },
                [&](const CharacterSetSyntax& characterSet) { return TranslatedExpression{kernel.add(OneCharacter{characterSet.characters}), std::nullopt}; },
                [&](const RuleCallSyntax& call) { return translateRuleCall(call, span); },
                [&](const SequenceSyntax& sequence) { return translateSequence(sequence, scope); },
                [&](const ChoiceSyntax& choice) { return translateChoice(choice, scope); },
                [&](const StarSyntax& star) { return translateUnboundedLoop(star.body, 0, scope); },
                [&](const PlusSyntax& plus) { return translateUnboundedLoop(plus.body, 1, scope); },
                [&](const OptionalSyntax& optional) { return translateOptional(optional, scope); },
                [&](const CountedRepetitionSyntax& repetition) { return translateCountedRepetition(repetition, span, scope); },
                [&](const ScopeSyntax& innerScope) { return translateInnerScope(innerScope, scope); },
                [](const auto&) -> TranslatedExpression { throw std::logic_error("Algex: a count or a condition stands where an expression is expected"); },
            },
            syntax.nodes[node].content);
    }

    TranslatedExpression translateRuleCall(const RuleCallSyntax& call, SourceSpan span)
    {
        const auto found = kernelRuleOfName.find(call.ruleName);
        if (found == kernelRuleOfName.end()) {
            refuse(span, std::format("rule {} is not defined; a text to match goes between quotes", call.ruleName));
            return {emptyWord(), std::nullopt};
        }
        return {kernel.add(RuleCall{found->second}), std::nullopt};
    }

    struct TranslatedExpressions {
        std::vector<ExpressionIndex> expressions;
        TranslatedExpression whatTheyHold;
    };

    TranslatedExpressions translateEach(const std::vector<SyntaxIndex>& nodes, Scope& scope)
    {
        TranslatedExpressions translated;
        for (const SyntaxIndex node : nodes) {
            const TranslatedExpression one = translateExpression(node, scope);
            translated.expressions.push_back(one.expression);
            translated.whatTheyHold.holdAlso(one);
        }
        return translated;
    }

    TranslatedExpression translateSequence(const SequenceSyntax& sequence, Scope& scope)
    {
        TranslatedExpressions items = translateEach(sequence.items, scope);
        return items.whatTheyHold.wrappedIn(kernel.add(Concatenation{std::move(items.expressions)}));
    }

    TranslatedExpression translateChoice(const ChoiceSyntax& choice, Scope& scope)
    {
        TranslatedExpressions branches = translateEach(choice.branches, scope);
        return branches.whatTheyHold.wrappedIn(kernel.add(Alternative{std::move(branches.expressions)}));
    }

    TranslatedExpression translateOptional(const OptionalSyntax& optional, Scope& scope)
    {
        const TranslatedExpression body = translateExpression(optional.body, scope);
        return body.wrappedIn(kernel.add(Alternative{{body.expression, emptyWord()}}));
    }

    // The mistake is reported where the repetition counted by a variable stands, and what is returned counts as closed:
    // the loops around this one do not report it again. Which paths bind which variables is no longer told for this rule.
    TranslatedExpression refusedInsideALoop(const TranslatedExpression& openBody, Scope& scope)
    {
        refuse(*openBody.firstRepetitionCountedByVariable, std::string(loopRefusal));
        scope.holdsARefusedLoop = true;
        return {openBody.expression, std::nullopt};
    }

    TranslatedExpression translateUnboundedLoop(SyntaxIndex bodyNode, Integer leastCount, Scope& scope)
    {
        const TranslatedExpression body = translateExpression(bodyNode, scope);
        if (!body.isClosed()) {
            return refusedInsideALoop(body, scope);
        }
        return {callToGeneratedLoop(body.expression, leastCount, std::nullopt), std::nullopt};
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

    TranslatedExpression repetitionCountedBy(VariableIndex countVariable, const TranslatedExpression& body, SourceSpan span, Scope& scope)
    {
        if (!body.isClosed()) {
            return refusedInsideALoop(body, scope);
        }
        scope.variableCountsSomeRepetition[countVariable] = true;
        return {kernel.add(BoundRepetition{body.expression, countVariable}), span};
    }

    TranslatedExpression translateCountedRepetition(const CountedRepetitionSyntax& repetition, SourceSpan span, Scope& scope)
    {
        const TranslatedExpression body = translateExpression(repetition.body, scope);

        if (repetition.isExactCount) {
            if (const VariableSyntax* variable = std::get_if<VariableSyntax>(&syntax.nodes[*repetition.leastCount].content)) {
                return repetitionCountedBy(variableNamed(scope, variable->name, spanOf(*repetition.leastCount)), body, span, scope);
            }
        }

        std::optional<LinearExpression> leastCount;
        std::optional<LinearExpression> mostCount;
        bool someCountIsRefused = false;
        if (repetition.leastCount) {
            leastCount = translateTerm(*repetition.leastCount, scope);
            someCountIsRefused = !leastCount;
        }
        if (repetition.isExactCount) {
            mostCount = leastCount;
        } else if (repetition.mostCount) {
            mostCount = translateTerm(*repetition.mostCount, scope);
            someCountIsRefused = someCountIsRefused || !mostCount;
        }
        if (someCountIsRefused) {
            return body;
        }

        const bool everyCountIsConstant = (!leastCount || leastCount->isConstant()) && (!mostCount || mostCount->isConstant());
        if (everyCountIsConstant) {
            return translateConstantRepetition(body, leastCount ? leastCount->constant : 0, mostCount ? std::optional(mostCount->constant) : std::nullopt, span, scope);
        }

        const VariableIndex turns = addGeneratedVariable(scope, span);
        const bool boundsAreInRange = (!leastCount || addGeneratedBound(scope, differenceOf(*leastCount, LinearExpression::ofVariable(turns))))
            && (!mostCount || addGeneratedBound(scope, differenceOf(LinearExpression::ofVariable(turns), *mostCount)));
        if (!boundsAreInRange) {
            refuse(span, std::string(rangeRefusal));
        }
        scope.computedCounts.push_back({turns, span});
        return repetitionCountedBy(turns, body, span, scope);
    }

    bool addGeneratedBound(Scope& scope, std::optional<LinearExpression> mustBeAtMostZero)
    {
        if (!mustBeAtMostZero) {
            return false;
        }
        scope.generatedConditions.push_back(kernel.add(AtMostZero{std::move(*mustBeAtMostZero)}));
        return true;
    }

    TranslatedExpression translateConstantRepetition(const TranslatedExpression& body, Integer leastCount, std::optional<Integer> mostCount, SourceSpan span, Scope& scope)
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
            return {callToGeneratedLoop(body.expression, leastCount, mostCount), std::nullopt};
        }
        if (!mostCount) {
            return refusedInsideALoop(body, scope);
        }
        if (*mostCount == 0) {
            return {emptyWord(), std::nullopt};
        }
        if (body.copyLimitIsAlreadyRefused) {
            return body;
        }
        if (static_cast<std::uint64_t>(*mostCount) > maximumCopiesOfOneRepetition / body.copiesWrittenOut) {
            return refusedForItsCopies(body, *mostCount, span);
        }
        std::vector<ExpressionIndex> copies(static_cast<std::size_t>(leastCount), body.expression);
        if (*mostCount > leastCount) {
            const ExpressionIndex optionalCopy = kernel.add(Alternative{{body.expression, emptyWord()}});
            copies.insert(copies.end(), static_cast<std::size_t>(*mostCount - leastCount), optionalCopy);
        }
        TranslatedExpression everyCopy = body.wrappedIn(copies.size() == 1 ? copies.front() : kernel.add(Concatenation{std::move(copies)}));
        everyCopy.copiesWrittenOut = static_cast<std::size_t>(*mostCount) * body.copiesWrittenOut;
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

    TranslatedExpression translateInnerScope(const ScopeSyntax& innerSyntax, Scope& enclosingScope)
    {
        auto inner = std::make_unique<Scope>();
        inner->rule = addGeneratedRule();
        inner->enclosingScope = &enclosingScope;
        const TranslatedExpression body = translateExpression(innerSyntax.body, *inner);
        const ConditionIndex condition = translateCondition(innerSyntax.condition, *inner);
        finishRule(*inner, body.expression, condition);
        const RuleIndex rule = inner->rule;
        enclosingScope.innerScopes.push_back(std::move(inner));
        return {kernel.add(RuleCall{rule}), std::nullopt};
    }

    // ─── Counts ──────────────────────────────────────────────────────────────

    std::optional<LinearExpression> inRange(std::optional<LinearExpression> result, SourceSpan span)
    {
        if (!result) {
            refuse(span, std::string(rangeRefusal));
        }
        return result;
    }

    std::optional<LinearExpression> translateTerm(SyntaxIndex node, Scope& scope)
    {
        const SourceSpan span = spanOf(node);
        return std::visit(
            Overloaded{
                [](const IntegerSyntax& integer) -> std::optional<LinearExpression> { return LinearExpression::ofConstant(integer.value); },
                [&](const VariableSyntax& variable) -> std::optional<LinearExpression> {
                    const VariableIndex index = variableNamed(scope, variable.name, span);
                    scope.mentionsInConditions.push_back({index, span});
                    return LinearExpression::ofVariable(index);
                },
                [&](const OppositeSyntax& opposite) -> std::optional<LinearExpression> {
                    const std::optional<LinearExpression> operand = translateTerm(opposite.operand, scope);
                    return operand ? inRange(productOf(*operand, -1), span) : std::nullopt;
                },
                [&](const ArithmeticSyntax& arithmetic) { return translateArithmetic(arithmetic, span, scope); },
                [](const auto&) -> std::optional<LinearExpression> { throw std::logic_error("Algex: an expression or a condition stands where a count is expected"); },
            },
            syntax.nodes[node].content);
    }

    std::optional<LinearExpression> translateArithmetic(const ArithmeticSyntax& arithmetic, SourceSpan span, Scope& scope)
    {
        const std::optional<LinearExpression> left = translateTerm(arithmetic.left, scope);
        const std::optional<LinearExpression> right = translateTerm(arithmetic.right, scope);
        if (!left || !right) {
            return std::nullopt;
        }
        switch (arithmetic.operation) {
        case ArithmeticOperation::Sum: return inRange(sumOf(*left, *right), span);
        case ArithmeticOperation::Difference: return inRange(differenceOf(*left, *right), span);
        case ArithmeticOperation::Product:
            if (left->isConstant()) {
                return inRange(productOf(*right, left->constant), span);
            }
            if (right->isConstant()) {
                return inRange(productOf(*left, right->constant), span);
            }
            refuse(span, "conditions are linear: one side of `*` must be a constant");
            return std::nullopt;
        case ArithmeticOperation::Remainder:
            if (!right->isConstant() || right->constant <= 0) {
                refuse(spanOf(arithmetic.right), "the right side of `%` must be a positive integer constant");
                return std::nullopt;
            }
            return translateRemainder(*left, right->constant, span, scope);
        }
        std::unreachable();
    }

    // dividend % divisor becomes a variable r with  dividend == divisor × quotient + r  and  0 <= r < divisor.
    std::optional<LinearExpression> translateRemainder(const LinearExpression& dividend, Integer divisor, SourceSpan span, Scope& scope)
    {
        if (dividend.isConstant()) {
            return LinearExpression::ofConstant(flooredRemainder(dividend.constant, divisor));
        }
        const LinearExpression remainder = LinearExpression::ofVariable(addVariableBoundToTheEmptyWord(scope, span));
        std::optional<LinearExpression> quotient = LinearExpression::ofVariable(addVariableBoundToTheEmptyWord(scope, span));
        if (canBeNegative(dividend)) {
            quotient = differenceOf(*quotient, LinearExpression::ofVariable(addVariableBoundToTheEmptyWord(scope, span)));
        }
        const std::optional<LinearExpression> divisorTimesQuotient = productOf(*quotient, divisor);
        const std::optional<LinearExpression> withoutQuotient = divisorTimesQuotient ? differenceOf(dividend, *divisorTimesQuotient) : std::nullopt;
        const std::optional<LinearExpression> mustBeZero = withoutQuotient ? differenceOf(*withoutQuotient, remainder) : std::nullopt;
        const std::optional<LinearExpression> oppositeMustBeZero = mustBeZero ? productOf(*mustBeZero, -1) : std::nullopt;
        if (!oppositeMustBeZero) {
            refuse(span, std::string(rangeRefusal));
            return std::nullopt;
        }
        addGeneratedBound(scope, mustBeZero);
        addGeneratedBound(scope, oppositeMustBeZero);
        addGeneratedBound(scope, differenceOf(remainder, LinearExpression::ofConstant(divisor - 1)));
        return remainder;
    }

    // ─── Conditions ──────────────────────────────────────────────────────────

    ConditionIndex translateCondition(SyntaxIndex node, Scope& scope)
    {
        const SourceSpan span = spanOf(node);
        return std::visit(
            Overloaded{
                [&](const ComparisonSyntax& comparison) { return translateComparison(comparison, span, scope); },
                [&](const AllOfSyntax& allOf) { return kernel.add(Conjunction{translateEachCondition(allOf.operands, scope)}); },
                [&](const AnyOfSyntax& anyOf) { return kernel.add(Disjunction{translateEachCondition(anyOf.operands, scope)}); },
                [&](const NotSyntax& negation) { return kernel.add(Negation{translateCondition(negation.operand, scope)}); },
                [](const auto&) -> ConditionIndex { throw std::logic_error("Algex: an expression or a count stands where a condition is expected"); },
            },
            syntax.nodes[node].content);
    }

    std::vector<ConditionIndex> translateEachCondition(const std::vector<SyntaxIndex>& nodes, Scope& scope)
    {
        std::vector<ConditionIndex> conditions;
        conditions.reserve(nodes.size());
        for (const SyntaxIndex node : nodes) {
            conditions.push_back(translateCondition(node, scope));
        }
        return conditions;
    }

    ConditionIndex translateComparison(const ComparisonSyntax& comparison, SourceSpan span, Scope& scope)
    {
        std::vector<std::optional<LinearExpression>> terms;
        terms.reserve(comparison.terms.size());
        for (const SyntaxIndex term : comparison.terms) {
            terms.push_back(translateTerm(term, scope));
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

    std::optional<ConditionIndex> comparisonBetween(const LinearExpression& left, Comparator comparator, const LinearExpression& right)
    {
        const std::optional<LinearExpression> leftMinusRight = differenceOf(left, right);
        const std::optional<LinearExpression> rightMinusLeft = differenceOf(right, left);
        const auto both = [&](std::optional<ConditionIndex> first, std::optional<ConditionIndex> second, bool bothMustHold) -> std::optional<ConditionIndex> {
            if (!first || !second) {
                return std::nullopt;
            }
            return bothMustHold ? kernel.add(Conjunction{{*first, *second}}) : kernel.add(Disjunction{{*first, *second}});
        };
        switch (comparator) {
        case Comparator::LessOrEqual: return atMostZero(leftMinusRight, 0);
        case Comparator::Less: return atMostZero(leftMinusRight, 1);
        case Comparator::GreaterOrEqual: return atMostZero(rightMinusLeft, 0);
        case Comparator::Greater: return atMostZero(rightMinusLeft, 1);
        case Comparator::Equal: return both(atMostZero(leftMinusRight, 0), atMostZero(rightMinusLeft, 0), true);
        case Comparator::NotEqual: return both(atMostZero(leftMinusRight, 1), atMostZero(rightMinusLeft, 1), false);
        }
        std::unreachable();
    }

    const PatternSyntax& syntax;
    KernelPattern kernel;
    std::vector<Diagnostic> diagnostics;
    std::unordered_map<std::string, RuleIndex> kernelRuleOfName;
    std::string nameOfTheNamedRule;
    std::size_t generatedRuleCountOfTheNamedRule = 0;
};

}

std::expected<KernelPattern, std::vector<Diagnostic>> translateToKernel(const PatternSyntax& syntax)
{
    return Translator(syntax).translate();
}

}
