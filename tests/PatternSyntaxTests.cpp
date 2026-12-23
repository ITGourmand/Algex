#include "Algex/Algex.hpp"
#include "Algex/PatternLexer.hpp"
#include "tools/PatternTesting.hpp"

#include <cstddef>
#include <cstdint>
#include <format>
#include <source_location>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace Algex;
using PatternTesting::expectRefusal;
using PatternTesting::repeated;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

SourceReader expressionReader(std::string_view expression)
{
    return SourceReader(expression, 0, RulePart::Expression);
}

std::vector<TokenKind> kindsOf(const std::vector<Token>& tokens)
{
    std::vector<TokenKind> kinds;
    for (const Token& token : tokens) {
        kinds.push_back(token.kind);
    }
    return kinds;
}

std::vector<Token> everyTokenOf(SourceReader& reader, TokensOf whatIsRead)
{
    const TokenKind lastKind = whatIsRead == TokensOf::Count ? TokenKind::RightBrace : TokenKind::EndOfText;
    TokenReader tokenReader(reader, whatIsRead);
    std::vector<Token> tokens;
    do {
        tokens.push_back(tokenReader.take());
    } while (tokens.back().kind != lastKind);
    expectTrue(tokenReader.take().kind == lastKind && tokenReader.current().kind == lastKind, "the last token is never left behind");
    return tokens;
}

std::vector<Token> tokensOfCondition(std::string_view condition)
{
    SourceReader reader(condition, 0, RulePart::Condition);
    return everyTokenOf(reader, TokensOf::Condition);
}

Token onlyTokenOf(std::string_view condition)
{
    const std::vector<Token> tokens = tokensOfCondition(condition);
    Testing::expectTrue(tokens.size() == 2, "the text is one token");
    return tokens.front();
}

PatternSyntax parsed(const std::vector<RuleSource>& rules)
{
    auto syntax = parseRules(rules);
    Testing::expectTrue(syntax.has_value(), syntax ? "" : syntax.error().front().message);
    return std::move(*syntax);
}

PatternSyntax parsedExpression(std::string_view expression, std::string_view condition = {})
{
    return parsed({{"", std::string(expression), std::string(condition)}});
}

template <class Content>
const Content& contentOf(const PatternSyntax& syntax, SyntaxIndex node)
{
    Testing::expectTrue(std::holds_alternative<Content>(syntax.nodes[node].content), "the node has the expected kind");
    return std::get<Content>(syntax.nodes[node].content);
}

constexpr SourceSpan inExpression(std::size_t begin, std::size_t end, std::uint32_t rule = 0)
{
    return {begin, end, rule, RulePart::Expression};
}

}

// ─── Characters, escapes and sets ────────────────────────────────────────────

TEST_CASE(readerReadsOneCharacterAtATime)
{
    SourceReader reader = expressionReader("a\u00E9\U0001F600");
    expectTrue(reader.readCharacter() == U'a' && reader.offset() == 1, "one byte");
    expectTrue(reader.readCharacter() == U'\u00E9' && reader.offset() == 3, "two bytes");
    expectTrue(reader.readCharacter() == U'\U0001F600' && reader.offset() == 7 && reader.isAtEnd(), "four bytes");
    expectRefusal(std::string("ab\xFF"), "expression, column 3", "the text is not valid UTF-8 here");
}

TEST_CASE(readerReadsNames)
{
    SourceReader reader = expressionReader("_rule_1>x");
    expectTrue(reader.readName() == "_rule_1" && reader.offset() == 7, "letters, digits and _");
    expectTrue(reader.readName().empty() && reader.offset() == 7, "nothing is read when no name stands here");
    expectTrue(expressionReader("1a").readName().empty() && expressionReader("\u00E9").readName().empty() && expressionReader("").readName().empty(),
        "a name starts with an ASCII letter or _");
}

TEST_CASE(readerDecodesEveryEscape)
{
    const auto escapeOf = [](std::string_view text) {
        SourceReader reader = expressionReader(text);
        CharacterOrSet escaped = reader.readEscape();
        expectTrue(reader.isAtEnd(), "the escape is read whole");
        return escaped;
    };
    const auto characterOf = [&](std::string_view text) { return std::get<char32_t>(escapeOf(text)); };
    const auto setOf = [&](std::string_view text) { return std::get<CharacterSet>(escapeOf(text)); };
    expectTrue(characterOf(R"(\n)") == U'\n' && characterOf(R"(\r)") == U'\r' && characterOf(R"(\t)") == U'\t' && characterOf(R"(\0)") == U'\0', "the four control characters");
    expectTrue(characterOf(R"(\u{41})") == U'A' && characterOf(R"(\u{1F600})") == U'\U0001F600' && characterOf(R"(\u{e9})") == U'\u00E9' && characterOf(R"(\u{10FFFF})") == 0x10FFFF,
        "a character by its number");
    for (const char punctuation : std::string_view(R"(!"#$%&'()*+,-./:;<=>?@[\]^_`{|}~ )")) {
        expectTrue(characterOf(std::string{'\\', punctuation}) == static_cast<char32_t>(punctuation), "a backslash before a punctuation character or a space gives that character");
    }
    expectTrue(setOf(R"(\d)") == CharacterSet::ofRange(U'0', U'9'), "\\d");
    const CharacterSet word = setOf(R"(\w)");
    expectTrue(word.contains(U'_') && word.contains(U'Z') && word.contains(U'a') && word.contains(U'5') && !word.contains(U'-') && !word.contains(U'\u00E9'), "\\w is ASCII");
    const CharacterSet space = setOf(R"(\s)");
    expectTrue(space.contains(U' ') && space.contains(U'\n') && space.contains(U'\t') && space.contains(U'\r') && !space.contains(U'a') && !space.contains(U'\u00A0'), "\\s is ASCII");
    expectTrue(setOf(R"(\D)") == setOf(R"(\d)").complement() && setOf(R"(\W)") == word.complement() && setOf(R"(\S)") == space.complement(), "a capital letter gives what the small one leaves out");
}

TEST_CASE(readerRefusesIllFormedEscapes)
{
    expectRefusal(R"(a\qb)", "expression, column 2",
        "unknown escape \\q; the escapes are \\n \\r \\t \\0 \\u{\u2026} \\d \\w \\s \\D \\W \\S and a backslash before a punctuation character");
    expectRefusal(R"(\b)", "expression, column 1", "unknown escape \\b");
    expectRefusal(R"(\B)", "expression, column 1", "unknown escape \\B");
    expectRefusal(R"(a\1)", "expression, column 2", "unknown escape \\1");
    expectRefusal(R"(\x41)", "expression, column 1", "unknown escape \\x");
    expectRefusal("\\\u00E9", "expression, column 1", "unknown escape \\\u00E9");
    constexpr std::string_view octalNumber = "a digit cannot follow \\0: a regular expression reads an octal number there. Write the number of the character in hexadecimal, "
                                             "as \\u{1B} for \\033, or \\u{0} for U+0000";
    expectRefusal(R"(a\033\[)", "expression, column 2", octalNumber);
    expectRefusal(R"([\01])", "expression, column 2", octalNumber);
    constexpr std::string_view numberInBraces = "\\u must be followed by a character number in braces, such as \\u{E9}";
    expectRefusal(R"(\u41)", "expression, column 1", numberInBraces);
    expectRefusal(R"(\u0041})", "expression, column 1", numberInBraces);
    expectRefusal(R"(\u{})", "expression, column 1", numberInBraces);
    expectRefusal(R"(\u{41)", "expression, column 1", numberInBraces);
    expectRefusal(R"(\u{4G})", "expression, column 1", numberInBraces);
    expectRefusal(R"(\u{D800})", "expression, column 1", "this is not a Unicode character: the numbers go from 0 to 10FFFF, without D800 to DFFF");
    expectRefusal(R"(\u{110000})", "expression, column 1", "this is not a Unicode character");
    expectRefusal(R"(\u{1234567})", "expression, column 1", "a character number has at most six hexadecimal digits");
    expectRefusal("a\\", "expression, column 2", "a backslash must be followed by the character it escapes");
}

TEST_CASE(readerBuildsCharacterSets)
{
    const auto setOf = [](std::string_view text) {
        SourceReader reader = expressionReader(text);
        CharacterSet characterSet = reader.readBracketedCharacterSet();
        expectTrue(reader.isAtEnd(), "the set is read whole");
        return characterSet;
    };
    expectTrue(setOf("[abc]") == CharacterSet::ofRange(U'a', U'c'), "listed characters");
    expectTrue(setOf("[a-cx]").contains(U'b') && setOf("[a-cx]").contains(U'x') && !setOf("[a-cx]").contains(U'd'), "a range and a character");
    expectTrue(setOf("[^a-c]") == CharacterSet::ofRange(U'a', U'c').complement(), "a complement");
    expectTrue(!setOf(R"([^\0])").contains(U'\0') && setOf(R"([^\0])").contains(U'\1') && !setOf(R"([^\u{10FFFF}])").contains(0x10FFFF) && setOf(R"([^\u{10FFFF}])").contains(0x10FFFE),
        "a complement leaves out the first character there is, and the last");
    expectTrue(setOf("[]").isEmpty(), "the empty set");
    expectTrue(setOf("[^]") == CharacterSet::everyCharacter(), "the complement of the empty set");
    expectTrue(setOf("[a-]").contains(U'-') && setOf("[-a]").contains(U'-') && setOf(R"([a\-z])").contains(U'-') && !setOf(R"([a\-z])").contains(U'b'), "a literal dash");
    expectTrue(setOf("[--a]") == CharacterSet::ofRange(U'-', U'a'), "a range that starts at the dash");
    expectTrue(setOf(R"([\]\[\^\\])") == CharacterSet::ofRange(U'[', U'^'), "escaped brackets, caret and backslash");
    expectTrue(setOf("[a^]").contains(U'^') && setOf("[[]") == CharacterSet::ofCharacter(U'['), "a caret that is not first and an opening bracket need no escape");
    expectTrue(setOf(R"([\d_a-f])").contains(U'7') && setOf(R"([\d_a-f])").contains(U'_') && setOf(R"([\d_a-f])").contains(U'e'), "a shorthand inside a set");
    expectTrue(setOf(R"([\d-z])").contains(U'-') && setOf(R"([\d-z])").contains(U'z') && !setOf(R"([\d-z])").contains(U'a'), "a dash after a shorthand is a dash");
    expectTrue(setOf(R"([\D7])").contains(U'7') && setOf(R"([\D7])").contains(U'a') && !setOf(R"([\D7])").contains(U'8'), "what is not a digit, and one digit");
    expectTrue(setOf(R"([^\S\n])") == setOf(R"([\t\u{B}\u{C}\r ])"), "a space other than a line feed");
    expectTrue(setOf(R"([\w\W])") == CharacterSet::everyCharacter() && setOf(R"([^\w\W])").isEmpty() && setOf(R"([^\D])") == CharacterSet::ofRange(U'0', U'9'), "a set and its complement");
    expectTrue(setOf(R"([\u{E9}-\u{EB}])") == CharacterSet::ofRange(0xE9, 0xEB), "a range between escapes");
    const CharacterSet signs = setOf("[.*+?(){}|<>$'\"]");
    expectTrue(signs.contains(U'.') && signs.contains(U'*') && signs.contains(U'(') && signs.contains(U'<') && signs.contains(U'}') && signs.contains(U'\'') && !signs.contains(U'a'),
        "what has a meaning in an expression has none inside a set");
    expectTrue(setOf("[ \t\n]").contains(U' ') && setOf("[ \t\n]").contains(U'\t') && setOf("[ \t\n]").contains(U'\n'), "spaces and line breaks stand for themselves inside a set");
}

TEST_CASE(readerRefusesIllFormedCharacterSets)
{
    expectRefusal("x[abc", "expression, column 2", "this character set is not closed by `]`; write \\[ to match the character");
    expectRefusal("[a-", "expression, column 1", "this character set is not closed");
    expectRefusal("[z-a]", "expression, column 2", "this range is reversed: its first character comes after its last");
    expectRefusal(R"([a-\d])", "expression, column 2", "a range needs one character on each side of `-`");
    expectRefusal(R"([a-\D])", "expression, column 2", "a range needs one character on each side of `-`");
    expectRefusal(R"([a\q])", "expression, column 3", "unknown escape \\q");
}

// ─── Tokens of counts and conditions ─────────────────────────────────────────

TEST_CASE(tokensOfAConditionCoverEveryOperator)
{
    using enum TokenKind;
    expectTrue(kindsOf(tokensOfCondition("n % 3 == 1 and not (n != m or n < m) and n <= m and n > 0 and n >= 0 , - + * = }"))
            == std::vector{Name, Percent, IntegerLiteral, EqualEqual, IntegerLiteral, And, Not, LeftParenthesis, Name, NotEqual, Name, Or, Name, Less,
                   Name, RightParenthesis, And, Name, LessOrEqual, Name, And, Name, Greater, IntegerLiteral, And, Name, GreaterOrEqual,
                   IntegerLiteral, Comma, Minus, Plus, Star, Equals, RightBrace, EndOfText},
        "every operator");
    expectTrue(kindsOf(tokensOfCondition("")) == std::vector{EndOfText} && kindsOf(tokensOfCondition(" \t\r\n ")) == std::vector{EndOfText}, "a text of spaces holds no token");
    expectTrue(kindsOf(tokensOfCondition("n<=m")) == kindsOf(tokensOfCondition(" n\n<=\tm ")), "spaces and line breaks mean nothing");
}

TEST_CASE(tokensOfACountStopAtItsClosingBrace)
{
    using enum TokenKind;
    SourceReader reader = expressionReader("a{n, 2*m+1}b{3}");
    reader.skipBytes(2);
    const std::vector<Token> tokens = everyTokenOf(reader, TokensOf::Count);
    expectTrue(kindsOf(tokens) == std::vector{Name, Comma, IntegerLiteral, Star, Name, Plus, IntegerLiteral, RightBrace}, "the count, then its closing brace");
    expectEqual(reader.offset(), std::size_t{11});
}

TEST_CASE(tokensKeepTheirPlace)
{
    SourceReader reader(" ab <= 12", 3, RulePart::Condition);
    const std::vector<Token> tokens = everyTokenOf(reader, TokensOf::Condition);
    const auto inCondition = [](std::size_t begin, std::size_t end) { return SourceSpan{begin, end, 3, RulePart::Condition}; };
    expectTrue(tokens[0].span == inCondition(1, 3) && tokens[1].span == inCondition(4, 6) && tokens[2].span == inCondition(7, 9) && tokens[3].span == inCondition(9, 9),
        "byte offsets in one text of one rule");
}

TEST_CASE(tokensAreNamesKeywordsAndIntegers)
{
    expectEqual(onlyTokenOf("_count_1").name, "_count_1");
    expectTrue(onlyTokenOf("android").kind == TokenKind::Name && onlyTokenOf("order").kind == TokenKind::Name && onlyTokenOf("nothing").kind == TokenKind::Name,
        "a name that starts like a keyword");
    expectTrue(onlyTokenOf("where").kind == TokenKind::Name && onlyTokenOf("if").kind == TokenKind::Name, "the word that shows a condition is a name like any other");
    expectTrue(onlyTokenOf("and").kind == TokenKind::And && onlyTokenOf("or").kind == TokenKind::Or && onlyTokenOf("not").kind == TokenKind::Not, "the three keywords");
    expectEqual(onlyTokenOf("9223372036854775807").integerValue, Integer{9223372036854775807});
    expectEqual(onlyTokenOf("007").integerValue, Integer{7});
    expectRefusal("a{9223372036854775808}", "expression, column 3", "this integer is too large");
    expectRefusal({"a{n}", "n < 99999999999999999999"}, "condition, column 5", "this integer is too large");
}

TEST_CASE(tokensRefuseWhatHasNoMeaningInACountOrACondition)
{
    expectRefusal("a{n;}", "expression, column 4", "this character has no meaning in a count");
    expectRefusal("a{n{2}}", "expression, column 4", "this character has no meaning in a count");
    expectRefusal(R"(a{n\})", "expression, column 4", "this character has no meaning in a count");
    expectRefusal({"a{n}", "n == \u00E9"}, "condition, column 6", "this character has no meaning in a condition");
    expectRefusal({"a{n}", "n == 'a'"}, "condition, column 6", "this character has no meaning in a condition");
    expectRefusal({"a{n}", "n ! 1"}, "condition, column 3", "`!` is only part of `!=`; write `not` to negate a condition");
    expectRefusal({"a{n}", "n > 1 && n < 5"}, "condition, column 7", "`&&` has no meaning in a condition; write `and` to join two conditions");
    expectRefusal({"a{n}", "n < 1||n > 5"}, "condition, column 6", "`||` has no meaning in a condition; write `or` to choose between two conditions");
    expectRefusal({"a{n}", "n > 1 & n < 5"}, "condition, column 7", "`&` has no meaning in a condition; write `and` to join two conditions");
    expectRefusal({"a{n}", "n < 1 |"}, "condition, column 7", "`|` has no meaning in a condition; write `or` to choose between two conditions");
    expectRefusal("a{n && 2}", "expression, column 5", "this character has no meaning in a count");
    expectRefusal("a{n|2}", "expression, column 4", "this character has no meaning in a count");
    expectRefusal("ab{2", "expression, column 5", "this count is not closed by `}`");
    expectRefusal("ab{", "expression, column 4", "this count is not closed by `}`");
}

// ─── Rules ───────────────────────────────────────────────────────────────────

TEST_CASE(parserReadsTheThreeTextsOfEachRule)
{
    const PatternSyntax syntax = parsed({{"S", "<A><B>", ""}, {"A", "a{n}", "n >= 1"}, {"B", "b", " "}});
    expectEqual(syntax.rules.size(), std::size_t{3});
    expectEqual(syntax.rules[0].name, "S");
    expectEqual(syntax.rules[2].name, "B");
    expectEqual(contentOf<SequenceSyntax>(syntax, syntax.rules[0].body).items.size(), std::size_t{2});
    expectTrue(syntax.rules[1].condition.has_value() && !syntax.rules[0].condition.has_value() && !syntax.rules[2].condition.has_value(), "a condition made of spaces is no condition");
    expectTrue(syntax.rules[1].nameSpan == SourceSpan{0, 1, 1, RulePart::Name}, "the span of a rule name");
    expectTrue(syntax.nodes[syntax.rules[1].body].span == inExpression(0, 4, 1) && syntax.nodes[*syntax.rules[1].condition].span == SourceSpan{0, 6, 1, RulePart::Condition},
        "each node knows its rule and which of its texts it comes from");
}

TEST_CASE(parserAcceptsARuleWithoutNameInTheFirstPlaceOnly)
{
    expectEqual(parsed({{"", "a", ""}, {"B", "b", ""}}).rules[0].name, "");
    const std::vector<RuleSource> withoutNameInTheSecondPlace{{"A", "a", ""}, {"", "b", ""}};
    const auto syntax = parseRules(withoutNameInTheSecondPlace);
    expectTrue(!syntax && syntax.error().size() == 1 && syntax.error()[0].message == "a rule that comes with others needs a name: nothing could call it"
            && syntax.error()[0].span == SourceSpan{0, 0, 1, RulePart::Name},
        "the rule without a name is refused where it stands");
}

TEST_CASE(parserRefusesANameThatNoCallCouldWrite)
{
    constexpr std::string_view refusal = "cannot name a rule: a name is made of ASCII letters, digits and `_`, and does not start with a digit";
    expectRefusal({{"1b", "b"}}, "", "`1b` cannot name a rule");
    for (const char* name : {"my rule", "\u00E9", "a-b", "<A>", " A", "A ", "A.B"}) {
        expectRefusal({{name, "a"}}, "", refusal);
    }
    for (const char* name : {"_", "a1", "A_b", "and", "where"}) {
        expectTrue(PatternTesting::compile({{name, "a"}}).has_value(), "a name of letters, digits and _");
    }
}

TEST_CASE(parserKeepsForEachRuleItsTwoNamesAndTheRulesItMayCall)
{
    const std::vector<RuleSource> sources{{"Line", "<Key>=<Word>", "", {0, 1, 2}}, {"Key", "<Word>", "", {1, 3}}, {"Word", "\\w+", "", {}, "Line.Word"}, {"Word", "[a-z]+", "", {}, "Line.Key.Word"}};
    const PatternSyntax syntax = parsed(sources);
    expectTrue(syntax.rules[0].name == "Line" && syntax.rules[2].name == "Word" && syntax.rules[3].name == "Word", "the name that calls a rule");
    expectTrue(syntax.rules[0].fullName == "Line" && syntax.rules[2].fullName == "Line.Word" && syntax.rules[3].fullName == "Line.Key.Word", "the name that tells it apart from the others");
    expectTrue(syntax.rules[2].nameSpan == SourceSpan{0, 4, 2, RulePart::Name}, "the span of a name is that of the name as written");
    expectTrue(syntax.rules[0].callableRules == std::vector<std::uint32_t>{0, 1, 2} && syntax.rules[1].callableRules == std::vector<std::uint32_t>{1, 3}, "the rules it may call");
}

TEST_CASE(parserTellsTheFirstMistakeOfEachTextOfEachRule)
{
    const std::vector<RuleSource> rules{{"A", "a}b)", "n = 1 && m"}, {"B", "b", "n >"}, {"C D", "c*+", ""}, {"E", "e", "n == 1"}, {"F", "[f", "(n) ! 1 ="}};
    const auto syntax = parseRules(rules);
    expectTrue(!syntax, "the rules are refused");
    std::string mistakes;
    for (const Diagnostic& mistake : syntax.error()) {
        constexpr std::string_view partNames[] = {"name", "expression", "condition"};
        mistakes += std::format("{} {} {}-{}: {}\n", rules[mistake.span.rule].name, partNames[static_cast<std::size_t>(mistake.span.part)], mistake.span.begin, mistake.span.end,
            mistake.message.substr(0, 24));
    }
    expectEqual(mistakes,
        "A expression 1-2: `}` closes nothing here;\n"
        "A condition 2-3: a comparison is written \n"
        "B condition 3-3: expected a number, a var\n"
        "C D name 0-3: `C D` cannot name a rule\n"
        "C D expression 2-3: a suffix cannot follow a\n"
        "F expression 0-2: this character set is no\n"
        "F condition 4-5: `!` is only part of `!=`\n");
}

TEST_CASE(parserReadsATextAsIfTheOnesBeforeItWereSound)
{
    const std::string tooDeep = repeated("(", 257);
    const std::vector<RuleSource> rules{{"A", tooDeep, "n == " + tooDeep}, {"B", "b)", ""}, {"C", repeated("(", 256) + "c" + repeated(")", 256), ""}, {"D", "word(x", ""}, {"E", "<A>x", ""}};
    const auto syntax = parseRules(rules);
    expectTrue(!syntax && syntax.error().size() == 4, "the two texts that are too deep, the one that closes nothing and the one that is not closed");
    expectTrue(syntax.error()[0].message.contains("nested more than 256") && syntax.error()[1].message.contains("nested more than 256")
            && syntax.error()[2].message.starts_with("this `)` closes nothing") && syntax.error()[3].span == inExpression(4, 6, 3),
        "what was open in a text is closed when its reading stops");
}

// ─── What a rule matches ─────────────────────────────────────────────────────

TEST_CASE(parserReadsEveryCharacterAsItself)
{
    const std::u32string_view characters = U"a b\n\t\u00E9=,'\"#-_:;!%&/@~";
    const PatternSyntax syntax = parsedExpression(encodeUtf8(characters));
    const SequenceSyntax& sequence = contentOf<SequenceSyntax>(syntax, syntax.rules[0].body);
    std::u32string charactersRead;
    for (const SyntaxIndex item : sequence.items) {
        charactersRead.push_back(contentOf<LiteralCharacterSyntax>(syntax, item).character);
    }
    expectTrue(charactersRead == characters, "spaces, line breaks, quotes and signs stand for themselves");
}

TEST_CASE(parserReadsEscapedCharactersAsThemselves)
{
    const PatternSyntax syntax = parsedExpression(R"(\(\<\.\*\\\n\u{41}\ )");
    std::u32string charactersRead;
    for (const SyntaxIndex item : contentOf<SequenceSyntax>(syntax, syntax.rules[0].body).items) {
        charactersRead.push_back(contentOf<LiteralCharacterSyntax>(syntax, item).character);
    }
    expectTrue(charactersRead == U"(<.*\\\nA ", "an escaped character is the character");
    expectTrue(syntax.nodes[contentOf<SequenceSyntax>(syntax, syntax.rules[0].body).items[6]].span == inExpression(12, 18), "the span of an escape covers it whole");
}

TEST_CASE(parserGivesChoiceTheLowestPrecedenceAndSuffixesTheHighest)
{
    const PatternSyntax syntax = parsedExpression("ab*|c+d?|e");
    const ChoiceSyntax& choice = contentOf<ChoiceSyntax>(syntax, syntax.rules[0].body);
    expectEqual(choice.branches.size(), std::size_t{3});
    const SequenceSyntax& first = contentOf<SequenceSyntax>(syntax, choice.branches[0]);
    expectTrue(contentOf<LiteralCharacterSyntax>(syntax, first.items[0]).character == U'a', "the first item is the character a");
    expectTrue(contentOf<LiteralCharacterSyntax>(syntax, contentOf<StarSyntax>(syntax, first.items[1]).body).character == U'b', "the star holds b only");
    const SequenceSyntax& second = contentOf<SequenceSyntax>(syntax, choice.branches[1]);
    contentOf<PlusSyntax>(syntax, second.items[0]);
    contentOf<OptionalSyntax>(syntax, second.items[1]);
    contentOf<LiteralCharacterSyntax>(syntax, choice.branches[2]);
    expectTrue(syntax.nodes[first.items[1]].span == inExpression(1, 3) && syntax.nodes[choice.branches[0]].span == inExpression(0, 3) && syntax.nodes[syntax.rules[0].body].span == inExpression(0, 10),
        "a suffix, a sequence and a choice cover what they hold");
}

TEST_CASE(parserGroupsWithParentheses)
{
    const PatternSyntax syntax = parsedExpression("(a|b)*c");
    const SequenceSyntax& sequence = contentOf<SequenceSyntax>(syntax, syntax.rules[0].body);
    const StarSyntax& star = contentOf<StarSyntax>(syntax, sequence.items[0]);
    expectEqual(contentOf<ChoiceSyntax>(syntax, star.body).branches.size(), std::size_t{2});
    expectTrue(syntax.nodes[star.body].span == inExpression(0, 5), "the span of a group covers its parentheses");

    const PatternSyntax nested = parsedExpression("((a))");
    expectTrue(contentOf<LiteralCharacterSyntax>(nested, nested.rules[0].body).character == U'a' && nested.nodes[nested.rules[0].body].span == inExpression(0, 5),
        "parentheses around one item add nothing but their place");
}

TEST_CASE(parserReadsTheEmptyWord)
{
    const PatternSyntax alone = parsedExpression("()");
    contentOf<EmptyWordSyntax>(alone, alone.rules[0].body);
    const PatternSyntax inside = parsedExpression("a()b|(())");
    const ChoiceSyntax& choice = contentOf<ChoiceSyntax>(inside, inside.rules[0].body);
    contentOf<EmptyWordSyntax>(inside, contentOf<SequenceSyntax>(inside, choice.branches[0]).items[1]);
    contentOf<EmptyWordSyntax>(inside, choice.branches[1]);
    expectTrue(inside.nodes[choice.branches[1]].span == inExpression(5, 9), "the empty word in parentheses");
    const PatternSyntax counted = parsedExpression("(){q}");
    contentOf<EmptyWordSyntax>(counted, contentOf<CountedRepetitionSyntax>(counted, counted.rules[0].body).body);
}

TEST_CASE(parserReadsCallsSetsAndTheDot)
{
    const PatternSyntax syntax = parsedExpression(R"(<Name>.[a-c]\d<_x1>)");
    const SequenceSyntax& sequence = contentOf<SequenceSyntax>(syntax, syntax.rules[0].body);
    expectEqual(sequence.items.size(), std::size_t{5});
    expectEqual(contentOf<RuleCallSyntax>(syntax, sequence.items[0]).ruleName, "Name");
    expectTrue(syntax.nodes[sequence.items[0]].span == inExpression(0, 6), "the span of a call covers its angle brackets");
    expectTrue(contentOf<CharacterSetSyntax>(syntax, sequence.items[1]).characters == CharacterSet::everyCharacter(), "the dot is every character, line breaks included");
    expectTrue(contentOf<CharacterSetSyntax>(syntax, sequence.items[2]).characters == CharacterSet::ofRange(U'a', U'c'), "a set");
    expectTrue(contentOf<CharacterSetSyntax>(syntax, sequence.items[3]).characters == CharacterSet::ofRange(U'0', U'9'), "a shorthand");
    expectEqual(contentOf<RuleCallSyntax>(syntax, sequence.items[4]).ruleName, "_x1");
}

TEST_CASE(parserReadsTheFourShapesOfCount)
{
    const PatternSyntax syntax = parsedExpression("a{n}b{2,}c{,m}d{n+1,2*m}e{ 3 }");
    const SequenceSyntax& sequence = contentOf<SequenceSyntax>(syntax, syntax.rules[0].body);
    const CountedRepetitionSyntax& exact = contentOf<CountedRepetitionSyntax>(syntax, sequence.items[0]);
    expectTrue(exact.isExactCount && exact.leastCount && !exact.mostCount, "{n}");
    expectEqual(contentOf<VariableSyntax>(syntax, *exact.leastCount).name, "n");
    const CountedRepetitionSyntax& atLeast = contentOf<CountedRepetitionSyntax>(syntax, sequence.items[1]);
    expectTrue(!atLeast.isExactCount && atLeast.leastCount && !atLeast.mostCount, "{2,}");
    const CountedRepetitionSyntax& atMost = contentOf<CountedRepetitionSyntax>(syntax, sequence.items[2]);
    expectTrue(!atMost.isExactCount && !atMost.leastCount && atMost.mostCount, "{,m}");
    const CountedRepetitionSyntax& between = contentOf<CountedRepetitionSyntax>(syntax, sequence.items[3]);
    expectTrue(!between.isExactCount && between.leastCount && between.mostCount, "{n+1,2*m}");
    expectTrue(contentOf<ArithmeticSyntax>(syntax, *between.leastCount).operation == ArithmeticOperation::Sum, "n+1");
    expectTrue(contentOf<ArithmeticSyntax>(syntax, *between.mostCount).operation == ArithmeticOperation::Product, "2*m");
    const CountedRepetitionSyntax& spaced = contentOf<CountedRepetitionSyntax>(syntax, sequence.items[4]);
    expectEqual(contentOf<IntegerSyntax>(syntax, *spaced.leastCount).value, Integer{3});
    expectTrue(syntax.nodes[sequence.items[4]].span == inExpression(24, 30) && syntax.nodes[*between.leastCount].span == inExpression(16, 19), "a repetition covers its count");
}

TEST_CASE(parserKeepsTheBareWordsOfAnExpression)
{
    using BareWords = std::vector<std::pair<std::string_view, SourceSpan>>;
    const auto bareWordsOf = [](const RuleSyntax& rule) {
        BareWords words;
        for (const BareWordSyntax& bareWord : rule.bareWords) {
            words.emplace_back(bareWord.word, bareWord.span);
        }
        return words;
    };
    const PatternSyntax syntax = parsed({{"A", R"(ab<C>d_1 e{n}f[gh]i\.j)", ""}, {"C", "12x|y", ""}});
    expectTrue(bareWordsOf(syntax.rules[0])
            == BareWords{{"ab", inExpression(0, 2)}, {"d_1", inExpression(5, 8)}, {"e", inExpression(9, 10)}, {"f", inExpression(13, 14)}, {"i", inExpression(18, 19)},
                   {"j", inExpression(21, 22)}},
        "a run of letters, digits and _ that nothing interrupts");
    expectTrue(bareWordsOf(syntax.rules[1]) == BareWords{{"12x", inExpression(0, 3, 1)}, {"y", inExpression(4, 5, 1)}}, "each rule keeps the bare words of its own expression");
}

TEST_CASE(parserFindsTheInvisibleCharactersOfAnExpression)
{
    const auto foundIn = [](std::string_view expression) { return parsedExpression(expression).rules[0].invisibleCharacters; };
    expectEqual(foundIn("a b\t\n\u00E9\U0001F600[ x]").count, std::size_t{0});
    expectEqual(foundIn(R"(\u{A0}\u{FEFF}[\u{200B}])").count, std::size_t{0});
    const InvisibleCharactersSyntax found = foundIn("a[\u00A0]b\uFEFF\u200B");
    expectTrue(found.count == 3 && found.first == U'\u00A0' && found.placeOfTheFirst == inExpression(2, 4), "in a set or outside, the first one and how many there are");
}

TEST_CASE(parserRefusesAnExpressionWithNothingToMatch)
{
    constexpr std::string_view refusal = "nothing stands here to match; the empty word is written ()";
    expectRefusal("", "expression, column 1", refusal);
    expectRefusal("a|", "expression, column 3", refusal);
    expectRefusal("|a", "expression, column 1", refusal);
    expectRefusal("a||b", "expression, column 3", refusal);
    expectRefusal("(|a)", "expression, column 2", refusal);
    expectRefusal("(a|)", "expression, column 4", refusal);
}

TEST_CASE(parserRefusesWhatIsOpenedOrClosedAlone)
{
    expectRefusal("(a", "expression, column 1", "this parenthesis is not closed; write \\( to match the character");
    expectRefusal("a(b|c", "expression, column 2", "this parenthesis is not closed");
    expectRefusal("a)", "expression, column 2", "this `)` closes nothing; write \\) to match the character");
    expectRefusal("(a))b", "expression, column 4", "this `)` closes nothing");
    expectRefusal("a]", "expression, column 2", "`]` closes nothing here; write \\] to match the character");
    expectRefusal("a}", "expression, column 2", "`}` closes nothing here; write \\} to match the character");
    expectRefusal("a>", "expression, column 2", "`>` closes nothing here; write \\> to match the character");
}

TEST_CASE(parserRefusesASuffixWithNothingToRepeat)
{
    expectRefusal("*a", "expression, column 1", "`*` has nothing to repeat; write \\* to match the character");
    expectRefusal("a|+b", "expression, column 3", "`+` has nothing to repeat");
    expectRefusal("a|?b", "expression, column 3", "`?` has nothing to repeat");
    expectRefusal("a(*)", "expression, column 3", "`*` has nothing to repeat");
    expectRefusal("{2}", "expression, column 1", "`{` has nothing to repeat; write \\{ to match the character");
}

TEST_CASE(parserRefusesWhatARegularExpressionWouldAccept)
{
    expectRefusal("^a", "expression, column 1", "a pattern always matches the whole word, so `^` has no use; write \\^ to match the character");
    expectRefusal("a$", "expression, column 2", "a pattern always matches the whole word, so `$` has no use; write \\$ to match the character");
    constexpr std::string_view noSuchGroup = "`(?` starts a capture, a lookahead or an option in a regular expression, and none of them exists here; "
                                             "a group is written ( ), and \\(\\? matches the two characters";
    expectRefusal("(?:a)", "expression, column 1", noSuchGroup);
    expectRefusal("a(?=b)", "expression, column 2", noSuchGroup);
    expectRefusal("(?i)a", "expression, column 1", noSuchGroup);
    const std::vector<RuleSource> lookahead{{"", "a(?=b)", ""}};
    expectTrue(parseRules(lookahead).error()[0].span == inExpression(1, 3), "the two characters that start it are what is underlined");
    constexpr std::string_view suffixOnSuffix = "a suffix cannot follow a suffix: a repetition is neither lazy nor possessive here, and two counts do not multiply. "
                                                "Put the first one in parentheses, as in (a+)?";
    expectRefusal("a+?", "expression, column 3", suffixOnSuffix);
    expectRefusal("a*+", "expression, column 3", suffixOnSuffix);
    expectRefusal("a??", "expression, column 3", suffixOnSuffix);
    expectRefusal("a{2}{3}", "expression, column 5", suffixOnSuffix);
    expectRefusal("a{n}?", "expression, column 5", suffixOnSuffix);
    expectRefusal("<A>*?", "expression, column 5", suffixOnSuffix);
    expectRefusal("(ab)+*", "expression, column 6", suffixOnSuffix);
}

TEST_CASE(parserRefusesACallThatIsNotANameInAngleBrackets)
{
    constexpr std::string_view refusal = "`<` starts the call of a rule, as in <Name>; write \\< to match the character";
    for (const char* expression : {"<", "<>", "<1a>", "<A", "<A B>", "< A>", "<\u00E9>", "<A-B>"}) {
        expectRefusal(expression, "expression, column 1", refusal);
    }
    expectRefusal("a<>", "expression, column 2", refusal);
}

TEST_CASE(parserRefusesIllFormedCounts)
{
    expectRefusal("a{}", "expression, column 2", "expected a count between the braces, as in {3}, {n} or {2,5}");
    expectRefusal("a{ }", "expression, column 2", "expected a count between the braces");
    expectRefusal("a{2,3,4}", "expression, column 6", "expected `}` to close the count, found `,`");
    expectRefusal("a{,}", "expression, column 4", "expected a number, a variable or `(`, found `}`");
    expectRefusal("a{n == 1}", "expression, column 5", "expected `}` to close the count, found `==`");
    expectRefusal("a{(n == 1)}", "expression, column 3", "a number is expected here, and this is a condition");
    expectRefusal("a{n m}", "expression, column 5", "expected `}` to close the count, found a name");
}

// ─── Conditions ──────────────────────────────────────────────────────────────

TEST_CASE(parserGivesConditionsTheUsualPrecedence)
{
    const PatternSyntax syntax = parsedExpression("a", "not n == 1 and m < 2 or p >= 3");
    const AnyOfSyntax& anyOf = contentOf<AnyOfSyntax>(syntax, *syntax.rules[0].condition);
    expectEqual(anyOf.operands.size(), std::size_t{2});
    const AllOfSyntax& allOf = contentOf<AllOfSyntax>(syntax, anyOf.operands[0]);
    expectEqual(allOf.operands.size(), std::size_t{2});
    const NotSyntax& negation = contentOf<NotSyntax>(syntax, allOf.operands[0]);
    contentOf<ComparisonSyntax>(syntax, negation.operand);
    contentOf<ComparisonSyntax>(syntax, anyOf.operands[1]);
}

TEST_CASE(parserGivesArithmeticTheUsualPrecedence)
{
    const PatternSyntax syntax = parsedExpression("a", "1 + 2 * n - -m % 3 == (1 + 2) * n");
    const ComparisonSyntax& comparison = contentOf<ComparisonSyntax>(syntax, *syntax.rules[0].condition);
    const ArithmeticSyntax& difference = contentOf<ArithmeticSyntax>(syntax, comparison.terms[0]);
    expectTrue(difference.operation == ArithmeticOperation::Difference, "1 + 2*n  -  (-m % 3)");
    const ArithmeticSyntax& sum = contentOf<ArithmeticSyntax>(syntax, difference.left);
    expectTrue(sum.operation == ArithmeticOperation::Sum, "1  +  2*n");
    expectTrue(contentOf<ArithmeticSyntax>(syntax, sum.right).operation == ArithmeticOperation::Product, "2 * n");
    const ArithmeticSyntax& remainder = contentOf<ArithmeticSyntax>(syntax, difference.right);
    expectTrue(remainder.operation == ArithmeticOperation::Remainder, "(-m) % 3");
    contentOf<OppositeSyntax>(syntax, remainder.left);
    const ArithmeticSyntax& product = contentOf<ArithmeticSyntax>(syntax, comparison.terms[1]);
    expectTrue(product.operation == ArithmeticOperation::Product && contentOf<ArithmeticSyntax>(syntax, product.left).operation == ArithmeticOperation::Sum, "(1 + 2) * n");
}

TEST_CASE(parserChainsComparisons)
{
    const PatternSyntax syntax = parsedExpression("a", "0 <= n < m == p");
    const ComparisonSyntax& comparison = contentOf<ComparisonSyntax>(syntax, *syntax.rules[0].condition);
    expectEqual(comparison.terms.size(), std::size_t{4});
    expectTrue(comparison.comparators == std::vector{Comparator::LessOrEqual, Comparator::Less, Comparator::Equal}, "three links");
}

TEST_CASE(parserAcceptsParenthesesAroundConditionsAndAroundNumbers)
{
    const PatternSyntax syntax = parsedExpression("a", "(n < m or (n) == 2 * (m + 1)) and not (n == 0)");
    const AllOfSyntax& allOf = contentOf<AllOfSyntax>(syntax, *syntax.rules[0].condition);
    contentOf<AnyOfSyntax>(syntax, allOf.operands[0]);
    contentOf<NotSyntax>(syntax, allOf.operands[1]);
}

TEST_CASE(parserRefusesIllFormedConditions)
{
    const auto expectRefusedCondition = [](std::string condition, std::string_view place, std::string_view partOfTheMessage, std::source_location location = std::source_location::current()) {
        expectRefusal({"a{n}b{m}", std::move(condition)}, place, partOfTheMessage, location);
    };
    expectRefusedCondition("n", "condition, column 1", "a condition is expected here, and this is a number; compare it with something, as in n <= m");
    expectRefusedCondition("n + 1", "condition, column 1", "a condition is expected here");
    expectRefusedCondition("n ==", "condition, column 5", "expected a number, a variable or `(`, found the end of the condition");
    expectRefusedCondition("n == 1 and m", "condition, column 12", "a condition is expected here");
    expectRefusedCondition("(n == 1) + 2 == 3", "condition, column 1", "a number is expected here, and this is a condition");
    expectRefusedCondition("(n < m) == (m < n)", "condition, column 1", "a number is expected here");
    expectRefusedCondition("not n", "condition, column 5", "a condition is expected here");
    expectRefusedCondition("(n == 1", "condition, column 8", "expected `)` to close the parenthesis, found the end of the condition");
    expectRefusedCondition("n = 1", "condition, column 3", "a comparison is written `==`");
    expectRefusedCondition("n == 1 = 2", "condition, column 8", "a comparison is written `==`");
    expectRefusedCondition("n =< 1", "condition, column 3", "`=<` is written `<=`");
    expectRefusedCondition("n => 1", "condition, column 3", "`=>` is written `>=`");
    expectRefusedCondition("m == 2n + 1", "condition, column 6", "a product is written with its sign, as in 2*n");
    expectRefusedCondition("m == 2(n + 1)", "condition, column 6", "a product is written with its sign, as in 2*n");
    expectRefusal("a{n}b{2n}", "expression, column 7", "a product is written with its sign, as in 2*n");
    expectRefusedCondition("n == <A>", "condition, column 6", "expected a number, a variable or `(`, found `<`");
    expectRefusedCondition("n == 1 2", "condition, column 8", "the condition is complete before this: an integer cannot follow it");
    expectRefusedCondition("n == 1 m", "condition, column 8", "the condition is complete before this: a name cannot follow it");
    expectRefusedCondition("n == 1 )", "condition, column 8", "the condition is complete before this: `)` cannot follow it");
    expectRefusedCondition("n == 1, m == 2", "condition, column 7", "the condition is complete before this: `,` cannot follow it");
    expectRefusedCondition("n == 1 }", "condition, column 8", "the condition is complete before this: `}` cannot follow it");
}

// ─── Nesting ─────────────────────────────────────────────────────────────────

TEST_CASE(parserRefusesWhatIsNestedTooDeeply)
{
    const auto parse = [](std::string expression, std::string condition) {
        const std::vector<RuleSource> rules{{"", std::move(expression), std::move(condition)}};
        return parseRules(rules);
    };
    const auto isParsed = [&](std::string expression, std::string condition = {}) { return parse(std::move(expression), std::move(condition)).has_value(); };
    const auto isRefusedForItsNesting = [&](std::string expression, std::string condition = {}) {
        const auto syntax = parse(std::move(expression), std::move(condition));
        return !syntax && syntax.error().size() == 1 && syntax.error()[0].message.contains("nested more than 256 levels deep");
    };
    expectTrue(isParsed(repeated("(", 256) + "a" + repeated(")", 256)), "256 parentheses");
    expectTrue(isRefusedForItsNesting(repeated("(", 257) + "a" + repeated(")", 257)), "257 parentheses");
    expectTrue(isParsed(repeated("(", 255) + "a" + repeated(")?", 255)), "255 suffixes around one character");
    expectTrue(isRefusedForItsNesting(repeated("(", 256) + "a" + repeated(")?", 256)), "256 suffixes around one character");
    expectTrue(isParsed("a{n}", "n == 0" + repeated(" + 0", 200)), "a sum of 201 terms");
    expectTrue(isRefusedForItsNesting("a{n}", "n == 0" + repeated(" + 0", 300)), "a sum of 301 terms");
    expectTrue(isRefusedForItsNesting("a{n}", repeated("not ", 300) + "n == 0"), "300 negations");
    expectTrue(isRefusedForItsNesting("a{n}", "n == " + repeated("-", 300) + "1"), "300 minus signs");
    expectTrue(isRefusedForItsNesting("a{n}", repeated("(", 300) + "n == 0" + repeated(")", 300)), "300 parentheses in a condition");
    expectTrue(isRefusedForItsNesting("a{" + repeated("(", 300) + "n" + repeated(")", 300) + "}"), "300 parentheses in a count");
    expectTrue(isRefusedForItsNesting(repeated("(", 100000)) && isRefusedForItsNesting("a{" + repeated("(", 100000) + "}") && isRefusedForItsNesting("a{" + repeated("-", 100000) + "1}")
            && isRefusedForItsNesting("a{n}", repeated("(", 100000)) && isRefusedForItsNesting("a{n}", repeated("not ", 100000)) && isRefusedForItsNesting("a{n}", "n == " + repeated("-", 100000))
            && isRefusedForItsNesting("a{n}", "n == 0" + repeated(" * 1", 100000)),
        "a hundred thousand levels are refused like three hundred");
    expectTrue(isParsed(repeated("ab|", 50000) + "c", "n == 0" + repeated(" and n == 0", 50000)), "what is long without being nested is read");
}

TEST_CASE(parserLeavesTheDeepestAcceptedNestingToTheTranslator)
{
    const auto optional = PatternTesting::compile(repeated("(", 255) + "a" + repeated(")?", 255));
    expectTrue(optional && optional->accepts("a") && optional->accepts("") && !optional->accepts("aa"), "255 times optional is optional");
    const auto parentheses = PatternTesting::compile({repeated("(", 256) + "a{n}b{n}" + repeated(")", 256), repeated("(", 250) + "n >= 1" + repeated(")", 250)});
    expectTrue(parentheses && parentheses->accepts("aabb") && !parentheses->accepts(""), "parentheses change nothing");
    const auto sum = PatternTesting::compile({"a{n}", "n == 0" + repeated(" + 1", 200)});
    expectTrue(sum && sum->accepts(std::string(200, 'a')) && !sum->accepts(std::string(199, 'a')), "a sum of 201 terms is computed");
}
