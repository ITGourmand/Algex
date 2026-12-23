#include "Algex/PatternParser.hpp"

#include "Algex/InvisibleCharacter.hpp"
#include "Algex/PatternLexer.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

namespace {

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
    std::expected<PatternSyntax, std::vector<Diagnostic>> parse(std::span<const RuleSource> rules)
    {
        for (std::uint32_t rule = 0; rule < rules.size(); ++rule) {
            parseRule(rules[rule], rule);
        }
        if (!mistakes.empty()) {
            return std::unexpected(std::move(mistakes));
        }
        return std::move(syntax);
    }

private:
    // ─── Nodes and their nesting ─────────────────────────────────────────────

    [[noreturn]] void refuseTheNesting(SourceSpan span) const
    {
        refuseSyntax(span, std::format("this is nested more than {} levels deep; a parenthesis, a suffix and one more operator in a chain of arithmetic each add a level",
                         maximumNestingOfARule));
    }

    // Open while the parser reads what a parenthesis or a prefix operator holds: bounds how deep the parser itself goes.
    class OpenNesting {
    public:
        OpenNesting(Parser& readingParser, SourceSpan opening)
            : parser(readingParser)
        {
            if (parser.openNestingCount == maximumNestingOfARule) {
                parser.refuseTheNesting(opening);
            }
            ++parser.openNestingCount;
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
        if (depthOfTheDeepestPart >= maximumNestingOfARule) {
            refuseTheNesting(span);
        }
        syntax.nodes.push_back({std::move(content), span});
        depthOfNode.push_back(depthOfTheDeepestPart + 1);
        return static_cast<SyntaxIndex>(syntax.nodes.size() - 1);
    }

    // What several parts make together, or the part itself when it is alone.
    template <class Content>
    SyntaxIndex addUnlessAlone(std::vector<SyntaxIndex> parts)
    {
        if (parts.size() == 1) {
            return parts.front();
        }
        const SourceSpan span = spanCovering(spanOf(parts.front()), spanOf(parts.back()));
        const std::size_t depthOfTheParts = depthOfTheDeepest(parts);
        return add(Content{std::move(parts)}, span, depthOfTheParts);
    }

    [[nodiscard]] SourceSpan spanOf(SyntaxIndex node) const { return syntax.nodes[node].span; }

    // ─── One rule ────────────────────────────────────────────────────────────

    void parseRule(const RuleSource& source, std::uint32_t ruleNumber)
    {
        RuleSyntax rule;
        rule.name = source.name;
        rule.fullName = nameAmongAllRules(source);
        rule.nameSpan = {0, source.name.size(), ruleNumber, RulePart::Name};
        rule.callableRules = source.callableRules;
        rule.canBeGivenRules = source.canBeGivenRules;
        readUpToTheFirstMistake([&] { refuseANameThatCannotBeOne(source, rule.nameSpan); });
        readUpToTheFirstMistake([&] {
            rule.body = parseWholeExpression(source.expression, ruleNumber);
            rule.calls = std::move(callsOfTheExpression);
            rule.bareWords = std::move(bareWordsOfTheExpression);
            rule.invisibleCharacters = invisibleCharactersOf(source.expression, ruleNumber);
        });
        readUpToTheFirstMistake([&] { rule.condition = parseWholeCondition(source.condition, ruleNumber); });
        syntax.rules.push_back(std::move(rule));
    }

    // Each text of each rule is read whatever the others hold, so that one compilation tells every text that must be
    // corrected. What follows the first mistake of a text cannot be told for sure, and is not read.
    template <class Reading>
    void readUpToTheFirstMistake(const Reading& reading)
    {
        try {
            reading();
        } catch (SyntaxError& error) {
            mistakes.push_back(std::move(error.diagnostic));
        }
    }

    void refuseANameThatCannotBeOne(const RuleSource& source, SourceSpan nameSpan) const
    {
        refuseAnIllFormedName(source.name, nameSpan);
        refuseASharedNameThatLiesTooDeep(source, nameSpan);
    }

    void refuseAnIllFormedName(std::string_view name, SourceSpan nameSpan) const
    {
        if (name.empty()) {
            if (nameSpan.rule != 0) {
                refuseSyntax(nameSpan, "a rule that comes with others needs a name: nothing could call it");
            }
            return;
        }
        if (isAsciiDigit(name.front()) || !std::ranges::all_of(name, isNameCharacter)) {
            refuseSyntax(nameSpan, std::format("`{}` cannot name a rule: a name is made of ASCII letters, digits and `_`, and does not start with a digit", quotedInAMessage(name)));
        }
        if (name.size() > maximumLengthOfAName) {
            refuseSyntax(nameSpan, std::format("`{}` cannot name a rule: a name has at most {} characters, and this one has {}", quotedInAMessage(name), maximumLengthOfAName, name.size()));
        }
    }

    void refuseASharedNameThatLiesTooDeep(const RuleSource& source, SourceSpan nameSpan) const
    {
        if (source.sharesItsNameTooDeep) {
            refuseSyntax(nameSpan, std::format("rule {} shares its name with another rule and lies under more than {} rules: its full name would be too long. Give it a name of its own",
                                       source.name, maximumRulesAboveASharedName));
        }
    }

    // ─── What a rule matches: read character by character ────────────────────

    SyntaxIndex parseWholeExpression(std::string_view text, std::uint32_t ruleNumber)
    {
        expression = SourceReader(text, ruleNumber, RulePart::Expression);
        callsOfTheExpression.clear();
        bareWordsOfTheExpression.clear();
        openBareWord = {};
        const SyntaxIndex body = parseAlternatives();
        if (!expression.isAtEnd()) {
            refuseTheParenthesisThatClosesNothing();
        }
        closeTheBareWord();
        return body;
    }

    // In an expression that was read whole, an invisible character is a character to match wherever it stands: an escape
    // writes it with others, and a count or a call would have refused it.
    static InvisibleCharactersSyntax invisibleCharactersOf(std::string_view text, std::uint32_t ruleNumber)
    {
        InvisibleCharactersSyntax found;
        SourceReader reader(text, ruleNumber, RulePart::Expression);
        while (!reader.isAtEnd()) {
            const std::size_t characterBegin = reader.offset();
            const char32_t character = reader.readCharacter();
            if (isInvisibleCharacter(character) && ++found.count == 1) {
                found.first = character;
                found.placeOfTheFirst = reader.spanFrom(characterBegin);
            }
        }
        return found;
    }

    [[noreturn]] void refuseTheParenthesisThatClosesNothing() const
    {
        refuseSyntax(expression.spanOfNextByte(), "this `)` closes nothing; write \\) to match the character");
    }

    [[nodiscard]] bool isAtTheEndOfASequence() const { return expression.isAtEnd() || expression.isAt('|') || expression.isAt(')'); }
    [[nodiscard]] bool isAtASuffix() const { return expression.isAt('*') || expression.isAt('+') || expression.isAt('?') || expression.isAt('{'); }

    SyntaxIndex parseAlternatives()
    {
        std::vector<SyntaxIndex> branches{parseSequence()};
        while (expression.isAt('|')) {
            expression.skipBytes(1);
            branches.push_back(parseSequence());
        }
        return addUnlessAlone<ChoiceSyntax>(std::move(branches));
    }

    SyntaxIndex parseSequence()
    {
        const bool isInsideAGroup = openNestingCount > 0;
        if (expression.isAt(')') && !isInsideAGroup) {
            refuseTheParenthesisThatClosesNothing();
        }
        if (isAtTheEndOfASequence()) {
            refuseSyntax(expression.spanFrom(expression.offset()), "nothing stands here to match; the empty word is written ()");
        }
        std::vector<SyntaxIndex> items;
        while (!isAtTheEndOfASequence()) {
            items.push_back(parseRepeatedItem());
        }
        return addUnlessAlone<SequenceSyntax>(std::move(items));
    }

    SyntaxIndex parseRepeatedItem()
    {
        const std::size_t itemBegin = expression.offset();
        const SyntaxIndex item = parseItem();
        if (!isAtASuffix()) {
            return item;
        }
        const SyntaxIndex repeatedItem = parseSuffix(item, itemBegin);
        if (isAtASuffix()) {
            refuseSyntax(expression.spanOfNextByte(), "a suffix cannot follow a suffix: a repetition is neither lazy nor possessive here, and two counts do not multiply. "
                                                "Put the first one in parentheses, as in (a+)?");
        }
        return repeatedItem;
    }

    SyntaxIndex parseSuffix(SyntaxIndex item, std::size_t itemBegin)
    {
        if (expression.isAt('{')) {
            return parseCountedRepetition(item, itemBegin);
        }
        const char suffix = expression.currentByte();
        expression.skipBytes(1);
        const SourceSpan span = expression.spanFrom(itemBegin);
        switch (suffix) {
        case '*': return add(StarSyntax{item}, span, depthOfNode[item]);
        case '+': return add(PlusSyntax{item}, span, depthOfNode[item]);
        case '?': return add(OptionalSyntax{item}, span, depthOfNode[item]);
        default: std::unreachable();
        }
    }

    SyntaxIndex parseItem()
    {
        switch (expression.currentByte()) {
        case '(': return parseGroup();
        case '<': return parseRuleCall();
        case '\\': return parseEscape();
        case '[': return parseBracketedCharacterSet();
        case '.': return parseAnyCharacter();
        case '*':
        case '+':
        case '?':
        case '{':
        case ']':
        case '}':
        case '>':
        case '^':
        case '$': refuseTheSignThatStartsNoItem();
        default: return parseLiteralCharacter();
        }
    }

    [[noreturn]] void refuseTheSignThatStartsNoItem() const
    {
        const char sign = expression.currentByte();
        const SourceSpan span = expression.spanOfNextByte();
        switch (sign) {
        case '^':
        case '$': refuseSyntax(span, std::format("a pattern always matches the whole word, so `{0}` has no use; write \\{0} to match the character", sign));
        case ']':
        case '}':
        case '>': refuseSyntax(span, std::format("`{0}` closes nothing here; write \\{0} to match the character", sign));
        default: refuseSyntax(span, std::format("`{0}` has nothing to repeat; write \\{0} to match the character", sign));
        }
    }

    SyntaxIndex parseBracketedCharacterSet()
    {
        const std::size_t setBegin = expression.offset();
        CharacterSet characters = expression.readBracketedCharacterSet();
        return add(CharacterSetSyntax{std::move(characters)}, expression.spanFrom(setBegin));
    }

    SyntaxIndex parseAnyCharacter()
    {
        const std::size_t dotBegin = expression.offset();
        expression.skipBytes(1);
        return add(CharacterSetSyntax{CharacterSet::everyCharacter()}, expression.spanFrom(dotBegin));
    }

    SyntaxIndex parseLiteralCharacter()
    {
        const std::size_t characterBegin = expression.offset();
        const bool belongsToABareWord = isNameCharacter(expression.currentByte());
        const char32_t character = expression.readCharacter();
        const SourceSpan span = expression.spanFrom(characterBegin);
        if (belongsToABareWord) {
            extendTheBareWord(static_cast<char>(character), span);
        }
        return add(LiteralCharacterSyntax{character}, span);
    }

    void extendTheBareWord(char letter, SourceSpan span)
    {
        const bool continuesTheOpenWord = !openBareWord.word.empty() && openBareWord.span.end == span.begin;
        if (!continuesTheOpenWord) {
            closeTheBareWord();
            openBareWord.span = span;
        }
        openBareWord.word.push_back(letter);
        openBareWord.span.end = span.end;
    }

    void closeTheBareWord()
    {
        if (!openBareWord.word.empty()) {
            bareWordsOfTheExpression.push_back(std::exchange(openBareWord, {}));
        }
    }

    SyntaxIndex parseEscape()
    {
        const std::size_t escapeBegin = expression.offset();
        CharacterOrSet escaped = expression.readEscape();
        const SourceSpan span = expression.spanFrom(escapeBegin);
        if (const char32_t* character = std::get_if<char32_t>(&escaped)) {
            return add(LiteralCharacterSyntax{*character}, span);
        }
        return add(CharacterSetSyntax{std::get<CharacterSet>(std::move(escaped))}, span);
    }

    SyntaxIndex parseRuleCall()
    {
        const std::size_t callBegin = expression.offset();
        expression.skipBytes(1);
        const std::string_view name = expression.readName();
        if (name.empty() || !expression.isAt('>')) {
            refuseSyntax(expression.spanFrom(callBegin), "`<` starts the call of a rule, as in <Name>; write \\< to match the character");
        }
        expression.skipBytes(1);
        const SyntaxIndex call = add(RuleCallSyntax{std::string(name)}, expression.spanFrom(callBegin));
        callsOfTheExpression.push_back(call);
        return call;
    }

    SyntaxIndex parseGroup()
    {
        const std::size_t groupBegin = expression.offset();
        if (expression.byteAfterThisOne() == '?') {
            expression.skipBytes(2);
            refuseSyntax(expression.spanFrom(groupBegin), "`(?` starts a capture, a lookahead or an option in a regular expression, and none of them exists here; "
                                                    "a group is written ( ), and \\(\\? matches the two characters");
        }
        const OpenNesting nesting(*this, expression.spanOfNextByte());
        expression.skipBytes(1);
        if (expression.isAt(')')) {
            expression.skipBytes(1);
            return add(EmptyWordSyntax{}, expression.spanFrom(groupBegin));
        }
        const SyntaxIndex body = parseAlternatives();
        if (!expression.isAt(')')) {
            refuseSyntax(expression.spanFrom(groupBegin), "this parenthesis is not closed; write \\( to match the character");
        }
        expression.skipBytes(1);
        syntax.nodes[body].span = expression.spanFrom(groupBegin);
        return body;
    }

    SyntaxIndex parseCountedRepetition(SyntaxIndex body, std::size_t itemBegin)
    {
        const SourceSpan leftBrace = expression.spanOfNextByte();
        expression.skipBytes(1);
        tokens.emplace(expression, TokensOf::Count);
        if (isAt(TokenKind::RightBrace)) {
            refuseSyntax(spanCovering(leftBrace, current().span), "expected a count between the braces, as in {3}, {n} or {2,5}");
        }
        const CountedRepetitionSyntax repetition = parseCountsOfRepetition(body);
        expect(TokenKind::RightBrace, "to close the count");
        const std::size_t depthOfTheParts = depthOfTheDeepest({body, repetition.leastCount.value_or(body), repetition.mostCount.value_or(body)});
        return add(repetition, expression.spanFrom(itemBegin), depthOfTheParts);
    }

    // ─── Counts and conditions: read token by token ──────────────────────────

    [[nodiscard]] const Token& current() const { return tokens->current(); }
    [[nodiscard]] bool isAt(TokenKind kind) const { return current().kind == kind; }
    [[nodiscard]] std::string_view currentDescription() const { return describeTokenKind(current().kind); }
    Token take() { return tokens->take(); }

    SourceSpan expect(TokenKind kind, std::string_view purpose)
    {
        if (!isAt(kind)) {
            refuseSyntax(current().span, std::format("expected {} {}, found {}", describeTokenKind(kind), purpose, currentDescription()));
        }
        return take().span;
    }

    // n   n,   ,m   n,m
    CountedRepetitionSyntax parseCountsOfRepetition(SyntaxIndex body)
    {
        CountedRepetitionSyntax repetition;
        repetition.body = body;
        if (isAt(TokenKind::Comma)) {
            take();
            repetition.mostCount = parseCount();
            return repetition;
        }
        repetition.leastCount = parseCount();
        repetition.isExactCount = !isAt(TokenKind::Comma);
        if (isAt(TokenKind::Comma)) {
            take();
            if (!isAt(TokenKind::RightBrace)) {
                repetition.mostCount = parseCount();
            }
        }
        return repetition;
    }

    std::optional<SyntaxIndex> parseWholeCondition(std::string_view text, std::uint32_t ruleNumber)
    {
        SourceReader condition(text, ruleNumber, RulePart::Condition);
        tokens.emplace(condition, TokensOf::Condition);
        if (isAt(TokenKind::EndOfText)) {
            return std::nullopt;
        }
        const SyntaxIndex parsedCondition = parseCondition();
        if (!isAt(TokenKind::EndOfText)) {
            refuseSyntax(current().span, std::format("the condition is complete before this: {} cannot follow it", currentDescription()));
        }
        return parsedCondition;
    }

    SyntaxIndex numberOf(ParsedValue value) const
    {
        if (value.kind != ValueKind::Number) {
            refuseSyntax(spanOf(value.node), "a number is expected here, and this is a condition");
        }
        return value.node;
    }

    SyntaxIndex conditionOf(ParsedValue value) const
    {
        if (value.kind != ValueKind::Truth) {
            refuseSyntax(spanOf(value.node), "a condition is expected here, and this is a number; compare it with something, as in n <= m");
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

    // operand { connective operand }: the operand itself when no connective follows it.
    template <class Connection>
    ParsedValue parseConditionsJoinedBy(TokenKind connective, ParsedValue (Parser::*parseOperand)())
    {
        const ParsedValue first = (this->*parseOperand)();
        if (!isAt(connective)) {
            return first;
        }
        std::vector<SyntaxIndex> operands{conditionOf(first)};
        while (isAt(connective)) {
            take();
            operands.push_back(conditionOf((this->*parseOperand)()));
        }
        return {addUnlessAlone<Connection>(std::move(operands)), ValueKind::Truth};
    }

    ParsedValue parseDisjunction()
    {
        return parseConditionsJoinedBy<AnyOfSyntax>(TokenKind::Or, &Parser::parseConjunction);
    }

    ParsedValue parseConjunction()
    {
        return parseConditionsJoinedBy<AllOfSyntax>(TokenKind::And, &Parser::parseNegation);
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
        case TokenKind::Equals: refuseSyntax(current().span, "a comparison is written `==`");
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
        const SourceSpan span = spanCovering(spanOf(comparison.terms.front()), spanOf(comparison.terms.back()));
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
        const SourceSpan span = spanCovering(spanOf(left.node), spanOf(right.node));
        return {add(arithmetic, span, depthOfTheDeepest({left.node, right.node})), ValueKind::Number};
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
        switch (current().kind) {
        case TokenKind::IntegerLiteral: return parseInteger();
        case TokenKind::Name: return parseVariable();
        case TokenKind::LeftParenthesis: return parseParenthesizedValue();
        default: refuseSyntax(current().span, std::format("expected a number, a variable or `(`, found {}", currentDescription()));
        }
    }

    ParsedValue parseInteger()
    {
        const Token integer = take();
        refuseAProductWithoutItsSign(integer.span);
        return {add(IntegerSyntax{integer.integerValue}, integer.span), ValueKind::Number};
    }

    // 2n   2(n + 1)
    void refuseAProductWithoutItsSign(SourceSpan integer) const
    {
        const bool isFollowedWithoutSpace = current().span.begin == integer.end;
        if (isFollowedWithoutSpace && (isAt(TokenKind::Name) || isAt(TokenKind::LeftParenthesis))) {
            refuseSyntax(spanCovering(integer, current().span), "a product is written with its sign, as in 2*n");
        }
    }

    ParsedValue parseVariable()
    {
        Token variable = take();
        return {add(VariableSyntax{std::move(variable.name)}, variable.span), ValueKind::Number};
    }

    ParsedValue parseParenthesizedValue()
    {
        const SourceSpan leftParenthesis = take().span;
        const OpenNesting nesting(*this, leftParenthesis);
        const ParsedValue inner = parseDisjunction();
        const SourceSpan rightParenthesis = expect(TokenKind::RightParenthesis, "to close the parenthesis");
        syntax.nodes[inner.node].span = spanCovering(leftParenthesis, rightParenthesis);
        return inner;
    }

    PatternSyntax syntax;
    std::vector<Diagnostic> mistakes;
    std::vector<std::size_t> depthOfNode;
    std::size_t openNestingCount = 0;
    // The expression that is read, its calls, its bare words, and the one that its last characters make.
    SourceReader expression{{}, 0, RulePart::Expression};
    std::vector<SyntaxIndex> callsOfTheExpression;
    std::vector<BareWordSyntax> bareWordsOfTheExpression;
    BareWordSyntax openBareWord;
    // The tokens of the count or of the condition that is read.
    std::optional<TokenReader> tokens;
};

}

std::expected<PatternSyntax, std::vector<Diagnostic>> parseRules(std::span<const RuleSource> rules)
{
    return Parser().parse(rules);
}

}
