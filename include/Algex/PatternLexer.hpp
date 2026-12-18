#pragma once

#include "Algex/CharacterSet.hpp"
#include "Algex/Diagnostic.hpp"
#include "Algex/Integer.hpp"
#include "Algex/SourceSpan.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

enum class TokenKind : unsigned char {
    Identifier,
    IntegerLiteral,
    QuotedText,
    CharacterSetLiteral,
    Equals,
    Bar,
    Star,
    Plus,
    Minus,
    QuestionMark,
    Percent,
    Comma,
    LeftParenthesis,
    RightParenthesis,
    LeftBrace,
    RightBrace,
    EqualEqual,
    NotEqual,
    Less,
    LessOrEqual,
    Greater,
    GreaterOrEqual,
    Where,
    And,
    Or,
    Not,
    EndOfSource,
};

struct Token {
    TokenKind kind = TokenKind::EndOfSource;
    SourceSpan span;
    std::string identifier;
    Integer integerValue = 0;
    std::u32string quotedCharacters;
    CharacterSet characterSet;
};

// The tokens of the source, closed by an EndOfSource token, or the first lexical error.
[[nodiscard]] std::expected<std::vector<Token>, Diagnostic> tokenizePattern(std::string_view patternSource);

// How a token kind is named in an error message: "`where`", "a rule name or a variable", "the end of the pattern"…
[[nodiscard]] std::string_view describeTokenKind(TokenKind kind);

}
