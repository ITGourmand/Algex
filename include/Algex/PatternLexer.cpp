#include "Algex/PatternLexer.hpp"

#include "Algex/InvisibleCharacter.hpp"
#include "Algex/Utf8.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

namespace Algex {

namespace {

constexpr bool isAsciiPunctuation(char byte)
{
    return (byte >= '!' && byte <= '/') || (byte >= ':' && byte <= '@') || (byte >= '[' && byte <= '`') || (byte >= '{' && byte <= '~');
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

// What a backslash and this letter stand for, when they are one of the escapes of one letter.
std::optional<CharacterOrSet> escapeOfOneLetter(char letter)
{
    switch (letter) {
    case 'n': return U'\n';
    case 'r': return U'\r';
    case 't': return U'\t';
    case '0': return U'\0';
    case 'd': return CharacterSet::asciiDigits();
    case 'w': return CharacterSet::asciiWordCharacters();
    case 's': return CharacterSet::asciiSpaces();
    case 'D': return CharacterSet::asciiDigits().complement();
    case 'W': return CharacterSet::asciiWordCharacters().complement();
    case 'S': return CharacterSet::asciiSpaces().complement();
    default: return std::nullopt;
    }
}

}

void refuseSyntax(SourceSpan span, std::string message)
{
    throw SyntaxError{{span, std::move(message)}};
}

SourceReader::SourceReader(std::string_view textToRead, std::uint32_t ruleOfTheText, RulePart partOfTheRule)
    : text(textToRead)
    , rule(ruleOfTheText)
    , part(partOfTheRule)
{
}

char32_t SourceReader::readCharacter()
{
    const std::optional<DecodedCharacter> decoded = decodeUtf8CharacterAt(text, position);
    if (!decoded) {
        refuseSyntax(spanOfNextByte(), "the text is not valid UTF-8 here");
    }
    position += decoded->byteCount;
    return decoded->character;
}

std::string_view SourceReader::readName()
{
    if (isAtEnd() || isAsciiDigit(text[position]) || !isNameCharacter(text[position])) {
        return {};
    }
    const std::size_t nameBegin = position;
    while (!isAtEnd() && isNameCharacter(text[position])) {
        ++position;
    }
    if (position - nameBegin > maximumLengthOfAName) {
        refuseSyntax(spanFrom(nameBegin), std::format("a name has at most {} characters, and this one has {}", maximumLengthOfAName, position - nameBegin));
    }
    return text.substr(nameBegin, position - nameBegin);
}

CharacterOrSet SourceReader::readEscape()
{
    const std::size_t escapeBegin = position;
    ++position;
    if (isAtEnd()) {
        refuseSyntax(spanFrom(escapeBegin), "a backslash must be followed by the character it escapes");
    }
    const char escaped = text[position];
    if (escaped == 'u') {
        ++position;
        return readUnicodeEscape(escapeBegin);
    }
    if (escaped == '0') {
        refuseAnOctalNumber(escapeBegin);
    }
    if (std::optional<CharacterOrSet> oneLetter = escapeOfOneLetter(escaped)) {
        ++position;
        return std::move(*oneLetter);
    }
    if (isAsciiPunctuation(escaped) || escaped == ' ') {
        ++position;
        return static_cast<char32_t>(escaped);
    }
    readCharacter();
    refuseSyntax(spanFrom(escapeBegin), std::format("unknown escape {}; the escapes are \\n \\r \\t \\0 \\u{{…}} \\d \\w \\s \\D \\W \\S and a backslash before a punctuation character",
                                      quotedInAMessage(text.substr(escapeBegin, position - escapeBegin))));
}

// The position is after the backslash. A regular expression reads \033 as the octal number of a character, which would
// be U+0000 and two digits here.
void SourceReader::refuseAnOctalNumber(std::size_t escapeBegin)
{
    if (!isAsciiDigit(byteAfterThisOne())) {
        return;
    }
    while (isAsciiDigit(currentByte())) {
        ++position;
    }
    refuseSyntax(spanFrom(escapeBegin), "a digit cannot follow \\0: a regular expression reads an octal number there. Write the number of the character in hexadecimal, "
                                       "as \\u{1B} for \\033, or \\u{0} for U+0000");
}

// The position is after "\u".
char32_t SourceReader::readUnicodeEscape(std::size_t escapeBegin)
{
    constexpr std::string_view expectation = "\\u must be followed by a character number in braces, such as \\u{E9}";
    if (!isAt('{')) {
        refuseSyntax(spanFrom(escapeBegin), std::string(expectation));
    }
    ++position;
    char32_t character = 0;
    std::size_t digitCount = 0;
    while (const std::optional<unsigned> digit = hexadecimalDigitValue(currentByte())) {
        ++position;
        if (++digitCount > 6) {
            refuseSyntax(spanFrom(escapeBegin), "a character number has at most six hexadecimal digits");
        }
        character = character * 16 + *digit;
    }
    if (digitCount == 0 || !isAt('}')) {
        refuseSyntax(spanFrom(escapeBegin), std::string(expectation));
    }
    ++position;
    if (!isUnicodeScalarValue(character)) {
        refuseSyntax(spanFrom(escapeBegin), "this is not a Unicode character: the numbers go from 0 to 10FFFF, without D800 to DFFF");
    }
    return character;
}

CharacterOrSet SourceReader::readCharacterOrShorthand()
{
    return isAt('\\') ? readEscape() : CharacterOrSet(readCharacter());
}

CharacterSet SourceReader::readElementOfCharacterSet()
{
    const std::size_t elementBegin = position;
    const CharacterOrSet first = readCharacterOrShorthand();
    if (const CharacterSet* shorthand = std::get_if<CharacterSet>(&first)) {
        return *shorthand;
    }
    const char32_t firstCharacter = std::get<char32_t>(first);
    const bool startsARange = isAt('-') && position + 1 < text.size() && text[position + 1] != ']';
    if (!startsARange) {
        return CharacterSet::ofCharacter(firstCharacter);
    }
    ++position;
    const CharacterOrSet last = readCharacterOrShorthand();
    if (!std::holds_alternative<char32_t>(last)) {
        refuseSyntax(spanFrom(elementBegin), "a range needs one character on each side of `-`");
    }
    const char32_t lastCharacter = std::get<char32_t>(last);
    if (lastCharacter < firstCharacter) {
        refuseSyntax(spanFrom(elementBegin), "this range is reversed: its first character comes after its last");
    }
    return CharacterSet::ofRange(firstCharacter, lastCharacter);
}

CharacterSet SourceReader::readBracketedCharacterSet()
{
    const std::size_t setBegin = position;
    ++position;
    const bool isComplemented = isAt('^');
    if (isComplemented) {
        ++position;
    }
    std::vector<CharacterRange> ranges;
    while (!isAt(']')) {
        if (isAtEnd()) {
            refuseSyntax(spanFrom(setBegin), "this character set is not closed by `]`; write \\[ to match the character");
        }
        std::ranges::copy(readElementOfCharacterSet().ranges(), std::back_inserter(ranges));
    }
    ++position;
    const CharacterSet characterSet = CharacterSet::ofRanges(ranges);
    return isComplemented ? characterSet.complement() : characterSet;
}

TokenReader::TokenReader(SourceReader& sourceReader, TokensOf whatIsRead)
    : reader(sourceReader)
    , isReadingACount(whatIsRead == TokensOf::Count)
    , currentToken(readNextToken())
{
}

Token TokenReader::take()
{
    return isAtTheLastToken() ? currentToken : std::exchange(currentToken, readNextToken());
}

void TokenReader::skipSpaces()
{
    while (reader.isAt(' ') || reader.isAt('\t') || reader.isAt('\n') || reader.isAt('\r')) {
        reader.skipBytes(1);
    }
}

Token TokenReader::tokenFrom(std::size_t tokenBegin, TokenKind kind) const
{
    Token token;
    token.kind = kind;
    token.span = reader.spanFrom(tokenBegin);
    return token;
}

Token TokenReader::operatorToken(TokenKind kind, std::size_t byteCount)
{
    const std::size_t tokenBegin = reader.offset();
    reader.skipBytes(byteCount);
    return tokenFrom(tokenBegin, kind);
}

Token TokenReader::readNextToken()
{
    skipSpaces();
    if (reader.isAtEnd()) {
        if (isReadingACount) {
            refuseSyntax(reader.spanFrom(reader.offset()), "this count is not closed by `}`");
        }
        return tokenFrom(reader.offset(), TokenKind::EndOfText);
    }
    const std::size_t tokenBegin = reader.offset();
    if (const std::string_view name = reader.readName(); !name.empty()) {
        return nameToken(tokenBegin, name);
    }
    return isAsciiDigit(reader.currentByte()) ? readIntegerLiteral() : readOperator();
}

Token TokenReader::nameToken(std::size_t tokenBegin, std::string_view name) const
{
    if (name == "and") {
        return tokenFrom(tokenBegin, TokenKind::And);
    }
    if (name == "or") {
        return tokenFrom(tokenBegin, TokenKind::Or);
    }
    if (name == "not") {
        return tokenFrom(tokenBegin, TokenKind::Not);
    }
    Token token = tokenFrom(tokenBegin, TokenKind::Name);
    token.name = name;
    return token;
}

Token TokenReader::readIntegerLiteral()
{
    const std::size_t tokenBegin = reader.offset();
    std::optional<Integer> value = 0;
    while (isAsciiDigit(reader.currentByte())) {
        value = value ? productWithoutOverflow(*value, 10) : value;
        value = value ? sumWithoutOverflow(*value, reader.currentByte() - '0') : value;
        reader.skipBytes(1);
    }
    if (!value) {
        refuseSyntax(reader.spanFrom(tokenBegin), "this integer is too large");
    }
    Token token = tokenFrom(tokenBegin, TokenKind::IntegerLiteral);
    token.integerValue = *value;
    return token;
}

Token TokenReader::readOperator()
{
    refuseAComparatorWrittenBackwards();
    const bool isFollowedByEquals = reader.byteAfterThisOne() == '=';
    switch (reader.currentByte()) {
    case '+': return operatorToken(TokenKind::Plus, 1);
    case '-': return operatorToken(TokenKind::Minus, 1);
    case '*': return operatorToken(TokenKind::Star, 1);
    case '%': return operatorToken(TokenKind::Percent, 1);
    case ',': return operatorToken(TokenKind::Comma, 1);
    case '(': return operatorToken(TokenKind::LeftParenthesis, 1);
    case ')': return operatorToken(TokenKind::RightParenthesis, 1);
    case '}': return operatorToken(TokenKind::RightBrace, 1);
    case '=': return isFollowedByEquals ? operatorToken(TokenKind::EqualEqual, 2) : operatorToken(TokenKind::Equals, 1);
    case '<': return isFollowedByEquals ? operatorToken(TokenKind::LessOrEqual, 2) : operatorToken(TokenKind::Less, 1);
    case '>': return isFollowedByEquals ? operatorToken(TokenKind::GreaterOrEqual, 2) : operatorToken(TokenKind::Greater, 1);
    case '!':
        if (!isFollowedByEquals) {
            refuseSyntax(reader.spanOfNextByte(), "`!` is only part of `!=`; write `not` to negate a condition");
        }
        return operatorToken(TokenKind::NotEqual, 2);
    case '&': refuseTheSignOfAConnective("write `and` to join two conditions");
    case '|': refuseTheSignOfAConnective("write `or` to choose between two conditions");
    default: refuseTheCharacterHere();
    }
}

// =<   =>
void TokenReader::refuseAComparatorWrittenBackwards()
{
    const char secondSign = reader.byteAfterThisOne();
    if (!reader.isAt('=') || (secondSign != '<' && secondSign != '>')) {
        return;
    }
    const std::size_t comparatorBegin = reader.offset();
    reader.skipBytes(2);
    refuseSyntax(reader.spanFrom(comparatorBegin), std::format("`={0}` is written `{0}=`", secondSign));
}

// && and ||, or one sign alone. A count joins no conditions: the sign has nothing to be replaced by.
void TokenReader::refuseTheSignOfAConnective(std::string_view advice)
{
    if (isReadingACount) {
        refuseTheCharacterHere();
    }
    const std::size_t signBegin = reader.offset();
    const char sign = reader.currentByte();
    const std::string writtenSign(reader.byteAfterThisOne() == sign ? 2 : 1, sign);
    reader.skipBytes(writtenSign.size());
    refuseSyntax(reader.spanFrom(signBegin), std::format("`{}` has no meaning in a condition; {}", writtenSign, advice));
}

void TokenReader::refuseTheCharacterHere()
{
    const std::size_t characterBegin = reader.offset();
    const char32_t character = reader.readCharacter();
    const std::string whatStandsHere = isInvisibleCharacter(character) ? describeInvisibleCharacter(character) : "this character";
    refuseSyntax(reader.spanFrom(characterBegin), std::format("{} has no meaning in {}", whatStandsHere, nameOfWhatIsRead()));
}

std::string_view describeTokenKind(TokenKind kind)
{
    switch (kind) {
    case TokenKind::Name: return "a name";
    case TokenKind::IntegerLiteral: return "an integer";
    case TokenKind::Plus: return "`+`";
    case TokenKind::Minus: return "`-`";
    case TokenKind::Star: return "`*`";
    case TokenKind::Percent: return "`%`";
    case TokenKind::Comma: return "`,`";
    case TokenKind::LeftParenthesis: return "`(`";
    case TokenKind::RightParenthesis: return "`)`";
    case TokenKind::RightBrace: return "`}`";
    case TokenKind::Equals: return "`=`";
    case TokenKind::EqualEqual: return "`==`";
    case TokenKind::NotEqual: return "`!=`";
    case TokenKind::Less: return "`<`";
    case TokenKind::LessOrEqual: return "`<=`";
    case TokenKind::Greater: return "`>`";
    case TokenKind::GreaterOrEqual: return "`>=`";
    case TokenKind::And: return "`and`";
    case TokenKind::Or: return "`or`";
    case TokenKind::Not: return "`not`";
    case TokenKind::EndOfText: return "the end of the condition";
    }
    std::unreachable();
}

}
