#pragma once

#include "Algex/Base.hpp"
#include "Algex/ByteSet.hpp"
#include "Algex/CompileError.hpp"
#include "Algex/ExpressionSyntax.hpp"
#include "Algex/Unicode.hpp"
#include "Algex/VariableTable.hpp"

#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

enum class PatternNodeKind : unsigned char {
    Empty,
    Literal,
    ByteClass,
    CodePointClass,
    Sequence,
    Alternation,
    Group,
    Repetition,
    BackReference,
    Anchor,
    LookAround,
    AtomicGroup,
    Condition,
    ExpressionReference,
    SubroutineCall,
    ListPop,
};

enum class AnchorKind : unsigned char {
    StartOfText,
    EndOfText,
    EndOfTextOrFinalNewline,
    StartOfLine,
    EndOfLine,
    WordBoundary,
    NotWordBoundary,
    UnicodeWordBoundary,
    NotUnicodeWordBoundary,
};

enum class LookAroundKind : unsigned char {
    PositiveLookAhead,
    NegativeLookAhead,
    PositiveLookBehind,
    NegativeLookBehind,
};

enum class RepetitionMode : unsigned char {
    Greedy,
    Lazy,
    Possessive,
};

struct RepetitionBound {
    enum class Kind : unsigned char {
        Constant,
        Unbounded,
        Expression,
    };

    Kind kind = Kind::Constant;
    Integer constant = 0;
    std::uint32_t expressionIndex = 0;
};

struct RepetitionSyntax {
    RepetitionBound minimum;
    RepetitionBound maximum;
    bool exactForm = false;
    RepetitionMode mode = RepetitionMode::Greedy;
};

struct PatternNode {
    PatternNodeKind kind = PatternNodeKind::Empty;
    std::size_t sourceStart = 0;
    std::size_t sourceEnd = 0;
    std::string literalBytes;
    bool caseInsensitive = false;
    ByteSet byteSet;
    CodePointSet codePoints;
    std::vector<NodeIndex> children;
    std::uint32_t captureGroup = 0;
    std::string referencedGroupName;
    AnchorKind anchor = AnchorKind::StartOfText;
    LookAroundKind lookAround = LookAroundKind::PositiveLookAhead;
    RepetitionSyntax repetition;
    std::uint32_t expressionIndex = 0;
    std::optional<CaptureConversion> declaredConversion;
    bool capturesIntoList = false;
};

enum class ExpressionRole : unsigned char {
    RepetitionBound,
    Condition,
    MatchedValue,
};

struct EmbeddedExpression {
    ExpressionTree tree;
    ExpressionRole role = ExpressionRole::Condition;
};

struct PatternSyntax {
    std::vector<PatternNode> nodes;
    NodeIndex root = 0;
    NodeIndex patternRoot = 0;
    std::uint32_t captureGroupCount = 0;
    std::vector<std::string> captureGroupNames{""};
    std::vector<EmbeddedExpression> expressions;
    bool textInCodePoints = false;

    std::uint32_t addExpression(ExpressionTree tree, ExpressionRole role);

    [[nodiscard]] const PatternNode& node(NodeIndex index) const { return nodes[index]; }
    NodeIndex addNode(PatternNode node);
};

class PatternParser {
public:
    PatternParser(std::string_view patternText, PatternOptions options);

    [[nodiscard]] std::expected<PatternSyntax, CompileError> parse();

    static std::expected<void, CompileError> attachExternalCondition(PatternSyntax& syntax, std::string_view conditionText);

private:
    struct ParseFailure {
        CompileError error;
    };

    struct ActiveFlags {
        bool caseInsensitive = false;
        bool multiline = false;
        bool dotMatchesNewline = false;
        bool extendedSyntax = false;
        bool unicode = false;
    };

    struct GroupOpening {
        PatternNodeKind kind = PatternNodeKind::Group;
        LookAroundKind lookAround = LookAroundKind::PositiveLookAhead;
        std::uint32_t captureGroup = 0;
        bool capturesIntoList = false;
        std::optional<CaptureConversion> declaredConversion;
        ActiveFlags flags;
        std::string referencedGroupName;
    };

    enum class GroupOpeningOutcome : unsigned char {
        ScopedGroup,
        FlagChange,
        OtherConstruct,
    };

    NodeIndex parseAlternation();
    [[noreturn, gnu::noinline, gnu::cold]] void failNestedTooDeeply() const;
    [[noreturn, gnu::noinline, gnu::cold]] void failUnclosedGroup(std::size_t start) const;
    NodeIndex parseSequence();
    std::optional<NodeIndex> parseAtom();
    [[gnu::noinline]] NodeIndex parseSimpleAtom();
    NodeIndex parseParenthesizedConstruct(std::size_t start);
    [[gnu::noinline]] GroupOpeningOutcome readGroupOpening(std::size_t start, GroupOpening& opening);
    [[gnu::noinline]] GroupOpeningOutcome readFlagConstruct(std::size_t start, GroupOpening& opening);
    [[gnu::noinline]] NodeIndex parseUnscopedParenthesizedConstruct(std::size_t start);
    [[gnu::noinline]] NodeIndex addGroupNode(GroupOpening& opening, NodeIndex inner, std::size_t start);
    [[gnu::noinline]] NodeIndex addCompositeNode(PatternNodeKind kind, std::vector<NodeIndex> children, std::size_t start);
    [[gnu::noinline]] void appendSequenceElement(std::vector<NodeIndex>& elements, NodeIndex element);
    NodeIndex parseConditionConstruct(std::size_t start);
    NodeIndex parseExpressionReference(std::size_t start);
    NodeIndex parseSubroutineCall(std::size_t start);
    ExpressionTree parseEmbeddedExpression(std::string_view closingContext);
    NodeIndex parseEscapeAtom(std::size_t start);
    NodeIndex parseBracketClass(std::size_t start);

    struct ClassElement {
        bool isSet = false;
        ByteSet set;
        unsigned char byte = 0;
    };

    struct CodePointClassElement {
        bool isSet = false;
        CodePointSet set;
        char32_t codePoint = 0;
    };

    ClassElement parseClassElement();
    NodeIndex parseUnicodeBracketClass(std::size_t start, bool negated);
    CodePointClassElement parseUnicodeClassElement();
    unsigned char parseHexadecimalByte(std::size_t escapeStart);
    std::optional<char32_t> parseCodePointEscape(char escaped, std::size_t escapeStart);
    struct UnicodeShorthand {
        CodePointSet positiveSet;
        bool negated = false;
    };

    std::optional<UnicodeShorthand> parseUnicodeShorthand(char escaped, std::size_t escapeStart);
    CodePointSet parseUnicodePropertyName(std::size_t escapeStart, bool& negated);
    char32_t decodePatternCodePoint(std::size_t start);
    std::string parseGroupName(char terminator);
    std::string parseCaptureGroupName();
    std::string readGroupName();
    std::optional<CaptureConversion> parseCaptureConversion();
    NodeIndex applyQuantifiers(NodeIndex atom);
    std::optional<RepetitionSyntax> parseQuantifier();
    RepetitionSyntax parseBraceQuantifier();
    RepetitionBound parseBraceBound();
    void resolveBackReferences();
    void resolveSubroutineCalls();

    NodeIndex addNode(PatternNode node);
    NodeIndex makeLiteral(unsigned char byte, std::size_t start);
    NodeIndex makeByteClass(ByteSet set, std::size_t start);
    NodeIndex makeCodePointLiteral(char32_t codePoint, std::size_t start);
    NodeIndex makeCodePointClass(const CodePointSet& set, std::size_t start);
    NodeIndex makeUnicodeShorthandClass(const UnicodeShorthand& shorthand, std::size_t start);
    NodeIndex makeAnchor(AnchorKind anchor, std::size_t start);
    void skipIgnorableWhitespace();
    void skipSpaces();
    [[nodiscard]] bool atEnd() const { return position >= pattern.size(); }
    [[nodiscard]] bool isAt(char expected) const { return !atEnd() && pattern[position] == expected; }
    [[nodiscard]] char peek(std::size_t offset = 0) const;
    bool consume(std::string_view expected);
    [[noreturn, gnu::noinline, gnu::cold]] void fail(std::size_t at, std::string message) const;

    std::string_view pattern;
    std::size_t position = 0;
    std::size_t groupNesting = 0;
    ActiveFlags flags;
    PatternSyntax syntax;
};

}
