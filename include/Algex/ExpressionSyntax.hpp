#pragma once

#include "Algex/Base.hpp"
#include "Algex/CompileError.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

enum class ExpressionNodeKind : unsigned char {
    IntegerLiteral,
    BooleanLiteral,
    Variable,
    Negation,
    LogicalNot,
    Addition,
    Subtraction,
    Multiplication,
    Division,
    Modulo,
    Power,
    Equal,
    NotEqual,
    Less,
    LessOrEqual,
    Greater,
    GreaterOrEqual,
    LogicalAnd,
    LogicalOr,
    FunctionCall,
};

enum class ExpressionFunction : unsigned char {
    Minimum,
    Maximum,
    Absolute,
    GreatestCommonDivisor,
    IsPrime,
};

enum class ValueKind : unsigned char {
    Integer,
    Boolean,
};

using ExpressionNodeIndex = std::uint32_t;

struct ExpressionNode {
    ExpressionNodeKind kind = ExpressionNodeKind::IntegerLiteral;
    ValueKind valueKind = ValueKind::Integer;
    ExpressionFunction function = ExpressionFunction::Minimum;
    Integer literal = 0;
    std::string variableName;
    std::vector<ExpressionNodeIndex> operands;
    std::size_t sourceStart = 0;
    std::size_t sourceEnd = 0;
};

struct ExpressionTree {
    std::vector<ExpressionNode> nodes;
    ExpressionNodeIndex root = 0;
    std::string sourceText;
    std::size_t sourceOffset = 0;
    ErrorSource source = ErrorSource::Pattern;

    [[nodiscard]] const ExpressionNode& node(ExpressionNodeIndex index) const { return nodes[index]; }
    [[nodiscard]] const ExpressionNode& rootNode() const { return nodes[root]; }
    [[nodiscard]] std::string_view textOf(ExpressionNodeIndex index) const;
    [[nodiscard]] std::vector<std::string> variableNames() const;
    [[nodiscard]] std::vector<ExpressionNodeIndex> topLevelConjuncts() const;
    [[nodiscard]] bool isSingleVariable() const;
    [[nodiscard]] bool isConstant() const;
};

class ExpressionParser {
public:
    ExpressionParser(std::string_view text, std::size_t startPosition, ErrorSource source);

    [[nodiscard]] std::expected<ExpressionTree, CompileError> parseIntegerExpression();
    [[nodiscard]] std::expected<ExpressionTree, CompileError> parseCondition();
    [[nodiscard]] std::size_t endPosition() const { return position; }

private:
    struct ParseFailure {
        CompileError error;
    };

    std::expected<ExpressionTree, CompileError> parseExpecting(ValueKind expectedKind);

    ExpressionNodeIndex parseDisjunction();
    ExpressionNodeIndex parseConjunction();
    ExpressionNodeIndex parseNegation();
    ExpressionNodeIndex parseComparisonChain();
    ExpressionNodeIndex parseSum();
    ExpressionNodeIndex parseProduct();
    ExpressionNodeIndex parseSignedFactor();
    ExpressionNodeIndex parsePower();
    ExpressionNodeIndex parsePrimary();
    ExpressionNodeIndex parseFunctionCall(std::string_view name, std::size_t nameStart);
    ExpressionNodeIndex parseNumber();

    ExpressionNodeIndex addNode(ExpressionNode node);
    ExpressionNodeIndex combine(ExpressionNodeKind kind, ValueKind resultKind, ExpressionNodeIndex left, ExpressionNodeIndex right);
    void requireKind(ExpressionNodeIndex operand, ValueKind expectedKind, std::string_view context) const;

    void skipWhitespace();
    [[nodiscard]] bool atEnd() const { return position >= text.size(); }
    [[nodiscard]] char peek(std::size_t offset = 0) const;
    bool consumeSymbol(std::string_view symbol);
    bool consumeKeyword(std::string_view keyword);
    [[nodiscard]] std::string_view peekIdentifier() const;
    [[noreturn]] void fail(std::size_t at, std::string message) const;

    std::string_view text;
    std::size_t position;
    ErrorSource source;
    ExpressionTree tree;
};

}
