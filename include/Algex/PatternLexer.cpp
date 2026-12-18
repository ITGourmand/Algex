#include "Algex/PatternLexer.hpp"

#include "Algex/Utf8.hpp"

#include <cstddef>
#include <expected>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

namespace {

struct LexicalError {
    Diagnostic diagnostic;
};

using CharacterOrSet = std::variant<char32_t, CharacterSet>;

constexpr bool isAsciiLetter(char byte)
{
    return (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z');
}

constexpr bool isAsciiDigit(char byte)
{
    return byte >= '0' && byte <= '9';
}

constexpr bool isAsciiPunctuation(char byte)
{
    return (byte >= '!' && byte <= '/') || (byte >= ':' && byte <= '@') || (byte >= '[' && byte <= '`') || (byte >= '{' && byte <= '~');
}

constexpr bool isLineBreak(char byte)
{
    return byte == '\n' || byte == '\r';
}

constexpr std::optional<unsigned> hexadecimalDigitValue(char byte)
{
    if (isAsciiDigit(byte)) {
        return static_cast<unsigned>(byte - '0');
    }
    if (byte >= 'a' && byte <= 'f') {
        return static_cast<unsigned>(byte - 'a' + 10);
    }
    if (byte >= 'A' && byte <= 'F') {
        return static_cast<unsigned>(byte - 'A' + 10);
    }
    return std::nullopt;
}

CharacterSet asciiDigits()
{
    return CharacterSet::ofRange(U'0', U'9');
}

CharacterSet asciiWordCharacters()
{
    CharacterSet set = CharacterSet::ofRange(U'a', U'z');
    set.insert(CharacterSet::ofRange(U'A', U'Z'));
    set.insert(asciiDigits());
    set.insert(CharacterSet::ofCharacter(U'_'));
    return set;
}

CharacterSet asciiSpaces()
{
    CharacterSet set = CharacterSet::ofRange(U'\t', U'\r');
    set.insert(CharacterSet::ofCharacter(U' '));
    return set;
}

class Lexer {
public:
    explicit Lexer(std::string_view patternSource)
        : source(patternSource)
    {
    }

    std::vector<Token> tokenize()
    {
        std::vector<Token> tokens;
        do {
            skipSpacesAndComments();
            tokens.push_back(readToken());
        } while (tokens.back().kind != TokenKind::EndOfSource);
        return tokens;
    }

private:
    [[noreturn]] void refuse(std::size_t spanBegin, std::size_t spanEnd, std::string message) const
    {
        throw LexicalError{{{spanBegin, spanEnd}, std::move(message)}};
    }

    [[nodiscard]] bool isAtEnd() const { return position >= source.size(); }
    [[nodiscard]] bool isAt(char byte) const { return !isAtEnd() && source[position] == byte; }
    [[nodiscard]] bool isAtEndOfLine() const { return isAtEnd() || isLineBreak(source[position]); }

    void skipSpacesAndComments()
    {
        while (!isAtEnd()) {
            const char byte = source[position];
            if (byte == '#') {
                while (!isAtEndOfLine()) {
                    ++position;
                }
            } else if (byte == ' ' || byte == '\t' || isLineBreak(byte)) {
                ++position;
            } else {
                return;
            }
        }
    }

    char32_t readCharacter()
    {
        const std::optional<DecodedCharacter> decoded = decodeUtf8CharacterAt(source, position);
        if (!decoded) {
            refuse(position, position + 1, "the pattern is not valid UTF-8 here");
        }
        position += decoded->byteCount;
        return decoded->character;
    }

    Token tokenFrom(std::size_t tokenBegin, TokenKind kind) const
    {
        Token token;
        token.kind = kind;
        token.span = {tokenBegin, position};
        return token;
    }

    Token operatorToken(TokenKind kind, std::size_t byteCount)
    {
        const std::size_t tokenBegin = position;
        position += byteCount;
        return tokenFrom(tokenBegin, kind);
    }

    Token characterSetToken(std::size_t tokenBegin, CharacterSet characterSet) const
    {
        Token token = tokenFrom(tokenBegin, TokenKind::CharacterSetLiteral);
        token.characterSet = std::move(characterSet);
        return token;
    }

    Token readToken()
    {
        if (isAtEnd()) {
            return tokenFrom(position, TokenKind::EndOfSource);
        }
        const char byte = source[position];
        const bool isFollowedByEquals = position + 1 < source.size() && source[position + 1] == '=';
        if (isAsciiLetter(byte) || byte == '_') {
            return readIdentifierOrKeyword();
        }
        if (isAsciiDigit(byte)) {
            return readIntegerLiteral();
        }
        switch (byte) {
        case '\'': return readQuotedText();
        case '[': return readBracketedCharacterSet();
        case '\\': return readCharacterSetShorthand();
        case '.': return readDot();
        case '|': return operatorToken(TokenKind::Bar, 1);
        case '*': return operatorToken(TokenKind::Star, 1);
        case '+': return operatorToken(TokenKind::Plus, 1);
        case '-': return operatorToken(TokenKind::Minus, 1);
        case '?': return operatorToken(TokenKind::QuestionMark, 1);
        case '%': return operatorToken(TokenKind::Percent, 1);
        case ',': return operatorToken(TokenKind::Comma, 1);
        case '(': return operatorToken(TokenKind::LeftParenthesis, 1);
        case ')': return operatorToken(TokenKind::RightParenthesis, 1);
        case '{': return operatorToken(TokenKind::LeftBrace, 1);
        case '}': return operatorToken(TokenKind::RightBrace, 1);
        case '=': return isFollowedByEquals ? operatorToken(TokenKind::EqualEqual, 2) : operatorToken(TokenKind::Equals, 1);
        case '<': return isFollowedByEquals ? operatorToken(TokenKind::LessOrEqual, 2) : operatorToken(TokenKind::Less, 1);
        case '>': return isFollowedByEquals ? operatorToken(TokenKind::GreaterOrEqual, 2) : operatorToken(TokenKind::Greater, 1);
        case '!':
            if (isFollowedByEquals) {
                return operatorToken(TokenKind::NotEqual, 2);
            }
            refuse(position, position + 1, "`!` is only part of `!=`; write `not` to negate a condition");
        default: break;
        }
        const std::size_t characterBegin = position;
        const char32_t character = readCharacter();
        std::string shown;
        appendCharacterWithEscapes(shown, character, U'\0');
        refuse(characterBegin, position, std::format("unexpected character {}; a text to match goes between quotes", shown));
    }

    Token readDot()
    {
        const std::size_t tokenBegin = position;
        ++position;
        return characterSetToken(tokenBegin, CharacterSet::everyCharacter());
    }

    Token readIdentifierOrKeyword()
    {
        const std::size_t tokenBegin = position;
        while (!isAtEnd() && (isAsciiLetter(source[position]) || isAsciiDigit(source[position]) || source[position] == '_')) {
            ++position;
        }
        const std::string_view word = source.substr(tokenBegin, position - tokenBegin);
        if (word == "where") {
            return tokenFrom(tokenBegin, TokenKind::Where);
        }
        if (word == "and") {
            return tokenFrom(tokenBegin, TokenKind::And);
        }
        if (word == "or") {
            return tokenFrom(tokenBegin, TokenKind::Or);
        }
        if (word == "not") {
            return tokenFrom(tokenBegin, TokenKind::Not);
        }
        Token token = tokenFrom(tokenBegin, TokenKind::Identifier);
        token.identifier = word;
        return token;
    }

    Token readIntegerLiteral()
    {
        const std::size_t tokenBegin = position;
        std::optional<Integer> value = 0;
        while (!isAtEnd() && isAsciiDigit(source[position])) {
            if (value) {
                value = productWithoutOverflow(*value, 10);
            }
            if (value) {
                value = sumWithoutOverflow(*value, source[position] - '0');
            }
            ++position;
        }
        if (!value) {
            refuse(tokenBegin, position, "this integer is too large");
        }
        Token token = tokenFrom(tokenBegin, TokenKind::IntegerLiteral);
        token.integerValue = *value;
        return token;
    }

    // The position is on the backslash.
    CharacterOrSet readEscape()
    {
        const std::size_t escapeBegin = position;
        ++position;
        if (isAtEnd()) {
            refuse(escapeBegin, position, "a backslash must be followed by the character it escapes");
        }
        const char escaped = source[position];
        switch (escaped) {
        case 'n': ++position; return U'\n';
        case 'r': ++position; return U'\r';
        case 't': ++position; return U'\t';
        case '0': ++position; return U'\0';
        case 'd': ++position; return asciiDigits();
        case 'w': ++position; return asciiWordCharacters();
        case 's': ++position; return asciiSpaces();
        case 'u': ++position; return readUnicodeEscape(escapeBegin);
        default: break;
        }
        if (isAsciiPunctuation(escaped)) {
            ++position;
            return static_cast<char32_t>(escaped);
        }
        readCharacter();
        refuse(escapeBegin, position, std::format("unknown escape {}; the escapes are \\n \\r \\t \\0 \\u{{…}} \\d \\w \\s and a backslash before a punctuation character",
            source.substr(escapeBegin, position - escapeBegin)));
    }

    // The position is after "\u".
    char32_t readUnicodeEscape(std::size_t escapeBegin)
    {
        constexpr std::string_view expectation = "\\u must be followed by a character number in braces, such as \\u{E9}";
        if (!isAt('{')) {
            refuse(escapeBegin, position, std::string(expectation));
        }
        ++position;
        char32_t character = 0;
        std::size_t digitCount = 0;
        while (!isAtEnd() && hexadecimalDigitValue(source[position])) {
            if (++digitCount > 6) {
                refuse(escapeBegin, position + 1, "a character number has at most six hexadecimal digits");
            }
            character = character * 16 + *hexadecimalDigitValue(source[position]);
            ++position;
        }
        if (digitCount == 0 || !isAt('}')) {
            refuse(escapeBegin, position, std::string(expectation));
        }
        ++position;
        if (!isUnicodeScalarValue(character)) {
            refuse(escapeBegin, position, "this is not a Unicode character: the numbers go from 0 to 10FFFF, without D800 to DFFF");
        }
        return character;
    }

    Token readQuotedText()
    {
        const std::size_t tokenBegin = position;
        ++position;
        std::u32string characters;
        while (!isAt('\'')) {
            if (isAtEndOfLine()) {
                refuse(tokenBegin, position, "this quoted text is not closed; write \\n for a line break and \\' for a quote");
            }
            if (isAt('\\')) {
                const std::size_t escapeBegin = position;
                const CharacterOrSet escaped = readEscape();
                if (!std::holds_alternative<char32_t>(escaped)) {
                    refuse(escapeBegin, position, "a character set cannot be written inside quotes; put it outside");
                }
                characters.push_back(std::get<char32_t>(escaped));
            } else {
                characters.push_back(readCharacter());
            }
        }
        ++position;
        Token token = tokenFrom(tokenBegin, TokenKind::QuotedText);
        token.quotedCharacters = std::move(characters);
        return token;
    }

    CharacterOrSet readElementOfCharacterSet()
    {
        if (isAt('\\')) {
            return readEscape();
        }
        return readCharacter();
    }

    Token readBracketedCharacterSet()
    {
        const std::size_t tokenBegin = position;
        const auto refuseWhenNotClosed = [&] {
            if (isAtEndOfLine()) {
                refuse(tokenBegin, position, "this character set is not closed by `]`");
            }
        };
        ++position;
        const bool isComplemented = isAt('^');
        if (isComplemented) {
            ++position;
        }
        CharacterSet characterSet;
        for (;;) {
            refuseWhenNotClosed();
            if (isAt(']')) {
                ++position;
                break;
            }
            const std::size_t elementBegin = position;
            const CharacterOrSet element = readElementOfCharacterSet();
            if (const CharacterSet* shorthand = std::get_if<CharacterSet>(&element)) {
                characterSet.insert(*shorthand);
                continue;
            }
            const char32_t firstCharacter = std::get<char32_t>(element);
            const bool startsRange = isAt('-') && position + 1 < source.size() && source[position + 1] != ']';
            if (!startsRange) {
                characterSet.insert(CharacterSet::ofCharacter(firstCharacter));
                continue;
            }
            ++position;
            refuseWhenNotClosed();
            const CharacterOrSet rangeEnd = readElementOfCharacterSet();
            if (!std::holds_alternative<char32_t>(rangeEnd)) {
                refuse(elementBegin, position, "a range needs one character on each side of `-`");
            }
            const char32_t lastCharacter = std::get<char32_t>(rangeEnd);
            if (lastCharacter < firstCharacter) {
                refuse(elementBegin, position, "this range is reversed: its first character comes after its last");
            }
            characterSet.insert(CharacterSet::ofRange(firstCharacter, lastCharacter));
        }
        return characterSetToken(tokenBegin, isComplemented ? characterSet.complement() : std::move(characterSet));
    }

    Token readCharacterSetShorthand()
    {
        const std::size_t tokenBegin = position;
        CharacterOrSet escaped = readEscape();
        if (!std::holds_alternative<CharacterSet>(escaped)) {
            refuse(tokenBegin, position, "outside quotes, a backslash only starts \\d, \\w or \\s; a text to match goes between quotes");
        }
        return characterSetToken(tokenBegin, std::get<CharacterSet>(std::move(escaped)));
    }

    std::string_view source;
    std::size_t position = 0;
};

}

std::expected<std::vector<Token>, Diagnostic> tokenizePattern(std::string_view patternSource)
{
    try {
        return Lexer(patternSource).tokenize();
    } catch (LexicalError& error) {
        return std::unexpected(std::move(error.diagnostic));
    }
}

std::string_view describeTokenKind(TokenKind kind)
{
    switch (kind) {
    case TokenKind::Identifier: return "a name";
    case TokenKind::IntegerLiteral: return "an integer";
    case TokenKind::QuotedText: return "a quoted text";
    case TokenKind::CharacterSetLiteral: return "a character set";
    case TokenKind::Equals: return "`=`";
    case TokenKind::Bar: return "`|`";
    case TokenKind::Star: return "`*`";
    case TokenKind::Plus: return "`+`";
    case TokenKind::Minus: return "`-`";
    case TokenKind::QuestionMark: return "`?`";
    case TokenKind::Percent: return "`%`";
    case TokenKind::Comma: return "`,`";
    case TokenKind::LeftParenthesis: return "`(`";
    case TokenKind::RightParenthesis: return "`)`";
    case TokenKind::LeftBrace: return "`{`";
    case TokenKind::RightBrace: return "`}`";
    case TokenKind::EqualEqual: return "`==`";
    case TokenKind::NotEqual: return "`!=`";
    case TokenKind::Less: return "`<`";
    case TokenKind::LessOrEqual: return "`<=`";
    case TokenKind::Greater: return "`>`";
    case TokenKind::GreaterOrEqual: return "`>=`";
    case TokenKind::Where: return "`where`";
    case TokenKind::And: return "`and`";
    case TokenKind::Or: return "`or`";
    case TokenKind::Not: return "`not`";
    case TokenKind::EndOfSource: return "the end of the pattern";
    }
    std::unreachable();
}

}
