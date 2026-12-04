#include "Algex/Algex.hpp"
#include "tools/TestFramework.hpp"

#include <algorithm>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

LinearConstraint atLeastZero(std::vector<Integer> coefficients, Integer constant)
{
    return LinearConstraint{std::move(coefficients), constant, false};
}

LinearConstraint equalToZero(std::vector<Integer> coefficients, Integer constant)
{
    return LinearConstraint{std::move(coefficients), constant, true};
}

std::vector<Diagnostic> diagnosticsOf(std::string_view pattern, std::string_view condition = {}, std::source_location location = std::source_location::current())
{
    const auto compiled = Pattern::compile(pattern, condition);
    if (!compiled) {
        TestFramework::reportFailure(compiled.error().describe(pattern, condition), location);
        return {};
    }
    return compiled->diagnostics();
}

bool mentions(const std::vector<Diagnostic>& diagnostics, DiagnosticSeverity severity, std::string_view text)
{
    return std::ranges::any_of(diagnostics, [&](const Diagnostic& diagnostic) { return diagnostic.severity == severity && diagnostic.message.contains(text); });
}

std::string listed(const std::vector<Diagnostic>& diagnostics)
{
    std::string text;
    for (const Diagnostic& diagnostic : diagnostics) {
        text += diagnostic.message + " | ";
    }
    return text;
}

void expectWarning(std::string_view pattern, std::string_view condition, std::string_view text, std::source_location location = std::source_location::current())
{
    const std::vector<Diagnostic> diagnostics = diagnosticsOf(pattern, condition, location);
    if (!mentions(diagnostics, DiagnosticSeverity::Warning, text)) {
        TestFramework::reportFailure(std::format("/{}/ where `{}`: expected a warning containing `{}`, got: {}", pattern, condition, text, listed(diagnostics)), location);
    }
}

void expectSilent(std::string_view pattern, std::string_view condition = {}, std::source_location location = std::source_location::current())
{
    const std::vector<Diagnostic> diagnostics = diagnosticsOf(pattern, condition, location);
    if (!diagnostics.empty()) {
        TestFramework::reportFailure(std::format("/{}/ where `{}`: expected no diagnostic, got: {}", pattern, condition, listed(diagnostics)), location);
    }
}

}

ALGEX_TEST(Analysis, IntegerFeasibility)
{
    expectTrue(checkIntegerFeasibility({atLeastZero({1}, -3), atLeastZero({-1}, 2)}) == Feasibility::Infeasible, "x >= 3 and x <= 2");
    expectTrue(checkIntegerFeasibility({equalToZero({2, -2}, -1)}) == Feasibility::Infeasible, "2x = 2y + 1 has no integer solution");
    expectTrue(checkIntegerFeasibility({equalToZero({1, 1}, -3), atLeastZero({1, 0}, -2), atLeastZero({0, 1}, -2)}) == Feasibility::Infeasible, "x + y = 3, x >= 2, y >= 2");
    expectTrue(checkIntegerFeasibility({atLeastZero({2}, -1), atLeastZero({-2}, 1)}) == Feasibility::Infeasible, "2x >= 1 and 2x <= 1 (tightened to x >= 1 and x <= 0)");
    expectTrue(checkIntegerFeasibility({equalToZero({3, -2}, 0), atLeastZero({1, 0}, -1), atLeastZero({-1, 0}, 3)}) == Feasibility::Feasible, "3x = 2y with 1 <= x <= 3");
    expectTrue(checkIntegerFeasibility({atLeastZero({1, -1}, 0), atLeastZero({-1, 1}, 0)}) == Feasibility::Feasible, "x = y as two inequalities");
    expectTrue(checkIntegerFeasibility({}) == Feasibility::Feasible, "the empty system");
}

ALGEX_TEST(Analysis, ContradictionsAreWarnings)
{
    expectWarning("a{n}b{n}", "n > 3 and n < 2", "`n > 3` and `n < 2` contradict each other: no text can match");
    expectWarning("a{2*n}b{2*m+1}", "2*n == 2*m + 1", "can never hold: no text can match");
    expectWarning("a{n}b{m}a{p}", "p == n + m and p < n", "(m is a natural number): no text can match");
    expectWarning(R"((?<n>\d+)(?{ n < 0 }))", "", "(n is a natural number)");
    expectWarning("a{n}(?{ n != n })", "", "can never hold");
    expectWarning("(?<p>a(?&p)?b)(?{ 1 > 2 })", "", "`1 > 2` can never hold");
    expectWarning("(?:x{n}(?{ n == 1 })|y{n}(?{ n > 2 }))(?{ n > 2 })", "", "this part of the pattern can never match");
    expectWarning(R"((?<x:int>-?\d+))", "x < 0 and x >= 0", "contradict each other");
}

ALGEX_TEST(Analysis, VariablesThatAreNotAlwaysKnown)
{
    expectWarning("(a{n}|b{m})(?{ n > 1 })", "", "`n > 1` uses n, which is not known on every path (measured only in `a{n}`)");
    expectWarning("(?:a{n}b)*(?{ n > 0 })", "", "not known on every path");
    expectWarning("a{n,m}", "", "`a{n,m}` uses n and m, which no reachable part of the pattern measures, reads or deduces");
    expectWarning(R"(\k{w}(?<w>a))", "", "`\\k{w}` uses w, which is only measured or read later (`(?<w>a)`): it can never match");
    expectWarning(R"((?:(?<w>[ab]+)|b)\k{w})", "", "`\\k{w}` uses w, which is not known on every path");
    expectWarning(R"((?:(?<n[]>\d+):.{n + m},)*b{m})", "", "`.{n + m}` uses m, which is only measured or read later");
}

ALGEX_TEST(Analysis, RedundantConditionsAreNotes)
{
    const std::vector<Diagnostic> natural = diagnosticsOf("a{n}(?{ n >= 0 and n == 2 })");
    expectTrue(mentions(natural, DiagnosticSeverity::Note, "`n >= 0` always holds (n is a natural number)"), listed(natural));
    const std::vector<Diagnostic> implied = diagnosticsOf("a{n}b{m}", "n >= 1 and n > 0");
    expectTrue(mentions(implied, DiagnosticSeverity::Note, "`n > 0` always holds given `n >= 1`"), listed(implied));
    expectTrue(!mentions(implied, DiagnosticSeverity::Note, "`n >= 1` always holds"), "only the later of two equivalent conditions is reported");
    const std::vector<Diagnostic> optional = diagnosticsOf("(?:cb+|b{p})b?", "p <= 3*p");
    expectTrue(!mentions(optional, DiagnosticSeverity::Note, "always holds"), "a condition that forces a measurement is not redundant");
}

ALGEX_TEST(Analysis, OrdinaryPatternsAreSilent)
{
    expectSilent("a{n}b{m}a{p}", "p == n + m");
    expectSilent(R"(((\w+,){c}\w+\n){r})");
    expectSilent(R"((?<n>\d+):.{n},)");
    expectSilent(R"((?<a>\d+)\+(?<b>\d+)=(?<c>\d+))", "c == a + b");
    expectSilent(R"((?<a>\d+)\k{c}(?<c>\d+)(?{ c == a + 1 }))");
    expectSilent(R"((?:\k{w}(?<w>a))+)");
    expectSilent(R"((?:(?<n[]>\d+):.{n},)*)");
    expectSilent("(?:a{c[]}b)*", "sum(c) == 5");
    expectSilent(R"(\((?:[^()]|(?R))*\))");
    expectSilent("x{n}y{n,2*n}");
    expectSilent(R"((?<y>\d{4})-(?<m>\d\d)-(?<d>\d\d))", "1 <= m <= 12 and 1 <= d <= 28 + (m + m / 8) % 2 + 2 % m + 2 * (1 / m)");
}

ALGEX_TEST(Analysis, DiagnosticsPointAtTheCondition)
{
    const auto compiled = Pattern::compile("a{n}b{n}", "n > 3 and n < 2");
    const Diagnostic& warning = compiled->diagnostics().front();
    expectTrue(warning.source == ErrorSource::Condition, "the warning points at the --where condition");
    expectEqual(warning.position, std::size_t{0});
    expectTrue(warning.describe("a{n}b{n}", "n > 3 and n < 2").starts_with("Warning in the condition at position 0"), warning.describe("a{n}b{n}", "n > 3 and n < 2"));
}
