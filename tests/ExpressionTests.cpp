#include "Algex/AffineForm.hpp"
#include "Algex/CompiledExpression.hpp"
#include "Algex/ExpressionSyntax.hpp"
#include "tools/TestFramework.hpp"

#include <algorithm>

#include <map>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

struct Evaluated {
    EvaluationStatus status = EvaluationStatus::Valid;
    Integer value = 0;
};

Evaluated evaluate(std::string_view text, const std::map<std::string, Integer>& variables = {}, bool asCondition = false)
{
    VariableTable table;
    std::vector<Integer> values;
    for (const auto& [name, value] : variables) {
        table.declareNamed(name);
        values.push_back(value);
    }
    ExpressionParser parser(text, 0, ErrorSource::Condition);
    auto tree = asCondition ? parser.parseCondition() : parser.parseIntegerExpression();
    expectTrue(tree.has_value(), std::format("`{}` should compile", text));
    if (!tree) {
        return {};
    }
    expectEqual(parser.endPosition(), text.size(), std::format("end of parsing for `{}`", text));
    const auto compiled = CompiledExpression::compile(*tree, tree->root, table);
    expectTrue(compiled.has_value(), "stack compilation");
    const EvaluationResult result = compiled->evaluate(values.data());
    return Evaluated{result.status, result.value};
}

Integer valueOf(std::string_view text, const std::map<std::string, Integer>& variables = {})
{
    const Evaluated evaluated = evaluate(text, variables);
    expectTrue(evaluated.status == EvaluationStatus::Valid, std::format("`{}` should be computable", text));
    return evaluated.value;
}

bool holds(std::string_view text, const std::map<std::string, Integer>& variables = {})
{
    const Evaluated evaluated = evaluate(text, variables, true);
    expectTrue(evaluated.status == EvaluationStatus::Valid, std::format("`{}` should be computable", text));
    return evaluated.value != 0;
}

std::string parseErrorOf(std::string_view text, bool asCondition)
{
    ExpressionParser parser(text, 0, ErrorSource::Condition);
    const auto tree = asCondition ? parser.parseCondition() : parser.parseIntegerExpression();
    if (tree) {
        return "";
    }
    return tree.error().message();
}

}

ALGEX_TEST(Expression, ArithmeticPrecedence)
{
    expectEqual(valueOf("2 + 3 * 4"), Integer{14});
    expectEqual(valueOf("(2 + 3) * 4"), Integer{20});
    expectEqual(valueOf("2 ^ 3 ^ 2"), Integer{512});
    expectEqual(valueOf("2 ** 10"), Integer{1024});
    expectEqual(valueOf("-2 ^ 2"), Integer{-4});
    expectEqual(valueOf("10 - 4 - 3"), Integer{3});
    expectEqual(valueOf("--5"), Integer{5});
    expectEqual(valueOf("+7"), Integer{7});
}

ALGEX_TEST(Expression, FloorDivisionAndModulo)
{
    expectEqual(valueOf("7 / 2"), Integer{3});
    expectEqual(valueOf("-7 / 2"), Integer{-4});
    expectEqual(valueOf("7 / -2"), Integer{-4});
    expectEqual(valueOf("-7 % 3"), Integer{2});
    expectEqual(valueOf("7 % -3"), Integer{-2});
    expectEqual(valueOf("9 % 3"), Integer{0});
}

ALGEX_TEST(Expression, Functions)
{
    expectEqual(valueOf("min(4, 2, 9)"), Integer{2});
    expectEqual(valueOf("max(4, 2, 9)"), Integer{9});
    expectEqual(valueOf("abs(-12)"), Integer{12});
    expectEqual(valueOf("gcd(12, 18, 27)"), Integer{3});
    expectTrue(holds("isPrime(97)"), "97 is prime");
    expectTrue(!holds("isPrime(91)"), "91 is not prime");
    expectTrue(holds("isPrime(2305843009213693951)"), "the Mersenne number 2^61-1 is prime");
    expectTrue(!holds("isPrime(1)"), "1 is not prime");
}

ALGEX_TEST(Expression, VariablesAndComparisonChains)
{
    const std::map<std::string, Integer> values{{"n", 3}, {"m", 4}, {"p", 7}};
    expectTrue(holds("p == n + m", values), "p == n + m");
    expectTrue(holds("n < m < p", values), "increasing chain");
    expectTrue(!holds("n < p < m", values), "non-increasing chain");
    expectTrue(holds("1 <= n <= 3", values), "closed interval");
    expectTrue(holds("n == 3 and m == 4 or p == 0", values), "and binds tighter than or");
    expectTrue(holds("n == 3 && !(m == 5) || false", values), "C notation");
    expectTrue(holds("not n > 5", values), "not");
    expectTrue(holds("(n > 1) == (m > 1)", values), "equality of conditions");
}

ALGEX_TEST(Expression, ShortCircuitAvoidsErrors)
{
    expectTrue(!holds("false and 1 / 0 == 1"), "and short-circuits");
    expectTrue(holds("true or 1 / 0 == 1"), "or short-circuits");
}

ALGEX_TEST(Expression, ArithmeticErrorsAreReported)
{
    expectTrue(evaluate("1 / 0").status == EvaluationStatus::DivisionByZero, "division by zero");
    expectTrue(evaluate("5 % 0").status == EvaluationStatus::DivisionByZero, "modulo by zero");
    expectTrue(evaluate("2 ^ 63").status == EvaluationStatus::Overflow, "power overflow");
    expectTrue(evaluate("9223372036854775807 + 1").status == EvaluationStatus::Overflow, "addition overflow");
    expectTrue(evaluate("2 ^ -1").status == EvaluationStatus::NegativeExponent, "negative exponent");
    expectEqual(valueOf("2 ^ 62"), Integer{4611686018427387904});
}

ALGEX_TEST(Expression, ParseErrorsAreExplicit)
{
    expectTrue(parseErrorOf("n = 3", true).contains("=="), "a single = is rejected");
    expectTrue(parseErrorOf("2n", false).contains("2*n"), "2n suggests 2*n");
    expectTrue(parseErrorOf("foo(1)", false).contains("unknown function"), "unknown function");
    expectTrue(parseErrorOf("1 +", false).contains("incomplete"), "incomplete expression");
    expectTrue(parseErrorOf("1 + (2 < 3)", false).contains("integer"), "a boolean is rejected in a sum");
    expectTrue(parseErrorOf("n + 1", true).contains("condition"), "a condition is expected");
    expectTrue(parseErrorOf("abs(1, 2)", false).contains("arguments"), "arity is checked");
    expectTrue(parseErrorOf("99999999999999999999", false).contains("too large"), "number too large");
}

ALGEX_TEST(Expression, AffineDifferenceSolvesForTheUnknown)
{
    VariableTable table;
    const VariableIndex n = table.declareNamed("n");
    const VariableIndex m = table.declareNamed("m");
    const VariableIndex p = table.declareNamed("p");
    ExpressionParser parser("2*p == 3*n + m - 1", 0, ErrorSource::Condition);
    const auto tree = parser.parseCondition();
    expectTrue(tree.has_value(), "parsing");
    const ExpressionNode& equality = tree->rootNode();
    const auto form = AffineForm::ofDifference(*tree, equality.operands[0], equality.operands[1], table);
    expectTrue(form.has_value(), "affine form");
    std::vector<Integer> values(3, 0);
    values[n] = 3;
    values[m] = 2;
    const AffineSolution solved = form->solveForZero(p, values.data());
    expectTrue(solved.kind == AffineSolutionKind::Determined, "p is determined");
    expectEqual(solved.value, Integer{5});
    values[m] = 1;
    expectTrue(form->solveForZero(p, values.data()).kind == AffineSolutionKind::Impossible, "no integer solution");
    values[p] = 5;
    const AffineSolution backwards = form->solveForZero(m, values.data());
    expectEqual(backwards.value, Integer{2});
}

ALGEX_TEST(Expression, NonLinearFormsAreNotAffine)
{
    VariableTable table;
    table.declareNamed("n");
    table.declareNamed("m");
    ExpressionParser parser("n * m == 12", 0, ErrorSource::Condition);
    const auto tree = parser.parseCondition();
    const ExpressionNode& equality = tree->rootNode();
    expectTrue(!AffineForm::ofDifference(*tree, equality.operands[0], equality.operands[1], table).has_value(), "n*m is not affine");
}
