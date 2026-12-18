#include "Algex/Algex.hpp"
#include "Algex/PatternLexer.hpp"
#include "tools/PatternTesting.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace Algex;
using PatternTesting::expectDiagnostic;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

std::vector<TokenKind> kindsOf(std::string_view patternSource)
{
    const auto tokens = tokenizePattern(patternSource);
    Testing::expectTrue(tokens.has_value(), "the source has no lexical error");
    std::vector<TokenKind> kinds;
    for (const Token& token : *tokens) {
        kinds.push_back(token.kind);
    }
    return kinds;
}

Token onlyTokenOf(std::string_view patternSource)
{
    const auto tokens = tokenizePattern(patternSource);
    Testing::expectTrue(tokens.has_value() && tokens->size() == 2, "the source is one token");
    return tokens->front();
}

PatternSyntax parsed(std::string_view patternSource)
{
    auto syntax = parsePattern(patternSource);
    Testing::expectTrue(syntax.has_value(), "the source has no syntax error");
    return std::move(*syntax);
}

template <class Content>
const Content& contentOf(const PatternSyntax& syntax, SyntaxIndex node)
{
    Testing::expectTrue(std::holds_alternative<Content>(syntax.nodes[node].content), "the node has the expected kind");
    return std::get<Content>(syntax.nodes[node].content);
}

}

// ─── Tokens ──────────────────────────────────────────────────────────────────

TEST_CASE(lexerReadsEveryKindOfToken)
{
    using enum TokenKind;
    expectTrue(kindsOf("S = '(' S ')' S | ''")
            == std::vector{Identifier, Equals, QuotedText, Identifier, QuotedText, Identifier, Bar, QuotedText, EndOfSource},
        "the balanced parentheses");
    expectTrue(kindsOf("A = [a-z]{n,2*m+1}? . * + where n % 3 == 1 and not (n != m or n < m) and n <= m and n > 0 and n >= 0 , -")
            == std::vector{Identifier, Equals, CharacterSetLiteral, LeftBrace, Identifier, Comma, IntegerLiteral, Star, Identifier, Plus, IntegerLiteral, RightBrace,
                   QuestionMark, CharacterSetLiteral, Star, Plus, Where, Identifier, Percent, IntegerLiteral, EqualEqual, IntegerLiteral, And, Not, LeftParenthesis,
                   Identifier, NotEqual, Identifier, Or, Identifier, Less, Identifier, RightParenthesis, And, Identifier, LessOrEqual, Identifier, And, Identifier,
                   Greater, IntegerLiteral, And, Identifier, GreaterOrEqual, IntegerLiteral, Comma, Minus, EndOfSource},
        "every operator");
}

TEST_CASE(lexerSkipsSpacesLineBreaksAndComments)
{
    using enum TokenKind;
    expectTrue(kindsOf("# a comment\n  A\t=\r\n 'a' # another one\n# the last one") == std::vector{Identifier, Equals, QuotedText, EndOfSource}, "comments run to the end of the line");
    expectTrue(kindsOf("") == std::vector{EndOfSource}, "the empty source");
    expectTrue(kindsOf("   # only a comment") == std::vector{EndOfSource}, "a source made of a comment");
}

TEST_CASE(lexerKeepsTheSpanOfEachToken)
{
    const auto tokens = tokenizePattern("Ab = 'x'");
    expectTrue(tokens.has_value(), "no lexical error");
    expectTrue((*tokens)[0].span == SourceSpan{0, 2} && (*tokens)[1].span == SourceSpan{3, 4} && (*tokens)[2].span == SourceSpan{5, 8} && (*tokens)[3].span == SourceSpan{8, 8},
        "the spans are byte offsets");
}

TEST_CASE(lexerReadsIdentifiersKeywordsAndIntegers)
{
    expectEqual(onlyTokenOf("_rule_1").identifier, "_rule_1");
    expectTrue(onlyTokenOf("whereabouts").kind == TokenKind::Identifier, "a name that starts like a keyword");
    expectTrue(onlyTokenOf("where").kind == TokenKind::Where && onlyTokenOf("and").kind == TokenKind::And && onlyTokenOf("or").kind == TokenKind::Or
            && onlyTokenOf("not").kind == TokenKind::Not,
        "the four keywords");
    expectEqual(onlyTokenOf("9223372036854775807").integerValue, Integer{9223372036854775807});
    expectEqual(onlyTokenOf("007").integerValue, Integer{7});
    expectDiagnostic("A = 'a'{9223372036854775808}", 1, 9, "too large");
}

TEST_CASE(lexerDecodesQuotedTextsAndTheirEscapes)
{
    expectTrue(onlyTokenOf("''").quotedCharacters.empty(), "the empty word");
    expectTrue(onlyTokenOf("'a b'").quotedCharacters == U"a b", "spaces are kept");
    expectTrue(onlyTokenOf("'\u00E9\U0001F600'").quotedCharacters == U"\u00E9\U0001F600", "characters outside ASCII");
    expectTrue(onlyTokenOf(R"('\n\r\t\0\\\'\"\.\u{41}\u{1F600}')").quotedCharacters == std::u32string(U"\n\r\t\0\\'\".A\U0001F600", 10), "every escape");
    expectTrue(onlyTokenOf("'#'").quotedCharacters == U"#", "a # inside quotes is not a comment");
}

TEST_CASE(lexerRefusesIllFormedQuotedTexts)
{
    expectDiagnostic("A = 'abc", 1, 5, "not closed");
    expectDiagnostic("A = 'abc\n'", 1, 5, "not closed");
    expectDiagnostic(R"(A = 'a\qb')", 1, 7, "unknown escape");
    expectDiagnostic(R"(A = 'a\db')", 1, 7, "character set cannot be written inside quotes");
    expectDiagnostic(R"(A = '\u41')", 1, 6, "in braces");
    expectDiagnostic(R"(A = '\u{}')", 1, 6, "in braces");
    expectDiagnostic(R"(A = '\u{D800}')", 1, 6, "not a Unicode character");
    expectDiagnostic(R"(A = '\u{110000}')", 1, 6, "not a Unicode character");
    expectDiagnostic(R"(A = '\u{1234567}')", 1, 6, "at most six");
    expectDiagnostic("A = 'a\\", 1, 7, "backslash");
    expectDiagnostic(std::string("A = '\xFF'"), 1, 6, "not valid UTF-8");
}

TEST_CASE(lexerBuildsCharacterSets)
{
    const auto setOf = [](std::string_view source) { return onlyTokenOf(source).characterSet; };
    expectTrue(setOf("[abc]") == CharacterSet::ofRange(U'a', U'c'), "listed characters");
    expectTrue(setOf("[a-cx]").contains(U'b') && setOf("[a-cx]").contains(U'x') && !setOf("[a-cx]").contains(U'd'), "a range and a character");
    expectTrue(setOf("[^a-c]") == CharacterSet::ofRange(U'a', U'c').complement(), "a complement");
    expectTrue(setOf("[]").isEmpty(), "the empty set");
    expectTrue(setOf("[^]") == CharacterSet::everyCharacter(), "the complement of the empty set");
    expectTrue(setOf(".") == CharacterSet::everyCharacter(), "the dot is every character, line breaks included");
    expectTrue(setOf("[a-]").contains(U'-') && setOf("[-a]").contains(U'-') && setOf(R"([a\-z])").contains(U'-') && !setOf(R"([a\-z])").contains(U'b'), "a literal dash");
    expectTrue(setOf(R"([\]\[\^\\])") == [] {
        CharacterSet expected = CharacterSet::ofRange(U'[', U'^');
        return expected;
    }(), "escaped brackets, caret and backslash");
    expectTrue(setOf(R"(\d)") == CharacterSet::ofRange(U'0', U'9'), "\\d");
    expectTrue(setOf(R"(\w)").contains(U'_') && setOf(R"(\w)").contains(U'Z') && !setOf(R"(\w)").contains(U'-') && !setOf(R"(\w)").contains(U'\u00E9'), "\\w is ASCII");
    expectTrue(setOf(R"(\s)").contains(U' ') && setOf(R"(\s)").contains(U'\n') && !setOf(R"(\s)").contains(U'a'), "\\s");
    expectTrue(setOf(R"([\d_a-f])").contains(U'7') && setOf(R"([\d_a-f])").contains(U'_') && setOf(R"([\d_a-f])").contains(U'e'), "a shorthand inside a set");
    expectTrue(setOf(R"([\u{E9}-\u{EB}])") == CharacterSet::ofRange(0xE9, 0xEB), "a range between escapes");
    expectTrue(setOf("[a'b]").contains(U'\''), "a quote needs no escape inside a set");
}

TEST_CASE(lexerRefusesIllFormedCharacterSets)
{
    expectDiagnostic("A = [abc", 1, 5, "not closed");
    expectDiagnostic("A = [abc\n]", 1, 5, "not closed");
    expectDiagnostic("A = [z-a]", 1, 6, "reversed");
    expectDiagnostic(R"(A = [a-\d])", 1, 6, "one character on each side");
    expectDiagnostic("A = [a-", 1, 5, "not closed");
    expectDiagnostic(R"(A = \n)", 1, 5, "outside quotes");
}

TEST_CASE(lexerRefusesCharactersThatBelongToNoToken)
{
    expectDiagnostic("A = 'a' ; B = 'b'", 1, 9, "unexpected character ;");
    expectDiagnostic("A = 'a' ! 'b'", 1, 9, "`!` is only part of `!=`");
    expectDiagnostic("A = \u00E9", 1, 5, "unexpected character \u00E9");
    expectDiagnostic("A = \"a\"", 1, 5, "between quotes");
}

// ─── Rules and what they match ───────────────────────────────────────────────

TEST_CASE(parserReadsRulesWithoutSeparators)
{
    const PatternSyntax syntax = parsed("S = A B\nA = 'a' B = 'b'\n   C = S where 1 <= 2 D = ''");
    expectEqual(syntax.rules.size(), std::size_t{5});
    expectEqual(syntax.rules[0].name, "S");
    expectEqual(syntax.rules[2].name, "B");
    expectEqual(contentOf<SequenceSyntax>(syntax, syntax.rules[0].body).items.size(), std::size_t{2});
    expectTrue(syntax.rules[3].condition.has_value() && !syntax.rules[0].condition.has_value(), "only C has a condition");
    expectTrue(syntax.rules[1].nameSpan == SourceSpan{8, 9}, "the span of a rule name");
}

TEST_CASE(parserGivesChoiceTheLowestPrecedenceAndSuffixesTheHighest)
{
    const PatternSyntax syntax = parsed("A = 'a' 'b'* | 'c'+ 'd'? | 'e'");
    const ChoiceSyntax& choice = contentOf<ChoiceSyntax>(syntax, syntax.rules[0].body);
    expectEqual(choice.branches.size(), std::size_t{3});
    const SequenceSyntax& first = contentOf<SequenceSyntax>(syntax, choice.branches[0]);
    expectTrue(contentOf<QuotedTextSyntax>(syntax, first.items[0]).characters == U"a", "the first item is the text a");
    expectTrue(contentOf<QuotedTextSyntax>(syntax, contentOf<StarSyntax>(syntax, first.items[1]).body).characters == U"b", "the star holds b only");
    const SequenceSyntax& second = contentOf<SequenceSyntax>(syntax, choice.branches[1]);
    contentOf<PlusSyntax>(syntax, second.items[0]);
    contentOf<OptionalSyntax>(syntax, second.items[1]);
    contentOf<QuotedTextSyntax>(syntax, choice.branches[2]);
}

TEST_CASE(parserGroupsWithParentheses)
{
    const PatternSyntax syntax = parsed("A = ('a' | 'b')* 'c'");
    const SequenceSyntax& sequence = contentOf<SequenceSyntax>(syntax, syntax.rules[0].body);
    const StarSyntax& star = contentOf<StarSyntax>(syntax, sequence.items[0]);
    expectEqual(contentOf<ChoiceSyntax>(syntax, star.body).branches.size(), std::size_t{2});
    expectTrue(syntax.nodes[star.body].span == SourceSpan{4, 15}, "the span of a group covers its parentheses");
}

TEST_CASE(parserStacksSuffixes)
{
    const PatternSyntax syntax = parsed("A = 'a'{2}{3}*?");
    const OptionalSyntax& optional = contentOf<OptionalSyntax>(syntax, syntax.rules[0].body);
    const StarSyntax& star = contentOf<StarSyntax>(syntax, optional.body);
    const CountedRepetitionSyntax& outer = contentOf<CountedRepetitionSyntax>(syntax, star.body);
    const CountedRepetitionSyntax& inner = contentOf<CountedRepetitionSyntax>(syntax, outer.body);
    expectEqual(contentOf<IntegerSyntax>(syntax, *outer.leastCount).value, Integer{3});
    expectEqual(contentOf<IntegerSyntax>(syntax, *inner.leastCount).value, Integer{2});
}

TEST_CASE(parserReadsTheFourShapesOfCount)
{
    const PatternSyntax syntax = parsed("A = 'a'{n} 'b'{2,} 'c'{,m} 'd'{n+1,2*m}");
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
}

TEST_CASE(parserReadsAScopeInParentheses)
{
    const PatternSyntax syntax = parsed("A = ('a'{n} where n >= 5) | 'x'");
    const ChoiceSyntax& choice = contentOf<ChoiceSyntax>(syntax, syntax.rules[0].body);
    const ScopeSyntax& scope = contentOf<ScopeSyntax>(syntax, choice.branches[0]);
    contentOf<CountedRepetitionSyntax>(syntax, scope.body);
    contentOf<ComparisonSyntax>(syntax, scope.condition);
    expectTrue(!syntax.rules[0].condition.has_value(), "the condition belongs to the parentheses, not to the rule");
}

TEST_CASE(parserRefusesIllFormedRules)
{
    expectDiagnostic("", 1, 1, "at least one rule");
    expectDiagnostic("# nothing but a comment", 1, 24, "at least one rule");
    expectDiagnostic("'a'", 1, 1, "expected a rule name");
    expectDiagnostic("where = 'a'", 1, 1, "expected a rule name, found `where`");
    expectDiagnostic("A 'a'", 1, 3, "expected `=` after the rule name A");
    expectDiagnostic("A =", 1, 4, "expected something to match, found the end of the pattern");
    expectDiagnostic("A = 'a' |", 1, 10, "the empty word is written ''");
    expectDiagnostic("A = | 'a'", 1, 5, "expected something to match");
    expectDiagnostic("A = 'a' B = 'b' | ", 1, 19, "expected something to match");
    expectDiagnostic("A = ('a'", 1, 9, "expected `)` to close the parenthesis");
    expectDiagnostic("A = ()", 1, 6, "expected something to match");
    expectDiagnostic("A = 'a')", 1, 8, "unexpected token: `)` (in rule A)");
    expectDiagnostic("A = *", 1, 5, "expected something to match, found `*`");
    expectDiagnostic("A = 'a'{}", 1, 8, "expected a count between the braces");
    expectDiagnostic("A = 'a'{2", 1, 10, "expected `}` to close the count");
    expectDiagnostic("A = 'a'{2,3,4}", 1, 12, "expected `}` to close the count");
    expectDiagnostic("A = 'a'{,}", 1, 10, "expected a number, a variable or `(`");
    expectDiagnostic("A = 'a' where n == 1 2", 1, 22, "unexpected token: an integer (in rule A)");
    expectDiagnostic("A = 'a' == 'b'", 1, 9, "unexpected token: `==` (in rule A)");
}

// ─── Counts and conditions ───────────────────────────────────────────────────

TEST_CASE(parserGivesConditionsTheUsualPrecedence)
{
    const PatternSyntax syntax = parsed("A = 'a' where not n == 1 and m < 2 or p >= 3");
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
    const PatternSyntax syntax = parsed("A = 'a' where 1 + 2 * n - -m % 3 == (1 + 2) * n");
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
    const PatternSyntax syntax = parsed("A = 'a' where 0 <= n < m == p");
    const ComparisonSyntax& comparison = contentOf<ComparisonSyntax>(syntax, *syntax.rules[0].condition);
    expectEqual(comparison.terms.size(), std::size_t{4});
    expectTrue(comparison.comparators == std::vector{Comparator::LessOrEqual, Comparator::Less, Comparator::Equal}, "three links");
}

TEST_CASE(parserAcceptsParenthesesAroundConditionsAndAroundNumbers)
{
    const PatternSyntax syntax = parsed("A = 'a' where (n < m or (n) == 2 * (m + 1)) and not (n == 0)");
    const AllOfSyntax& allOf = contentOf<AllOfSyntax>(syntax, *syntax.rules[0].condition);
    contentOf<AnyOfSyntax>(syntax, allOf.operands[0]);
    contentOf<NotSyntax>(syntax, allOf.operands[1]);
}

TEST_CASE(parserStopsAConditionWhereTheNextRuleStarts)
{
    const PatternSyntax syntax = parsed("A = 'a'{n} where n == m\nB = 'b'");
    expectEqual(syntax.rules.size(), std::size_t{2});
    expectEqual(contentOf<ComparisonSyntax>(syntax, *syntax.rules[0].condition).terms.size(), std::size_t{2});
}

TEST_CASE(parserRefusesIllFormedConditions)
{
    expectDiagnostic("A = 'a' where", 1, 14, "expected a number, a variable or `(`");
    expectDiagnostic("A = 'a' where n", 1, 15, "a condition is expected here, and this is a number");
    expectDiagnostic("A = 'a' where n + 1", 1, 15, "a condition is expected here");
    expectDiagnostic("A = 'a' where n ==", 1, 19, "expected a number, a variable or `(`");
    expectDiagnostic("A = 'a' where n == 1 and m", 1, 26, "a condition is expected here");
    expectDiagnostic("A = 'a' where (n == 1) + 2 == 3", 1, 15, "a number is expected here, and this is a condition");
    expectDiagnostic("A = 'a' where (n < m) == (m < n)", 1, 15, "a number is expected here");
    expectDiagnostic("A = 'a' where not n", 1, 19, "a condition is expected here");
    expectDiagnostic("A = 'a' where (n == 1", 1, 22, "expected `)` to close the parenthesis");
    expectDiagnostic("A = 'a'{n == 1}", 1, 11, "expected `}` to close the count");
    expectDiagnostic("A = 'a'{(n == 1)}", 1, 9, "a number is expected here");
    expectDiagnostic("A = 'a' where n = 1", 1, 17, "a comparison is written `==`");
    expectDiagnostic("A = 'a' where n == 1 = 2", 1, 22, "a comparison is written `==`");
    expectDiagnostic("A = 'a' where n == 'a'", 1, 20, "expected a number, a variable or `(`");
}

TEST_CASE(parserRefusesWhatIsNestedTooDeeply)
{
    const auto repeated = [](std::string_view text, std::size_t count) {
        std::string repetition;
        for (std::size_t turn = 0; turn < count; ++turn) {
            repetition += text;
        }
        return repetition;
    };
    const auto isRefusedForItsNesting = [](const std::string& source) {
        const auto syntax = parsePattern(source);
        return !syntax && syntax.error().message.contains("nested more than 256 levels deep");
    };
    expectTrue(parsePattern("A = " + repeated("(", 256) + "'a'" + repeated(")", 256)).has_value(), "256 parentheses");
    expectTrue(isRefusedForItsNesting("A = " + repeated("(", 257) + "'a'" + repeated(")", 257)), "257 parentheses");
    expectTrue(parsePattern("A = 'a'" + repeated("?", 255)).has_value(), "255 suffixes on one item");
    expectTrue(isRefusedForItsNesting("A = 'a'" + repeated("?", 256)), "256 suffixes on one item");
    expectTrue(parsePattern("A = 'a'{n} where n == 0" + repeated(" + 0", 200)).has_value(), "a sum of 201 terms");
    expectTrue(isRefusedForItsNesting("A = 'a'{n} where n == 0" + repeated(" + 0", 300)), "a sum of 301 terms");
    expectTrue(isRefusedForItsNesting("A = 'a'{n} where" + repeated(" not", 300) + " n == 0"), "300 negations");
    expectTrue(isRefusedForItsNesting("A = 'a'{n} where n == " + repeated("-", 300) + "1"), "300 minus signs");
    expectTrue(isRefusedForItsNesting("A = 'a'{n} where " + repeated("(", 300) + "n == 0" + repeated(")", 300)), "300 parentheses in a condition");
    for (const std::string& source : {"A = " + repeated("(", 100000), "A = 'a'{n} where " + repeated("(", 100000), "A = 'a'{n} where " + repeated("not ", 100000),
             "A = 'a'{n} where n == " + repeated("-", 100000), "A = 'a'" + repeated("*", 100000), "A = 'a'{n} where n == 0" + repeated(" * 1", 100000)}) {
        expectTrue(isRefusedForItsNesting(source), "a hundred thousand levels are refused like three hundred");
    }
}

TEST_CASE(parserLeavesTheDeepestAcceptedNestingToTheTranslator)
{
    const auto repeated = [](std::string_view text, std::size_t count) {
        std::string repetition;
        for (std::size_t turn = 0; turn < count; ++turn) {
            repetition += text;
        }
        return repetition;
    };
    const auto optional = Pattern::compile("A = 'a'" + repeated("?", 255));
    expectTrue(optional && optional->accepts("a") && optional->accepts("") && !optional->accepts("aa"), "255 times optional is optional");
    const auto parentheses = Pattern::compile("A = " + repeated("(", 256) + "'a'{n} 'b'{n}" + repeated(")", 256) + " where " + repeated("(", 250) + "n >= 1" + repeated(")", 250));
    expectTrue(parentheses && parentheses->accepts("aabb") && !parentheses->accepts(""), "parentheses change nothing");
    const auto sum = Pattern::compile("A = 'a'{n} where n == 0" + repeated(" + 1", 200));
    expectTrue(sum && sum->accepts(std::string(200, 'a')) && !sum->accepts(std::string(199, 'a')), "a sum of 201 terms is computed");
}
