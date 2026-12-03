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

struct FunctionSignature {
    std::string_view name;
    ExpressionFunction function;
    std::size_t minimumArity;
    std::size_t maximumArity;
    ValueKind resultKind;
};

constexpr std::array functionSignatures{
    FunctionSignature{"min", ExpressionFunction::Minimum, 1, 16, ValueKind::Integer},
    FunctionSignature{"max", ExpressionFunction::Maximum, 1, 16, ValueKind::Integer},
    FunctionSignature{"abs", ExpressionFunction::Absolute, 1, 1, ValueKind::Integer},
    FunctionSignature{"gcd", ExpressionFunction::GreatestCommonDivisor, 2, 16, ValueKind::Integer},
    FunctionSignature{"isPrime", ExpressionFunction::IsPrime, 1, 1, ValueKind::Boolean},
};

constexpr std::array<std::string_view, 3> operatorKeywords{"and", "or", "not"};

std::string_view describeKind(ValueKind kind)
{
    return kind == ValueKind::Integer ? "an integer" : "a true/false condition";
}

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
        if (candidate.kind == ExpressionNodeKind::Variable && std::ranges::find(names, candidate.variableName) == names.end()) {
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
    return std::ranges::none_of(nodes, [](const ExpressionNode& candidate) { return candidate.kind == ExpressionNodeKind::Variable; });
}

ExpressionParser::ExpressionParser(std::string_view text, std::size_t startPosition, ErrorSource source)
    : text(text)
    , position(startPosition)
    , source(source)
{
    tree.source = source;
}

std::expected<ExpressionTree, CompileError> ExpressionParser::parseIntegerExpression()
{
    return parseExpecting(ValueKind::Integer);
}

std::expected<ExpressionTree, CompileError> ExpressionParser::parseCondition()
{
    return parseExpecting(ValueKind::Boolean);
}

std::expected<ExpressionTree, CompileError> ExpressionParser::parseExpecting(ValueKind expectedKind)
{
    try {
        skipWhitespace();
        const ExpressionNodeIndex root = parseDisjunction();
        if (tree.nodes[root].valueKind != expectedKind) {
            fail(tree.nodes[root].sourceStart,
                expectedKind == ValueKind::Integer ? "an integer expression is expected here (e.g. 2*n+1)"
                                                   : "a condition is expected here (e.g. p == n + m)");
        }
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
    ExpressionNodeIndex left = parseConjunction();
    while (consumeSymbol("||") || consumeKeyword("or")) {
        const ExpressionNodeIndex right = parseConjunction();
        requireKind(left, ValueKind::Boolean, "`or`");
        requireKind(right, ValueKind::Boolean, "`or`");
        left = combine(ExpressionNodeKind::LogicalOr, ValueKind::Boolean, left, right);
    }
    return left;
}

ExpressionNodeIndex ExpressionParser::parseConjunction()
{
    ExpressionNodeIndex left = parseNegation();
    while (consumeSymbol("&&") || consumeKeyword("and")) {
        const ExpressionNodeIndex right = parseNegation();
        requireKind(left, ValueKind::Boolean, "`and`");
        requireKind(right, ValueKind::Boolean, "`and`");
        left = combine(ExpressionNodeKind::LogicalAnd, ValueKind::Boolean, left, right);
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
    const ExpressionNodeIndex operand = parseNegation();
    requireKind(operand, ValueKind::Boolean, "`not`");
    ExpressionNode negation;
    negation.kind = ExpressionNodeKind::LogicalNot;
    negation.valueKind = ValueKind::Boolean;
    negation.operands = {operand};
    negation.sourceStart = start;
    negation.sourceEnd = tree.nodes[operand].sourceEnd;
    return addNode(std::move(negation));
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
        const bool isEquality = kind == ExpressionNodeKind::Equal || kind == ExpressionNodeKind::NotEqual;
        if (isEquality) {
            requireKind(operand, tree.nodes[previous].valueKind, "an equality comparison");
        } else {
            requireKind(previous, ValueKind::Integer, "an ordering comparison");
            requireKind(operand, ValueKind::Integer, "an ordering comparison");
        }
        const ExpressionNodeIndex comparison = combine(kind, ValueKind::Boolean, previous, operand);
        chain = chain ? combine(ExpressionNodeKind::LogicalAnd, ValueKind::Boolean, *chain, comparison) : comparison;
        previous = operand;
    }
    return *chain;
}

ExpressionNodeIndex ExpressionParser::parseSum()
{
    ExpressionNodeIndex left = parseProduct();
    for (;;) {
        ExpressionNodeKind kind;
        if (consumeSymbol("+")) {
            kind = ExpressionNodeKind::Addition;
        } else if (consumeSymbol("-")) {
            kind = ExpressionNodeKind::Subtraction;
        } else {
            return left;
        }
        const ExpressionNodeIndex right = parseProduct();
        requireKind(left, ValueKind::Integer, "addition and subtraction");
        requireKind(right, ValueKind::Integer, "addition and subtraction");
        left = combine(kind, ValueKind::Integer, left, right);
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
        const ExpressionNodeIndex right = parseSignedFactor();
        requireKind(left, ValueKind::Integer, "multiplication, division and modulo");
        requireKind(right, ValueKind::Integer, "multiplication, division and modulo");
        left = combine(kind, ValueKind::Integer, left, right);
    }
}

ExpressionNodeIndex ExpressionParser::parseSignedFactor()
{
    skipWhitespace();
    const std::size_t start = position;
    if (consumeSymbol("+")) {
        const ExpressionNodeIndex operand = parseSignedFactor();
        requireKind(operand, ValueKind::Integer, "the `+` sign");
        return operand;
    }
    if (!consumeSymbol("-")) {
        return parsePower();
    }
    const ExpressionNodeIndex operand = parseSignedFactor();
    requireKind(operand, ValueKind::Integer, "the `-` sign");
    ExpressionNode negation;
    negation.kind = ExpressionNodeKind::Negation;
    negation.valueKind = ValueKind::Integer;
    negation.operands = {operand};
    negation.sourceStart = start;
    negation.sourceEnd = tree.nodes[operand].sourceEnd;
    return addNode(std::move(negation));
}

ExpressionNodeIndex ExpressionParser::parsePower()
{
    const ExpressionNodeIndex base = parsePrimary();
    if (!consumeSymbol("^") && !consumeSymbol("**")) {
        return base;
    }
    const ExpressionNodeIndex exponent = parseSignedFactor();
    requireKind(base, ValueKind::Integer, "the power operator `^`");
    requireKind(exponent, ValueKind::Integer, "the power operator `^`");
    return combine(ExpressionNodeKind::Power, ValueKind::Integer, base, exponent);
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
    if (current == '(') {
        ++position;
        const ExpressionNodeIndex inner = parseDisjunction();
        skipWhitespace();
        if (peek() != ')') {
            fail(position, "`)` expected");
        }
        ++position;
        tree.nodes[inner].sourceStart = start;
        tree.nodes[inner].sourceEnd = position;
        return inner;
    }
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
    ExpressionNode variable;
    variable.kind = ExpressionNodeKind::Variable;
    variable.valueKind = ValueKind::Integer;
    variable.variableName = std::string(name);
    variable.sourceStart = start;
    variable.sourceEnd = start + name.size();
    return addNode(std::move(variable));
}

ExpressionNodeIndex ExpressionParser::parseFunctionCall(std::string_view name, std::size_t nameStart)
{
    const auto signature = std::ranges::find(functionSignatures, name, &FunctionSignature::name);
    if (signature == functionSignatures.end()) {
        fail(nameStart, std::format("unknown function `{}` (available: min, max, abs, gcd, isPrime)", name));
    }
    ++position;
    ExpressionNode call;
    call.kind = ExpressionNodeKind::FunctionCall;
    call.valueKind = signature->resultKind;
    call.function = signature->function;
    skipWhitespace();
    if (peek() != ')') {
        for (;;) {
            const ExpressionNodeIndex argument = parseDisjunction();
            requireKind(argument, ValueKind::Integer, std::format("the function {}()", name));
            call.operands.push_back(argument);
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

ExpressionNodeIndex ExpressionParser::parseNumber()
{
    const std::size_t start = position;
    Integer value = 0;
    while (isDigit(peek())) {
        const Integer digit = peek() - '0';
        if (__builtin_mul_overflow(value, Integer{10}, &value) || __builtin_add_overflow(value, digit, &value)) {
            fail(start, "number too large (limit: 2^63 - 1)");
        }
        ++position;
    }
    if (isIdentifierStart(peek())) {
        fail(start, "a number cannot be glued to a name: write 2*n rather than 2n");
    }
    ExpressionNode literal;
    literal.kind = ExpressionNodeKind::IntegerLiteral;
    literal.valueKind = ValueKind::Integer;
    literal.literal = value;
    literal.sourceStart = start;
    literal.sourceEnd = position;
    return addNode(std::move(literal));
}

ExpressionNodeIndex ExpressionParser::addNode(ExpressionNode node)
{
    tree.nodes.push_back(std::move(node));
    return static_cast<ExpressionNodeIndex>(tree.nodes.size() - 1);
}

ExpressionNodeIndex ExpressionParser::combine(ExpressionNodeKind kind, ValueKind resultKind, ExpressionNodeIndex left, ExpressionNodeIndex right)
{
    ExpressionNode combined;
    combined.kind = kind;
    combined.valueKind = resultKind;
    combined.operands = {left, right};
    combined.sourceStart = tree.nodes[left].sourceStart;
    combined.sourceEnd = tree.nodes[right].sourceEnd;
    return addNode(std::move(combined));
}

void ExpressionParser::requireKind(ExpressionNodeIndex operand, ValueKind expectedKind, std::string_view context) const
{
    if (tree.nodes[operand].valueKind != expectedKind) {
        fail(tree.nodes[operand].sourceStart, std::format("{} expects {}", context, describeKind(expectedKind)));
    }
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
