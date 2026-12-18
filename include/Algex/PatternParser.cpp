#include "Algex/PatternParser.hpp"

#include "Algex/PatternLexer.hpp"

#include <algorithm>
#include <cstddef>
#include <expected>
#include <format>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Algex {

namespace {

struct SyntaxError {
    Diagnostic diagnostic;
};

enum class ValueKind : unsigned char {
    Number,
    Truth,
};

struct ParsedValue {
    SyntaxIndex node = 0;
    ValueKind kind = ValueKind::Number;
};

class Parser {
public:
    explicit Parser(std::vector<Token> patternTokens)
        : tokens(std::move(patternTokens))
    {
    }

    PatternSyntax parse()
    {
        if (isAt(TokenKind::EndOfSource)) {
            refuse(current().span, "a pattern needs at least one rule, such as  Word = [a-z]+");
        }
        while (!isAt(TokenKind::EndOfSource)) {
            parseRule();
        }
        return std::move(syntax);
    }

private:
    [[noreturn]] void refuse(SourceSpan span, std::string message) const
    {
        throw SyntaxError{{span, std::move(message)}};
    }

    [[nodiscard]] const Token& current() const { return tokens[position]; }
    [[nodiscard]] const Token& following() const { return tokens[std::min(position + 1, tokens.size() - 1)]; }
    [[nodiscard]] bool isAt(TokenKind kind) const { return current().kind == kind; }
    [[nodiscard]] std::string_view currentDescription() const { return describeTokenKind(current().kind); }

    const Token& take()
    {
        const Token& token = tokens[position];
        if (token.kind != TokenKind::EndOfSource) {
            ++position;
        }
        return token;
    }

    SourceSpan expect(TokenKind kind, std::string_view purpose)
    {
        if (!isAt(kind)) {
            refuse(current().span, std::format("expected {} {}, found {}", describeTokenKind(kind), purpose, currentDescription()));
        }
        return take().span;
    }

    [[noreturn]] void refuseTheNesting(SourceSpan span) const
    {
        refuse(span, std::format("this is nested more than {} levels deep; a parenthesis, a suffix on a suffix and one more operator in a chain of arithmetic each add a level",
                         maximumNestingOfAPattern));
    }

    // Open while the parser reads what a parenthesis or a prefix operator holds: bounds how deep the parser itself goes.
    class OpenNesting {
    public:
        OpenNesting(Parser& readingParser, SourceSpan opening)
            : parser(readingParser)
        {
            if (++parser.openNestingCount > maximumNestingOfAPattern) {
                parser.refuseTheNesting(opening);
            }
        }
        OpenNesting(const OpenNesting&) = delete;
        OpenNesting& operator=(const OpenNesting&) = delete;
        ~OpenNesting() { --parser.openNestingCount; }

    private:
        Parser& parser;
    };

    [[nodiscard]] std::size_t depthOfTheDeepest(std::span<const SyntaxIndex> parts) const
    {
        std::size_t deepest = 0;
        for (const SyntaxIndex part : parts) {
            deepest = std::max(deepest, depthOfNode[part]);
        }
        return deepest;
    }

    [[nodiscard]] std::size_t depthOfTheDeepest(std::initializer_list<SyntaxIndex> parts) const
    {
        return depthOfTheDeepest(std::span<const SyntaxIndex>(parts.begin(), parts.size()));
    }

    // A node stands one level above the deepest of its parts; a node without part has depth 1.
    template <class Content>
    SyntaxIndex add(Content content, SourceSpan span, std::size_t depthOfTheDeepestPart = 0)
    {
        if (depthOfTheDeepestPart >= maximumNestingOfAPattern) {
            refuseTheNesting(span);
        }
        syntax.nodes.push_back({std::move(content), span});
        depthOfNode.push_back(depthOfTheDeepestPart + 1);
        return static_cast<SyntaxIndex>(syntax.nodes.size() - 1);
    }

    [[nodiscard]] SourceSpan spanOf(SyntaxIndex node) const { return syntax.nodes[node].span; }
    [[nodiscard]] SourceSpan spanFromTo(SyntaxIndex first, SyntaxIndex last) const { return spanCovering(spanOf(first), spanOf(last)); }

    // ─── Rules and what they match ───────────────────────────────────────────

    [[nodiscard]] bool startsRule() const { return isAt(TokenKind::Identifier) && following().kind == TokenKind::Equals; }

    [[nodiscard]] bool startsItem() const
    {
        switch (current().kind) {
        case TokenKind::QuotedText:
        case TokenKind::CharacterSetLiteral:
        case TokenKind::LeftParenthesis: return true;
        case TokenKind::Identifier: return !startsRule();
        default: return false;
        }
    }

    void parseRule()
    {
        if (!isAt(TokenKind::Identifier)) {
            refuse(current().span, std::format("expected a rule name, found {}", currentDescription()));
        }
        RuleSyntax rule;
        rule.nameSpan = current().span;
        rule.name = take().identifier;
        expect(TokenKind::Equals, std::format("after the rule name {}", rule.name));
        rule.body = parseChoice();
        if (isAt(TokenKind::Where)) {
            take();
            rule.condition = parseCondition();
        }
        if (!isAt(TokenKind::EndOfSource) && !startsRule()) {
            refuse(current().span, std::format("unexpected token: {} (in rule {})", currentDescription(), rule.name));
        }
        syntax.rules.push_back(std::move(rule));
    }

    SyntaxIndex parseChoice()
    {
        std::vector<SyntaxIndex> branches{parseSequence()};
        while (isAt(TokenKind::Bar)) {
            take();
            branches.push_back(parseSequence());
        }
        if (branches.size() == 1) {
            return branches.front();
        }
        const SourceSpan span = spanFromTo(branches.front(), branches.back());
        const std::size_t depthOfTheBranches = depthOfTheDeepest(branches);
        return add(ChoiceSyntax{std::move(branches)}, span, depthOfTheBranches);
    }

    SyntaxIndex parseSequence()
    {
        if (!startsItem()) {
            refuse(current().span, std::format("expected something to match, found {}; the empty word is written ''", currentDescription()));
        }
        std::vector<SyntaxIndex> items;
        while (startsItem()) {
            items.push_back(parseRepeatedItem());
        }
        if (items.size() == 1) {
            return items.front();
        }
        const SourceSpan span = spanFromTo(items.front(), items.back());
        const std::size_t depthOfTheItems = depthOfTheDeepest(items);
        return add(SequenceSyntax{std::move(items)}, span, depthOfTheItems);
    }

    SyntaxIndex parseRepeatedItem()
    {
        SyntaxIndex item = parseItem();
        for (;;) {
            const SourceSpan itemSpan = spanOf(item);
            switch (current().kind) {
            case TokenKind::Star: item = add(StarSyntax{item}, spanCovering(itemSpan, take().span), depthOfNode[item]); break;
            case TokenKind::Plus: item = add(PlusSyntax{item}, spanCovering(itemSpan, take().span), depthOfNode[item]); break;
            case TokenKind::QuestionMark: item = add(OptionalSyntax{item}, spanCovering(itemSpan, take().span), depthOfNode[item]); break;
            case TokenKind::LeftBrace: item = parseCountedRepetition(item); break;
            default: return item;
            }
        }
    }

    SyntaxIndex parseCountedRepetition(SyntaxIndex body)
    {
        const SourceSpan leftBrace = take().span;
        if (isAt(TokenKind::RightBrace)) {
            refuse(spanCovering(leftBrace, current().span), "expected a count between the braces, as in {3}, {n} or {2,5}");
        }
        CountedRepetitionSyntax repetition;
        repetition.body = body;
        if (isAt(TokenKind::Comma)) {
            take();
            repetition.mostCount = parseCount();
        } else {
            repetition.leastCount = parseCount();
            if (isAt(TokenKind::Comma)) {
                take();
                if (!isAt(TokenKind::RightBrace)) {
                    repetition.mostCount = parseCount();
                }
            } else {
                repetition.isExactCount = true;
            }
        }
        const SourceSpan rightBrace = expect(TokenKind::RightBrace, "to close the count");
        const std::size_t depthOfTheParts = depthOfTheDeepest({body, repetition.leastCount.value_or(body), repetition.mostCount.value_or(body)});
        return add(std::move(repetition), spanCovering(spanOf(body), rightBrace), depthOfTheParts);
    }

    SyntaxIndex parseItem()
    {
        const Token& token = current();
        switch (token.kind) {
        case TokenKind::QuotedText:
            take();
            return add(QuotedTextSyntax{token.quotedCharacters}, token.span);
        case TokenKind::CharacterSetLiteral:
            take();
            return add(CharacterSetSyntax{token.characterSet}, token.span);
        case TokenKind::Identifier:
            take();
            return add(RuleCallSyntax{token.identifier}, token.span);
        case TokenKind::LeftParenthesis: return parseGroup();
        default: refuse(token.span, std::format("expected something to match, found {}", currentDescription()));
        }
    }

    SyntaxIndex parseGroup()
    {
        const SourceSpan leftParenthesis = take().span;
        const OpenNesting nesting(*this, leftParenthesis);
        const SyntaxIndex body = parseChoice();
        std::optional<SyntaxIndex> condition;
        if (isAt(TokenKind::Where)) {
            take();
            condition = parseCondition();
        }
        const SourceSpan rightParenthesis = expect(TokenKind::RightParenthesis, "to close the parenthesis");
        const SourceSpan groupSpan = spanCovering(leftParenthesis, rightParenthesis);
        if (condition) {
            return add(ScopeSyntax{body, *condition}, groupSpan, depthOfTheDeepest({body, *condition}));
        }
        syntax.nodes[body].span = groupSpan;
        return body;
    }

    // ─── Counts and conditions ───────────────────────────────────────────────

    SyntaxIndex numberOf(ParsedValue value) const
    {
        if (value.kind != ValueKind::Number) {
            refuse(spanOf(value.node), "a number is expected here, and this is a condition");
        }
        return value.node;
    }

    SyntaxIndex conditionOf(ParsedValue value) const
    {
        if (value.kind != ValueKind::Truth) {
            refuse(spanOf(value.node), "a condition is expected here, and this is a number; compare it with something, as in n <= m");
        }
        return value.node;
    }

    SyntaxIndex parseCount()
    {
        return numberOf(parseSum());
    }

    SyntaxIndex parseCondition()
    {
        return conditionOf(parseDisjunction());
    }

    ParsedValue parseDisjunction()
    {
        const ParsedValue first = parseConjunction();
        if (!isAt(TokenKind::Or)) {
            return first;
        }
        std::vector<SyntaxIndex> operands{conditionOf(first)};
        while (isAt(TokenKind::Or)) {
            take();
            operands.push_back(conditionOf(parseConjunction()));
        }
        const SourceSpan span = spanFromTo(operands.front(), operands.back());
        const std::size_t depthOfTheOperands = depthOfTheDeepest(operands);
        return {add(AnyOfSyntax{std::move(operands)}, span, depthOfTheOperands), ValueKind::Truth};
    }

    ParsedValue parseConjunction()
    {
        const ParsedValue first = parseNegation();
        if (!isAt(TokenKind::And)) {
            return first;
        }
        std::vector<SyntaxIndex> operands{conditionOf(first)};
        while (isAt(TokenKind::And)) {
            take();
            operands.push_back(conditionOf(parseNegation()));
        }
        const SourceSpan span = spanFromTo(operands.front(), operands.back());
        const std::size_t depthOfTheOperands = depthOfTheDeepest(operands);
        return {add(AllOfSyntax{std::move(operands)}, span, depthOfTheOperands), ValueKind::Truth};
    }

    ParsedValue parseNegation()
    {
        if (!isAt(TokenKind::Not)) {
            return parseComparison();
        }
        const SourceSpan notKeyword = take().span;
        const OpenNesting nesting(*this, notKeyword);
        const SyntaxIndex operand = conditionOf(parseNegation());
        return {add(NotSyntax{operand}, spanCovering(notKeyword, spanOf(operand)), depthOfNode[operand]), ValueKind::Truth};
    }

    [[nodiscard]] std::optional<Comparator> comparatorHere() const
    {
        switch (current().kind) {
        case TokenKind::Equals: refuse(current().span, "a comparison is written `==`; `=` defines a rule");
        case TokenKind::EqualEqual: return Comparator::Equal;
        case TokenKind::NotEqual: return Comparator::NotEqual;
        case TokenKind::Less: return Comparator::Less;
        case TokenKind::LessOrEqual: return Comparator::LessOrEqual;
        case TokenKind::Greater: return Comparator::Greater;
        case TokenKind::GreaterOrEqual: return Comparator::GreaterOrEqual;
        default: return std::nullopt;
        }
    }

    ParsedValue parseComparison()
    {
        const ParsedValue first = parseSum();
        if (!comparatorHere()) {
            return first;
        }
        ComparisonSyntax comparison;
        comparison.terms.push_back(numberOf(first));
        while (const std::optional<Comparator> comparator = comparatorHere()) {
            take();
            comparison.comparators.push_back(*comparator);
            comparison.terms.push_back(numberOf(parseSum()));
        }
        const SourceSpan span = spanFromTo(comparison.terms.front(), comparison.terms.back());
        const std::size_t depthOfTheTerms = depthOfTheDeepest(comparison.terms);
        return {add(std::move(comparison), span, depthOfTheTerms), ValueKind::Truth};
    }

    ParsedValue parseSum()
    {
        ParsedValue left = parseProduct();
        while (isAt(TokenKind::Plus) || isAt(TokenKind::Minus)) {
            const ArithmeticOperation operation = take().kind == TokenKind::Plus ? ArithmeticOperation::Sum : ArithmeticOperation::Difference;
            left = combine(operation, left, parseProduct());
        }
        return left;
    }

    ParsedValue parseProduct()
    {
        ParsedValue left = parseOpposite();
        while (isAt(TokenKind::Star) || isAt(TokenKind::Percent)) {
            const ArithmeticOperation operation = take().kind == TokenKind::Star ? ArithmeticOperation::Product : ArithmeticOperation::Remainder;
            left = combine(operation, left, parseOpposite());
        }
        return left;
    }

    ParsedValue combine(ArithmeticOperation operation, ParsedValue left, ParsedValue right)
    {
        const ArithmeticSyntax arithmetic{operation, numberOf(left), numberOf(right)};
        return {add(arithmetic, spanFromTo(left.node, right.node), depthOfTheDeepest({left.node, right.node})), ValueKind::Number};
    }

    ParsedValue parseOpposite()
    {
        if (!isAt(TokenKind::Minus)) {
            return parsePrimary();
        }
        const SourceSpan minusSign = take().span;
        const OpenNesting nesting(*this, minusSign);
        const SyntaxIndex operand = numberOf(parseOpposite());
        return {add(OppositeSyntax{operand}, spanCovering(minusSign, spanOf(operand)), depthOfNode[operand]), ValueKind::Number};
    }

    ParsedValue parsePrimary()
    {
        const Token& token = current();
        switch (token.kind) {
        case TokenKind::IntegerLiteral:
            take();
            return {add(IntegerSyntax{token.integerValue}, token.span), ValueKind::Number};
        case TokenKind::Identifier:
            take();
            return {add(VariableSyntax{token.identifier}, token.span), ValueKind::Number};
        case TokenKind::LeftParenthesis: {
            const SourceSpan leftParenthesis = take().span;
            const OpenNesting nesting(*this, leftParenthesis);
            const ParsedValue inner = parseDisjunction();
            const SourceSpan rightParenthesis = expect(TokenKind::RightParenthesis, "to close the parenthesis");
            syntax.nodes[inner.node].span = spanCovering(leftParenthesis, rightParenthesis);
            return inner;
        }
        default: refuse(token.span, std::format("expected a number, a variable or `(`, found {}", currentDescription()));
        }
    }

    std::vector<Token> tokens;
    std::size_t position = 0;
    PatternSyntax syntax;
    std::vector<std::size_t> depthOfNode;
    std::size_t openNestingCount = 0;
};

}

std::expected<PatternSyntax, Diagnostic> parsePattern(std::string_view patternSource)
{
    std::expected<std::vector<Token>, Diagnostic> tokens = tokenizePattern(patternSource);
    if (!tokens) {
        return std::unexpected(std::move(tokens.error()));
    }
    try {
        return Parser(std::move(*tokens)).parse();
    } catch (SyntaxError& error) {
        return std::unexpected(std::move(error.diagnostic));
    }
}

}
