#include "Algex/Algex.hpp"
#include "tools/TestFramework.hpp"

#include <algorithm>

#include <fstream>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

struct ConformanceCase {
    std::size_t lineNumber = 0;
    std::string pattern;
    std::string text;
    std::string expected;
    std::string options;
};

std::string unescape(std::string_view field)
{
    std::string result;
    for (std::size_t index = 0; index < field.size(); ++index) {
        if (field[index] != '\\' || index + 1 == field.size()) {
            result += field[index];
            continue;
        }
        const char escaped = field[++index];
        result += escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped;
    }
    return result;
}

std::vector<std::string_view> splitTabs(std::string_view line)
{
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', start);
        fields.push_back(line.substr(start, tab == std::string_view::npos ? std::string_view::npos : tab - start));
        if (tab == std::string_view::npos) {
            return fields;
        }
        start = tab + 1;
    }
}

std::vector<ConformanceCase> loadCases(const std::string& path)
{
    std::ifstream file(path);
    std::vector<ConformanceCase> cases;
    std::string line;
    std::size_t lineNumber = 0;
    while (std::getline(file, line)) {
        ++lineNumber;
        if (line.empty() || line.starts_with('#')) {
            continue;
        }
        const std::vector<std::string_view> fields = splitTabs(line);
        if (fields.size() < 3) {
            continue;
        }
        cases.push_back(ConformanceCase{lineNumber,
            std::string(fields[0]),
            unescape(fields[1]),
            unescape(fields[2]),
            fields.size() > 3 ? std::string(fields[3]) : std::string()});
    }
    return cases;
}

}

ALGEX_TEST(RegexConformance, TableOfClassicRegexBehaviours)
{
    const std::vector<ConformanceCase> cases = loadCases("tests/data/RegexConformance.tsv");
    expectTrue(cases.size() > 100, "the conformance table must be loaded from the project root");
    for (const ConformanceCase& conformance : cases) {
        const std::string context = std::format("line {}: /{}/ on {}", conformance.lineNumber, conformance.pattern, quoteForDisplay(conformance.text));
        PatternOptions options;
        options.caseInsensitive = conformance.options.contains('i');
        options.multiline = conformance.options.contains('m');
        options.dotMatchesNewline = conformance.options.contains('s');
        options.extendedSyntax = conformance.options.contains('x');
        const auto pattern = Pattern::compile(conformance.pattern, {}, options);
        if (!pattern) {
            TestFramework::reportFailure(std::format("{}: {}", context, pattern.error().message()), std::source_location::current());
            continue;
        }
        const std::optional<Match> match = conformance.options.contains('W') ? pattern->matchWhole(conformance.text) : pattern->findFirst(conformance.text);
        const std::string actual = match ? std::format("[{}]", match->text()) : "NOMATCH";
        expectEqual(actual, conformance.expected, context);
    }
}

ALGEX_TEST(RegexConformance, CapturesAndNamedGroups)
{
    const auto pattern = Pattern::compile(R"((?<year>\d{4})-(?<month>\d\d)-(\d\d))");
    const auto match = pattern->findFirst("on 2026-12-03 in Paris");
    expectTrue(match.has_value(), "date found");
    expectEqual(match->start(), std::size_t{3});
    expectEqual(*match->group("year"), std::string_view("2026"));
    expectEqual(*match->group("month"), std::string_view("12"));
    expectEqual(*match->group(3), std::string_view("03"));
    expectEqual(match->groupCount(), std::size_t{3});
    expectTrue(!match->group("day").has_value(), "unknown group");
}

ALGEX_TEST(RegexConformance, LastIterationWinsForCaptures)
{
    const auto match = Pattern::compile("(?:(\\w)-)+")->matchWhole("a-b-c-");
    expectEqual(*match->group(1), std::string_view("c"));
    const auto repeated = Pattern::compile("(ab){3}")->matchWhole("ababab");
    expectEqual(repeated->groupSpan(1)->first, std::size_t{4});
    expectEqual(repeated->groupSpan(1)->second, std::size_t{6});
}

ALGEX_TEST(RegexConformance, FindAllAdvancesPastEmptyMatches)
{
    std::vector<std::string> found;
    for (const Match& match : Pattern::compile("a*")->findAll("baaa")) {
        found.emplace_back(match.text());
    }
    expectEqual(found.size(), std::size_t{3});
    expectEqual(found[0], std::string(""));
    expectEqual(found[1], std::string("aaa"));
    expectEqual(found[2], std::string(""));
    expectEqual(Pattern::compile("\\d+")->findAll("a12b345c6").size(), std::size_t{3});
}

ALGEX_TEST(RegexConformance, SyntaxErrorsPointAtTheProblem)
{
    const auto expectError = [](std::string_view pattern, std::size_t position, std::string_view fragment) {
        const auto compiled = Pattern::compile(pattern);
        expectTrue(!compiled.has_value(), std::format("/{}/ should be rejected", pattern));
        if (!compiled) {
            expectEqual(compiled.error().position(), position, std::format("error position for /{}/", pattern));
            expectTrue(compiled.error().message().contains(fragment), std::format("message `{}` for /{}/", compiled.error().message(), pattern));
        }
    };
    expectError("(ab", 0, "missing `)`");
    expectError("ab)", 2, "without a matching");
    expectError("*a", 0, "nothing to repeat");
    expectError("a**", 2, "double quantifier");
    expectError("[abc", 0, "missing `]`");
    expectError("[z-a]", 1, "reversed range");
    expectError("a{3,1}", 1, "minimum");
    expectError("\\q", 0, "unknown escape");
    expectError("{2}", 0, "literal brace");
    expectError("(?<=a+)b", 0, "bounded length");
    expectError("\\2(a)", 0, "does not exist");
    expectError("(?<x>a)(?<x>b)", 10, "already defined");
    expectError("(?z)", 2, "unknown construct");
    expectError("^*", 1, "cannot be repeated");
}

ALGEX_TEST(RegexConformance, CompileErrorDescriptionShowsACaret)
{
    const auto compiled = Pattern::compile("a{n}b{2*}");
    const std::string description = compiled.error().describe("a{n}b{2*}", "");
    expectTrue(description.contains("a{n}b{2*}\n"), "the pattern is echoed");
    expectTrue(description.contains("        ^"), "the caret points at the error");
}
