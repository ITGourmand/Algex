#pragma once

#include "Algex/Base.hpp"
#include "Algex/BigInteger.hpp"
#include "Algex/CompileError.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

enum class ExpressionNodeKind : unsigned char {
    IntegerLiteral,
    BooleanLiteral,
    TextLiteral,
    Variable,
    Negation,
    UnaryPlus,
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
    ListElement,
    ListDeclaration,
};

enum class ExpressionFunction : unsigned char {
    Minimum,
    Maximum,
    Absolute,
    GreatestCommonDivisor,
    IsPrime,
    Length,
    Upper,
    Lower,
    Reverse,
    ToInteger,
    ToText,
    ToHexadecimalText,
    Substring,
    Contains,
    StartsWith,
    EndsWith,
    Count,
    Sum,
};

enum class ValueKind : unsigned char {
    Unknown,
    Integer,
    Boolean,
    Text,
    IntegerList,
    TextList,
};

using ExpressionNodeIndex = std::uint32_t;

struct ExpressionNode {
    ExpressionNodeKind kind = ExpressionNodeKind::IntegerLiteral;
    ValueKind valueKind = ValueKind::Unknown;
    ExpressionFunction function = ExpressionFunction::Minimum;
    BigInteger literal;
    std::string variableName;
    std::string textLiteral;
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
    [[nodiscard]] bool isListDeclaration() const { return rootNode().kind == ExpressionNodeKind::ListDeclaration; }
    [[nodiscard]] bool isConstant() const;
};

struct FunctionSignature {
    std::string_view name;
    ExpressionFunction function;
    std::size_t minimumArity;
    std::size_t maximumArity;
};

[[nodiscard]] const FunctionSignature& signatureOf(ExpressionFunction function);

class ExpressionParser {
public:
    ExpressionParser(std::string_view text, std::size_t startPosition, ErrorSource source);

    [[nodiscard]] std::expected<ExpressionTree, CompileError> parse();
    [[nodiscard]] std::size_t endPosition() const { return position; }

private:
    struct ParseFailure {
        CompileError error;
    };

    ExpressionNodeIndex parseDisjunction();
    ExpressionNodeIndex parseConjunction();
    ExpressionNodeIndex parseNegation();
    ExpressionNodeIndex parseComparisonChain();
    ExpressionNodeIndex parseSum();
    ExpressionNodeIndex parseProduct();
    ExpressionNodeIndex parseSignedFactor();
    ExpressionNodeIndex parsePower();
    ExpressionNodeIndex parsePrimary();
    [[gnu::noinline]] ExpressionNodeIndex parseNamedPrimary();
    ExpressionNodeIndex parseFunctionCall(std::string_view name, std::size_t nameStart);
    ExpressionNodeIndex parseListAccess(std::string_view name, std::size_t nameStart);
    [[gnu::noinline]] ExpressionNodeIndex parseNumber();
    [[gnu::noinline]] ExpressionNodeIndex parseTextLiteral();

    class NestingLevel {
    public:
        explicit NestingLevel(ExpressionParser& parser);
        ~NestingLevel() { --parser.nesting; }
        NestingLevel(const NestingLevel&) = delete;
        NestingLevel& operator=(const NestingLevel&) = delete;

    private:
        ExpressionParser& parser;
    };

    [[gnu::noinline]] ExpressionNodeIndex addNode(ExpressionNode node);
    [[noreturn, gnu::noinline, gnu::cold]] void failOutOfLine(std::size_t at, std::string message) const;
    ExpressionNodeIndex combine(ExpressionNodeKind kind, ExpressionNodeIndex left, ExpressionNodeIndex right);
    ExpressionNodeIndex wrap(ExpressionNodeKind kind, ExpressionNodeIndex operand, std::size_t start);

    void skipWhitespace();
    [[nodiscard]] bool atEnd() const { return position >= text.size(); }
    [[nodiscard]] char peek(std::size_t offset = 0) const;
    bool consumeSymbol(std::string_view symbol);
    bool consumeKeyword(std::string_view keyword);
    [[nodiscard]] std::string_view peekIdentifier() const;
    [[noreturn, gnu::noinline, gnu::cold]] void fail(std::size_t at, std::string message) const;

    std::string_view text;
    std::size_t position;
    ErrorSource source;
    ExpressionTree tree;
    std::vector<std::size_t> nodeDepths;
    std::size_t nesting = 0;
};

}
