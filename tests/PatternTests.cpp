#include "Algex/Algex.hpp"
#include "tools/PatternTesting.hpp"

#include <cstddef>
#include <cstdint>
#include <format>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

using namespace Algex;
using PatternTesting::compiled;
using Testing::expectEqual;
using Testing::expectTrue;

TEST_CASE(patternCompilesTheThreeExamplesInOneSource)
{
    const Pattern pattern = compiled(R"(
        # The examples of the specification, as three rules of one pattern.
        S   = '(' S ')' S | ''
        ABC = 'a'{n} 'b'{n} 'c'{n}
        SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m
    )");
    const KernelPattern& kernel = pattern.kernel();
    expectEqual(kernel.rules.size(), std::size_t{3});
    expectTrue(pattern.accepts("(())") && !pattern.accepts("abc"), "the first rule is the start rule");
    expectTrue(pattern.ruleAccepts(*kernel.indexOfRuleNamed("ABC"), U"aabbcc") && !pattern.ruleAccepts(*kernel.indexOfRuleNamed("ABC"), U"aabbc"), "ABC");
    expectTrue(pattern.ruleAccepts(*kernel.indexOfRuleNamed("SUM"), U"abaa") && !pattern.ruleAccepts(*kernel.indexOfRuleNamed("SUM"), U"aba"), "SUM");
    expectEqual(pattern.describeKernel(), "S = '(' S ')' S | ''\nABC = 'a'{n} 'b'{n} 'c'{n}\nSUM = 'a'{n} 'b'{m} 'a'{p} where -n - m + p <= 0 and n + m - p <= 0\n");
}

TEST_CASE(patternReportsASyntaxErrorAlone)
{
    const auto pattern = Pattern::compile("A = ('a'\nB = C");
    expectTrue(!pattern.has_value() && pattern.error().size() == 1, "the parser stops at the first error");
    expectEqual(describeDiagnostic(pattern.error().front(), "A = ('a'\nB = C"), "line 2, column 1: expected `)` to close the parenthesis, found a name\n  B = C\n  ^");
}

TEST_CASE(patternReportsEveryStaticError)
{
    const std::string_view source = "A = B 'a'{n} where m > 0\nC = ('a'{k})*";
    const auto pattern = Pattern::compile(source);
    expectTrue(!pattern.has_value(), "the pattern is refused");
    expectEqual(PatternTesting::describeEach(pattern.error(), source),
        "line 1, column 5: rule B is not defined; a text to match goes between quotes\n"
        "  A = B 'a'{n} where m > 0\n"
        "      ^\n"
        "line 1, column 20: variable m counts nothing: no repetition of this rule is written {m}. A variable that only helps a condition is declared by ''{m}\n"
        "  A = B 'a'{n} where m > 0\n"
        "                     ^\n"
        "line 2, column 5: a repetition counted by a variable cannot be inside a loop: every turn would need its own value. "
        "Give the loop body its own rule, or its own scope with ( \u2026 where \u2026 )\n"
        "  C = ('a'{k})*\n"
        "      ^^^^^^^^\n");
}

TEST_CASE(patternCompilationAnswersForAnyText)
{
    constexpr std::string_view anyPieces[] = {"A", "B", " = ", " = ", "'a'", "'ab'", "''", "[ab]", "[^a]", ".", "\\d", "(", ")", " | ", "*", "+", "?", "{n}", "{m}", "{2}", "{1,2}",
        "{,2}", "{2,}", "{n,}", "{n,m}", "{n+1}", "{n%2}", "{3,1}", " where ", "n", "m", "q", " == ", " != ", " < ", " >= ", " + ", " - ", " * ", " % ", "0", "2", "7", " and ", " or ",
        " not ", "''{q}", "\n", "#x\n", "{", "}", ",", "'", "[", "]", "\\", "é", "\xFF", "9223372036854775807", "{1001}"};
    constexpr std::string_view matchingPieces[] = {"'a'", "'ab'", "''", "[ab]", ".", "A", "('a' | 'b')", "('b'{k} where k % 2 == 1)", "'a'{n}", "'b'{m}", "'a'{n+1}", "[ab]{n,}"};
    constexpr std::string_view suffixes[] = {"", "", "", "*", "+", "?", "{2}", "{1,2}", "{,2}", "{2,}", "{n}", "{1001}"};
    constexpr std::string_view conditions[] = {"", "", " where n >= 1", " where n == m + 1", " where n % 2 == 0 or m > 3", " where q < n"};
    PatternTesting::RepeatableRandom random(20261218);
    const auto oneOf = [&](const auto& choices) { return choices[random.below(static_cast<std::uint32_t>(std::size(choices)))]; };
    const auto textOfAnyPieces = [&] {
        std::string source = random.oneTimeIn(2) ? "A = " : "";
        for (int pieceCount = random.between(1, 12); pieceCount > 0; --pieceCount) {
            source += oneOf(anyPieces);
        }
        return source;
    };
    const auto textShapedLikeARule = [&] {
        std::string source = "A = 'a'{n} 'b'{m} ";
        for (int pieceCount = random.between(1, 5); pieceCount > 0; --pieceCount) {
            source += std::string(oneOf(matchingPieces)) + std::string(oneOf(suffixes)) + (random.oneTimeIn(4) ? " | " : " ");
        }
        return source + "'b'" + std::string(oneOf(conditions));
    };

    int compiledCount = 0;
    int refusedCount = 0;
    for (int trial = 0; trial < 4000; ++trial) {
        const std::string source = trial % 2 == 0 ? textOfAnyPieces() : textShapedLikeARule();
        const auto pattern = Pattern::compile(source);
        if (pattern) {
            ++compiledCount;
            expectTrue(wellFormednessViolations(pattern->kernel()).empty(), "a pattern that compiles has a well-formed kernel: " + source);
            continue;
        }
        ++refusedCount;
        expectTrue(!pattern.error().empty(), "a refusal gives a reason: " + source);
        for (const Diagnostic& diagnostic : pattern.error()) {
            const bool spanIsInsideTheSource = diagnostic.span.begin <= diagnostic.span.end && diagnostic.span.end <= source.size();
            expectTrue(spanIsInsideTheSource && !diagnostic.message.empty() && !describeDiagnostic(diagnostic, source).empty(), "a diagnostic shows a place of the source: " + source);
        }
    }
    expectTrue(compiledCount > 400 && refusedCount > 400, std::format("the random texts hold patterns and refused texts ({} and {})", compiledCount, refusedCount));
}

TEST_CASE(patternCanBeCopiedAndMoved)
{
    Pattern original = compiled("A = 'a'{n} 'b'{n}");
    const Pattern copy = original;
    const Pattern moved = std::move(original);
    expectTrue(copy.accepts("aabb") && moved.accepts("aabb") && !copy.accepts("aab"), "both answer like the original");
}

TEST_CASE(libraryVersionIsADottedNumber)
{
    const std::string_view version = libraryVersion();
    expectTrue(!version.empty() && version.find('.') != std::string_view::npos && version.front() >= '0' && version.front() <= '9', "a version such as 0.0.0");
}
