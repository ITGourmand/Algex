#include "Algex/ExpressionSyntax.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <optional>

namespace Algex {

namespace {

bool isIdentifierStart(char character)
{
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || character == '_';
}

bool isIdentifierContinuation(char character)
{
    return isIdentifierStart(character) || (character >= '0' && character <= '9');
}

bool isDigit(char character)
{
    return character >= '0' && character <= '9';
}

int hexadecimalValue(char character)
{
    if (isDigit(character)) {
        return character - '0';
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    return -1;
}

struct ComparisonSymbol {
    std::string_view symbol;
    ExpressionNodeKind kind;
};

constexpr std::array comparisonSymbols{
    ComparisonSymbol{"==", ExpressionNodeKind::Equal},
    ComparisonSymbol{"!=", ExpressionNodeKind::NotEqual},
    ComparisonSymbol{"<=", ExpressionNodeKind::LessOrEqual},
    ComparisonSymbol{">=", ExpressionNodeKind::GreaterOrEqual},
    ComparisonSymbol{"<", ExpressionNodeKind::Less},
    ComparisonSymbol{">", ExpressionNodeKind::Greater},
};

constexpr std::array functionSignatures{
    FunctionSignature{"min", ExpressionFunction::Minimum, 1, 16},
    FunctionSignature{"max", ExpressionFunction::Maximum, 1, 16},
    FunctionSignature{"abs", ExpressionFunction::Absolute, 1, 1},
    FunctionSignature{"gcd", ExpressionFunction::GreatestCommonDivisor, 2, 16},
    FunctionSignature{"isPrime", ExpressionFunction::IsPrime, 1, 1},
    FunctionSignature{"len", ExpressionFunction::Length, 1, 1},
    FunctionSignature{"upper", ExpressionFunction::Upper, 1, 1},
    FunctionSignature{"lower", ExpressionFunction::Lower, 1, 1},
    FunctionSignature{"reverse", ExpressionFunction::Reverse, 1, 1},
    FunctionSignature{"int", ExpressionFunction::ToInteger, 1, 1},
    FunctionSignature{"str", ExpressionFunction::ToText, 1, 1},
    FunctionSignature{"hex", ExpressionFunction::ToHexadecimalText, 1, 1},
    FunctionSignature{"substr", ExpressionFunction::Substring, 3, 3},
    FunctionSignature{"contains", ExpressionFunction::Contains, 2, 2},
    FunctionSignature{"startsWith", ExpressionFunction::StartsWith, 2, 2},
    FunctionSignature{"endsWith", ExpressionFunction::EndsWith, 2, 2},
    FunctionSignature{"count", ExpressionFunction::Count, 1, 1},
    FunctionSignature{"sum", ExpressionFunction::Sum, 1, 1},
};

constexpr std::array<std::string_view, 3> operatorKeywords{"and", "or", "not"};

}

const FunctionSignature& signatureOf(ExpressionFunction function)
{
    return *std::ranges::find(functionSignatures, function, &FunctionSignature::function);
}

std::string_view ExpressionTree::textOf(ExpressionNodeIndex index) const
{
    const ExpressionNode& described = nodes[index];
    return std::string_view(sourceText).substr(described.sourceStart - sourceOffset, described.sourceEnd - described.sourceStart);
}

std::vector<std::string> ExpressionTree::variableNames() const
{
    std::vector<std::string> names;
    for (const ExpressionNode& candidate : nodes) {
        const bool namesVariable = candidate.kind == ExpressionNodeKind::Variable || candidate.kind == ExpressionNodeKind::ListElement
            || candidate.kind == ExpressionNodeKind::ListDeclaration;
        if (namesVariable && std::ranges::find(names, candidate.variableName) == names.end()) {
            names.push_back(candidate.variableName);
        }
    }
    return names;
}

std::vector<ExpressionNodeIndex> ExpressionTree::topLevelConjuncts() const
{
    std::vector<ExpressionNodeIndex> conjuncts;
    std::vector<ExpressionNodeIndex> pending{root};
    while (!pending.empty()) {
        const ExpressionNodeIndex current = pending.back();
        pending.pop_back();
        const ExpressionNode& candidate = nodes[current];
        if (candidate.kind == ExpressionNodeKind::LogicalAnd) {
            pending.push_back(candidate.operands[1]);
            pending.push_back(candidate.operands[0]);
        } else {
            conjuncts.push_back(current);
        }
    }
    return conjuncts;
}

bool ExpressionTree::isSingleVariable() const
{
    return rootNode().kind == ExpressionNodeKind::Variable;
}

bool ExpressionTree::isConstant() const
{
    return variableNames().empty();
}

ExpressionParser::ExpressionParser(std::string_view text, std::size_t startPosition, ErrorSource source)
    : text(text)
    , position(startPosition)
    , source(source)
{
    tree.source = source;
}

std::expected<ExpressionTree, CompileError> ExpressionParser::parse()
{
    try {
        skipWhitespace();
        const ExpressionNodeIndex root = parseDisjunction();
        skipWhitespace();
        tree.root = root;
        const ExpressionNode& rootNode = tree.nodes[root];
        tree.sourceOffset = rootNode.sourceStart;
        tree.sourceText = std::string(text.substr(rootNode.sourceStart, rootNode.sourceEnd - rootNode.sourceStart));
        return std::move(tree);
    } catch (const ParseFailure& failure) {
        return std::unexpected(failure.error);
    }
}

ExpressionNodeIndex ExpressionParser::parseDisjunction()
{
    const NestingLevel level(*this);
    ExpressionNodeIndex left = parseConjunction();
    while (consumeSymbol("||") || consumeKeyword("or")) {
        left = combine(ExpressionNodeKind::LogicalOr, left, parseConjunction());
    }
    return left;
}

ExpressionNodeIndex ExpressionParser::parseConjunction()
{
    ExpressionNodeIndex left = parseNegation();
    while (consumeSymbol("&&") || consumeKeyword("and")) {
        left = combine(ExpressionNodeKind::LogicalAnd, left, parseNegation());
    }
    return left;
}

ExpressionNodeIndex ExpressionParser::parseNegation()
{
    skipWhitespace();
    const std::size_t start = position;
    bool negated = false;
    if (peek() == '!' && peek(1) != '=') {
        ++position;
        negated = true;
    } else {
        negated = consumeKeyword("not");
    }
    if (!negated) {
        return parseComparisonChain();
    }
    const NestingLevel level(*this);
    return wrap(ExpressionNodeKind::LogicalNot, parseNegation(), start);
}

ExpressionNodeIndex ExpressionParser::parseComparisonChain()
{
    const ExpressionNodeIndex first = parseSum();
    std::vector<std::pair<ExpressionNodeKind, ExpressionNodeIndex>> links;
    for (;;) {
        skipWhitespace();
        if (peek() == '=' && peek(1) != '=') {
            fail(position, "use `==` to test equality");
        }
        const auto found = std::ranges::find_if(comparisonSymbols, [this](const ComparisonSymbol& candidate) {
            return text.substr(position).starts_with(candidate.symbol);
        });
        if (found == comparisonSymbols.end()) {
            break;
        }
        position += found->symbol.size();
        links.emplace_back(found->kind, parseSum());
    }
    if (links.empty()) {
        return first;
    }
    std::optional<ExpressionNodeIndex> chain;
    ExpressionNodeIndex previous = first;
    for (const auto& [kind, operand] : links) {
        const ExpressionNodeIndex comparison = combine(kind, previous, operand);
        chain = chain ? combine(ExpressionNodeKind::LogicalAnd, *chain, comparison) : comparison;
        previous = operand;
    }
    return *chain;
}

ExpressionNodeIndex ExpressionParser::parseSum()
{
    ExpressionNodeIndex left = parseProduct();
    for (;;) {
        if (consumeSymbol("+")) {
            left = combine(ExpressionNodeKind::Addition, left, parseProduct());
        } else if (consumeSymbol("-")) {
            left = combine(ExpressionNodeKind::Subtraction, left, parseProduct());
        } else {
            return left;
        }
    }
}

ExpressionNodeIndex ExpressionParser::parseProduct()
{
    ExpressionNodeIndex left = parseSignedFactor();
    for (;;) {
        skipWhitespace();
        ExpressionNodeKind kind;
        if (peek() == '*' && peek(1) != '*') {
            kind = ExpressionNodeKind::Multiplication;
        } else if (peek() == '/') {
            kind = ExpressionNodeKind::Division;
        } else if (peek() == '%') {
            kind = ExpressionNodeKind::Modulo;
        } else {
            return left;
        }
        ++position;
        left = combine(kind, left, parseSignedFactor());
    }
}

ExpressionNodeIndex ExpressionParser::parseSignedFactor()
{
    skipWhitespace();
    const std::size_t start = position;
    if (consumeSymbol("+")) {
        const NestingLevel level(*this);
        return wrap(ExpressionNodeKind::UnaryPlus, parseSignedFactor(), start);
    }
    if (consumeSymbol("-")) {
        const NestingLevel level(*this);
        return wrap(ExpressionNodeKind::Negation, parseSignedFactor(), start);
    }
    return parsePower();
}

ExpressionNodeIndex ExpressionParser::parsePower()
{
    const ExpressionNodeIndex base = parsePrimary();
    if (!consumeSymbol("^") && !consumeSymbol("**")) {
        return base;
    }
    const NestingLevel level(*this);
    return combine(ExpressionNodeKind::Power, base, parseSignedFactor());
}

ExpressionNodeIndex ExpressionParser::parsePrimary()
{
    skipWhitespace();
    const std::size_t start = position;
    if (atEnd()) {
        fail(position, "incomplete expression");
    }
    const char current = peek();
    if (isDigit(current)) {
        return parseNumber();
    }
    if (current == '"' || current == '\'') {
        return parseTextLiteral();
    }
    if (current == '(') {
        ++position;
        const ExpressionNodeIndex inner = parseDisjunction();
        skipWhitespace();
        if (peek() != ')') {
            failOutOfLine(position, "`)` expected");
        }
        ++position;
        tree.nodes[inner].sourceStart = start;
        tree.nodes[inner].sourceEnd = position;
        return inner;
    }
    return parseNamedPrimary();
}

ExpressionNodeIndex ExpressionParser::parseNamedPrimary()
{
    const std::size_t start = position;
    const char current = peek();
    if (!isIdentifierStart(current)) {
        fail(position, std::format("unexpected character `{}` in the expression", current));
    }
    const std::string_view name = peekIdentifier();
    position += name.size();
    if (name == "true" || name == "false") {
        ExpressionNode literal;
        literal.kind = ExpressionNodeKind::BooleanLiteral;
        literal.valueKind = ValueKind::Boolean;
        literal.literal = name == "true" ? 1 : 0;
        literal.sourceStart = start;
        literal.sourceEnd = position;
        return addNode(std::move(literal));
    }
    if (std::ranges::find(operatorKeywords, name) != operatorKeywords.end()) {
        fail(start, std::format("unexpected keyword `{}` here", name));
    }
    skipWhitespace();
    if (peek() == '(') {
        return parseFunctionCall(name, start);
    }
    if (peek() == '[') {
        return parseListAccess(name, start);
    }
    ExpressionNode variable;
    variable.kind = ExpressionNodeKind::Variable;
    variable.variableName = std::string(name);
    variable.sourceStart = start;
    variable.sourceEnd = start + name.size();
    return addNode(std::move(variable));
}

ExpressionNodeIndex ExpressionParser::parseFunctionCall(std::string_view name, std::size_t nameStart)
{
    const auto signature = std::ranges::find(functionSignatures, name, &FunctionSignature::name);
    if (signature == functionSignatures.end()) {
        fail(nameStart, std::format("unknown function `{}` (available: min, max, abs, gcd, isPrime, len, upper, lower, reverse, int, str, hex, substr, contains, startsWith, endsWith, count, sum)", name));
    }
    ++position;
    ExpressionNode call;
    call.kind = ExpressionNodeKind::FunctionCall;
    call.function = signature->function;
    skipWhitespace();
    if (peek() != ')') {
        for (;;) {
            call.operands.push_back(parseDisjunction());
            skipWhitespace();
            if (peek() != ',') {
                break;
            }
            ++position;
        }
    }
    skipWhitespace();
    if (peek() != ')') {
        fail(position, "`,` or `)` expected");
    }
    ++position;
    if (call.operands.size() < signature->minimumArity || call.operands.size() > signature->maximumArity) {
        fail(nameStart, std::format("wrong number of arguments for {}()", name));
    }
    call.sourceStart = nameStart;
    call.sourceEnd = position;
    return addNode(std::move(call));
}

ExpressionNodeIndex ExpressionParser::parseListAccess(std::string_view name, std::size_t nameStart)
{
    ++position;
    ExpressionNode access;
    access.variableName = std::string(name);
    access.sourceStart = nameStart;
    skipWhitespace();
    if (peek() == ']') {
        access.kind = ExpressionNodeKind::ListDeclaration;
    } else {
        access.kind = ExpressionNodeKind::ListElement;
        access.operands.push_back(parseDisjunction());
        skipWhitespace();
        if (peek() != ']') {
            fail(position, "`]` expected after the list index");
        }
    }
    ++position;
    access.sourceEnd = position;
    return addNode(std::move(access));
}

ExpressionNodeIndex ExpressionParser::parseNumber()
{
    const std::size_t start = position;
    while (isDigit(peek())) {
        ++position;
    }
    std::optional<BigInteger> value = BigInteger::parseDecimalDigits(std::string_view(text).substr(start, position - start), false);
    if (!value) {
        fail(start, std::format("number too large ({} bits at most)", maximumIntegerBits));
    }
    if (isIdentifierStart(peek())) {
        fail(start, "a number cannot be glued to a name: write 2*n rather than 2n");
    }
    ExpressionNode literal;
    literal.kind = ExpressionNodeKind::IntegerLiteral;
    literal.valueKind = ValueKind::Integer;
    literal.literal = std::move(*value);
    literal.sourceStart = start;
    literal.sourceEnd = position;
    return addNode(std::move(literal));
}

ExpressionNodeIndex ExpressionParser::parseTextLiteral()
{
    const std::size_t start = position;
    const char quote = text[position++];
    std::string value;
    for (;;) {
        if (atEnd()) {
            fail(start, std::format("unterminated text literal: `{}` expected", quote));
        }
        const char current = text[position++];
        if (current == quote) {
            break;
        }
        if (current != '\\') {
            value += current;
            continue;
        }
        if (atEnd()) {
            fail(start, std::format("unterminated text literal: `{}` expected", quote));
        }
        const char escaped = text[position++];
        switch (escaped) {
        case 'n':
            value += '\n';
            break;
        case 't':
            value += '\t';
            break;
        case 'r':
            value += '\r';
            break;
        case '0':
            value += '\0';
            break;
        case 'x': {
            const int high = hexadecimalValue(peek());
            const int low = hexadecimalValue(peek(1));
            if (high < 0 || low < 0) {
                fail(position - 2, "\\x must be followed by two hexadecimal digits (e.g. \\x41)");
            }
            value += static_cast<char>(high * 16 + low);
            position += 2;
            break;
        }
        default:
            value += escaped;
            break;
        }
    }
    ExpressionNode literal;
    literal.kind = ExpressionNodeKind::TextLiteral;
    literal.valueKind = ValueKind::Text;
    literal.textLiteral = std::move(value);
    literal.sourceStart = start;
    literal.sourceEnd = position;
    return addNode(std::move(literal));
}

ExpressionNodeIndex ExpressionParser::addNode(ExpressionNode node)
{
    std::size_t depth = 1;
    for (const ExpressionNodeIndex operand : node.operands) {
        depth = std::max(depth, nodeDepths[operand] + 1);
    }
    if (depth > maximumExpressionDepth) {
        failOutOfLine(node.sourceStart, std::format("expression too deep ({} levels of operations at most)", maximumExpressionDepth));
    }
    nodeDepths.push_back(depth);
    tree.nodes.push_back(std::move(node));
    return static_cast<ExpressionNodeIndex>(tree.nodes.size() - 1);
}

ExpressionParser::NestingLevel::NestingLevel(ExpressionParser& parser)
    : parser(parser)
{
    if (++parser.nesting > maximumExpressionNesting + 1) {
        parser.failOutOfLine(parser.position, std::format("expression nested too deeply ({} levels at most)", maximumExpressionNesting));
    }
}

void ExpressionParser::failOutOfLine(std::size_t at, std::string message) const
{
    fail(at, std::move(message));
}

ExpressionNodeIndex ExpressionParser::combine(ExpressionNodeKind kind, ExpressionNodeIndex left, ExpressionNodeIndex right)
{
    ExpressionNode combined;
    combined.kind = kind;
    combined.operands = {left, right};
    combined.sourceStart = tree.nodes[left].sourceStart;
    combined.sourceEnd = tree.nodes[right].sourceEnd;
    return addNode(std::move(combined));
}

ExpressionNodeIndex ExpressionParser::wrap(ExpressionNodeKind kind, ExpressionNodeIndex operand, std::size_t start)
{
    ExpressionNode wrapper;
    wrapper.kind = kind;
    wrapper.operands = {operand};
    wrapper.sourceStart = start;
    wrapper.sourceEnd = tree.nodes[operand].sourceEnd;
    return addNode(std::move(wrapper));
}

void ExpressionParser::skipWhitespace()
{
    while (!atEnd() && (text[position] == ' ' || text[position] == '\t' || text[position] == '\n' || text[position] == '\r')) {
        ++position;
    }
}

char ExpressionParser::peek(std::size_t offset) const
{
    return position + offset < text.size() ? text[position + offset] : '\0';
}

bool ExpressionParser::consumeSymbol(std::string_view symbol)
{
    skipWhitespace();
    if (!text.substr(position).starts_with(symbol)) {
        return false;
    }
    position += symbol.size();
    return true;
}

bool ExpressionParser::consumeKeyword(std::string_view keyword)
{
    skipWhitespace();
    if (peekIdentifier() != keyword) {
        return false;
    }
    position += keyword.size();
    return true;
}

std::string_view ExpressionParser::peekIdentifier() const
{
    if (atEnd() || !isIdentifierStart(text[position])) {
        return {};
    }
    std::size_t end = position + 1;
    while (end < text.size() && isIdentifierContinuation(text[end])) {
        ++end;
    }
    return text.substr(position, end - position);
}

void ExpressionParser::fail(std::size_t at, std::string message) const
{
    throw ParseFailure{CompileError(source, at, std::move(message))};
}

}
