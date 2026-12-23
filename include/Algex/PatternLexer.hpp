#pragma once

#include "Algex/CharacterSet.hpp"
#include "Algex/Diagnostic.hpp"
#include "Algex/Integer.hpp"
#include "Algex/SourceSpan.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>

// The smallest pieces of a rule. An expression is read character by character; a count and a condition are read
// token by token, and spaces mean nothing in them.

namespace Algex {

// How the reading of a text stops at its first mistake: thrown by refuseSyntax, caught by parseRules.
struct SyntaxError {
    Diagnostic diagnostic;
};

[[noreturn]] void refuseSyntax(SourceSpan span, std::string message);

using CharacterOrSet = std::variant<char32_t, CharacterSet>;

// One text of one rule, and how far it has been read.
class SourceReader {
public:
    SourceReader(std::string_view textToRead, std::uint32_t ruleOfTheText, RulePart partOfTheRule);

    [[nodiscard]] bool isAtEnd() const { return position >= text.size(); }
    [[nodiscard]] bool isAt(char byte) const { return !isAtEnd() && text[position] == byte; }
    // Both are '\0' when the text ends before.
    [[nodiscard]] char currentByte() const { return isAtEnd() ? '\0' : text[position]; }
    [[nodiscard]] char byteAfterThisOne() const { return position + 1 < text.size() ? text[position + 1] : '\0'; }
    [[nodiscard]] std::size_t offset() const { return position; }
    [[nodiscard]] SourceSpan spanFrom(std::size_t begin) const { return {begin, position, rule, part}; }
    [[nodiscard]] SourceSpan spanOfNextByte() const { return {position, position + 1, rule, part}; }

    void skipBytes(std::size_t byteCount) { position += byteCount; }

    // One character of the text, which must be valid UTF-8.
    char32_t readCharacter();
    // The letters, digits and "_" that stand here; nothing when the first of them is a digit or something else.
    // Refused when there are too many of them for a name.
    std::string_view readName();
    // An escape, from its backslash: one character, or one of the sets \d \w \s \D \W \S.
    CharacterOrSet readEscape();
    // A character set, from its opening bracket to its closing one.
    CharacterSet readBracketedCharacterSet();

private:
    void refuseAnOctalNumber(std::size_t escapeBegin);
    char32_t readUnicodeEscape(std::size_t escapeBegin);
    CharacterOrSet readCharacterOrShorthand();
    // One character, one of the sets that an escape gives, or a range such as a-z.
    CharacterSet readElementOfCharacterSet();

    std::string_view text;
    std::size_t position = 0;
    std::uint32_t rule = 0;
    RulePart part = RulePart::Expression;
};

enum class TokenKind : unsigned char {
    Name,
    IntegerLiteral,
    Plus,
    Minus,
    Star,
    Percent,
    Comma,
    LeftParenthesis,
    RightParenthesis,
    RightBrace,
    Equals,
    EqualEqual,
    NotEqual,
    Less,
    LessOrEqual,
    Greater,
    GreaterOrEqual,
    And,
    Or,
    Not,
    EndOfText,
};

struct Token {
    TokenKind kind = TokenKind::EndOfText;
    SourceSpan span;
    std::string name;
    Integer integerValue = 0;
};

// The tokens of a count go from the character after its opening brace to its closing brace, and those of a condition to
// the end of its text.
enum class TokensOf : unsigned char {
    Count,
    Condition,
};

// Reads the tokens one after the other, no further than it is asked to: a mistake is met where it stands, once what
// comes before it was found right. The source reader stands after the current token.
class TokenReader {
public:
    TokenReader(SourceReader& sourceReader, TokensOf whatIsRead);

    [[nodiscard]] const Token& current() const { return currentToken; }
    // The current token, whose place the next one takes. The last token, the closing brace of a count or the end of a
    // condition, is never left behind: what follows it is that token again.
    Token take();

private:
    [[nodiscard]] bool isAtTheLastToken() const { return currentToken.kind == (isReadingACount ? TokenKind::RightBrace : TokenKind::EndOfText); }
    [[nodiscard]] std::string_view nameOfWhatIsRead() const { return isReadingACount ? "a count" : "a condition"; }

    void skipSpaces();
    [[nodiscard]] Token tokenFrom(std::size_t tokenBegin, TokenKind kind) const;
    [[nodiscard]] Token nameToken(std::size_t tokenBegin, std::string_view name) const;
    Token operatorToken(TokenKind kind, std::size_t byteCount);
    Token readNextToken();
    Token readIntegerLiteral();
    Token readOperator();
    void refuseAComparatorWrittenBackwards();
    [[noreturn]] void refuseTheSignOfAConnective(std::string_view advice);
    [[noreturn]] void refuseTheCharacterHere();

    SourceReader& reader;
    bool isReadingACount = false;
    Token currentToken;
};

// How a token kind is named in an error message: "`and`", "a name", "the end of the condition"…
[[nodiscard]] std::string_view describeTokenKind(TokenKind kind);

[[nodiscard]] constexpr bool isAsciiLetter(char byte)
{
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z');
}

[[nodiscard]] constexpr bool isAsciiDigit(char byte)
{
    return byte >= '0' && byte <= '9';
}

[[nodiscard]] constexpr bool isNameCharacter(char byte)
{
    return isAsciiLetter(byte) || isAsciiDigit(byte) || byte == '_';
}

}
