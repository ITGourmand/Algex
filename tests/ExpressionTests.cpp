#include "Algex/AffineForm.hpp"
#include "Algex/CompiledExpression.hpp"
#include "Algex/ExpressionSyntax.hpp"
#include "Algex/ExpressionTypeChecker.hpp"
#include "tools/TestFramework.hpp"

#include <algorithm>

#include <map>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

struct Evaluated {
    EvaluationStatus status = EvaluationStatus::Valid;
    BigInteger value;
    std::string text;
};

struct Environment {
    VariableTable table;
    std::vector<BigInteger> integers;
    std::vector<std::string_view> texts;

    explicit Environment(const std::map<std::string, Integer>& integerVariables = {}, const std::map<std::string, std::string_view>& textVariables = {})
    {
        for (const auto& [name, value] : integerVariables) {
            table.declareCount(name);
            integers.push_back(value);
            texts.emplace_back();
        }
        std::uint32_t group = 0;
        for (const auto& [name, value] : textVariables) {
            table.declareCapture(name, ++group, CaptureConversion::Text);
            integers.push_back(0);
            texts.push_back(value);
        }
    }

    [[nodiscard]] VariableValues values() const { return VariableValues{integers.data(), texts.data()}; }
};

std::expected<ExpressionTree, CompileError> parseTyped(std::string_view text, ExpectedValue expected, const VariableTable& table)
{
    ExpressionParser parser(text, 0, ErrorSource::Condition);
    auto tree = parser.parse();
    if (!tree) {
        return std::unexpected(tree.error());
    }
    if (parser.endPosition() != text.size()) {
        return std::unexpected(CompileError(ErrorSource::Condition, parser.endPosition(), "unexpected character after the expression"));
    }
    const ExpressionTypeChecker::VariableKindLookup lookup = [&table](std::string_view name) -> std::optional<VariableTyping> {
        const auto variable = table.find(name);
        if (!variable) {
            return std::nullopt;
        }
        return VariableTyping{table.kindOf(*variable), table.isList(*variable)};
    };
    if (const auto checked = ExpressionTypeChecker::check(*tree, expected, lookup); !checked) {
        return std::unexpected(checked.error());
    }
    return tree;
}

Evaluated evaluate(std::string_view text, const Environment& environment, ExpectedValue expected)
{
    const auto tree = parseTyped(text, expected, environment.table);
    expectTrue(tree.has_value(), std::format("`{}` should compile: {}", text, tree ? "" : tree.error().message()));
    if (!tree) {
        return {};
    }
    const auto compiled = CompiledExpression::compile(*tree, tree->root, environment.table);
    expectTrue(compiled.has_value(), "stack compilation");
    if (expected == ExpectedValue::IntegerOrText) {
        Evaluated evaluated;
        evaluated.status = compiled->evaluateText(environment.values(), evaluated.text);
        return evaluated;
    }
    const EvaluationResult result = compiled->evaluate(environment.values());
    return Evaluated{result.status, result.value, {}};
}

Evaluated evaluate(std::string_view text, const std::map<std::string, Integer>& variables = {})
{
    return evaluate(text, Environment(variables), ExpectedValue::Integer);
}

BigInteger valueOf(std::string_view text, const std::map<std::string, Integer>& variables = {})
{
    const Evaluated evaluated = evaluate(text, variables);
    expectTrue(evaluated.status == EvaluationStatus::Valid, std::format("`{}` should be computable", text));
    return evaluated.value;
}

bool holds(std::string_view text, const Environment& environment = Environment())
{
    const Evaluated evaluated = evaluate(text, environment, ExpectedValue::Condition);
    expectTrue(evaluated.status == EvaluationStatus::Valid, std::format("`{}` should be computable", text));
    return !evaluated.value.isZero();
}

bool holds(std::string_view text, const std::map<std::string, Integer>& variables)
{
    return holds(text, Environment(variables));
}

std::string textOf(std::string_view text, const Environment& environment = Environment())
{
    const Evaluated evaluated = evaluate(text, environment, ExpectedValue::IntegerOrText);
    expectTrue(evaluated.status == EvaluationStatus::Valid, std::format("`{}` should be computable", text));
    return evaluated.text;
}

EvaluationStatus textStatusOf(std::string_view text)
{
    return evaluate(text, Environment(), ExpectedValue::IntegerOrText).status;
}

std::string typeErrorOf(std::string_view text, ExpectedValue expected, const Environment& environment = Environment())
{
    const auto tree = parseTyped(text, expected, environment.table);
    return tree ? std::string() : tree.error().message();
}

std::string parseErrorOf(std::string_view text, bool asCondition)
{
    return typeErrorOf(text, asCondition ? ExpectedValue::Condition : ExpectedValue::Integer);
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
    expectTrue(evaluate("2 ^ 65536").status == EvaluationStatus::IntegerTooLarge, "power beyond the integer limit");
    expectTrue(evaluate("2 ^ 65535 * 2").status == EvaluationStatus::IntegerTooLarge, "product beyond the integer limit");
    expectTrue(evaluate("2 ^ -1").status == EvaluationStatus::NegativeExponent, "negative exponent");
    expectEqual(valueOf("2 ^ 62"), BigInteger(4611686018427387904));
    expectEqual(valueOf("2 ^ 63").toDecimal(), std::string("9223372036854775808"));
    expectEqual(valueOf("9223372036854775807 + 1").toDecimal(), std::string("9223372036854775808"));
}

ALGEX_TEST(Expression, ParseErrorsAreExplicit)
{
    expectTrue(parseErrorOf("n = 3", true).contains("=="), "a single = is rejected");
    expectTrue(parseErrorOf("2n", false).contains("2*n"), "2n suggests 2*n");
    expectTrue(parseErrorOf("foo(1)", false).contains("unknown function"), "unknown function");
    expectTrue(parseErrorOf("1 +", false).contains("incomplete"), "incomplete expression");
    expectTrue(parseErrorOf("1 + (2 < 3)", false).contains("integer"), "a boolean is rejected in a sum");
    expectTrue(typeErrorOf("n + 1", ExpectedValue::Condition, Environment({{"n", 0}})).contains("condition"), "a condition is expected");
    expectTrue(parseErrorOf("abs(1, 2)", false).contains("arguments"), "arity is checked");
    expectTrue(parseErrorOf(std::string(20'000, '9'), false).contains("too large"), "number too large");
    expectTrue(parseErrorOf("99999999999999999999", false).empty(), "a number beyond 64 bits is a literal");
}

ALGEX_TEST(Expression, AffineDifferenceSolvesForTheUnknown)
{
    VariableTable table;
    const VariableIndex n = table.declareCount("n");
    const VariableIndex m = table.declareCount("m");
    const VariableIndex p = table.declareCount("p");
    const auto tree = parseTyped("2*p == 3*n + m - 1", ExpectedValue::Condition, table);
    expectTrue(tree.has_value(), "parsing");
    const ExpressionNode& equality = tree->rootNode();
    const auto form = AffineForm::ofDifference(*tree, equality.operands[0], equality.operands[1], table);
    expectTrue(form.has_value(), "affine form");
    std::vector<BigInteger> values(3, BigInteger(0));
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
    table.declareCount("n");
    table.declareCount("m");
    const auto tree = parseTyped("n * m == 12", ExpectedValue::Condition, table);
    const ExpressionNode& equality = tree->rootNode();
    expectTrue(!AffineForm::ofDifference(*tree, equality.operands[0], equality.operands[1], table).has_value(), "n*m is not affine");
}

ALGEX_TEST(Expression, TextOperations)
{
    expectTrue(holds(R"(len("abc") == 3)"), "len");
    expectTrue(holds(R"(upper("aBc1") == "ABC1" and lower("aBc") == "abc")"), "upper and lower");
    expectTrue(holds(R"(reverse("abc") + "!" == "cba!")"), "reverse and concatenation");
    expectTrue(holds(R"("ab" * 3 == "ababab" and 2 * "x" == "xx" and "q" * 0 == "")"), "repetition in both orders");
    expectTrue(holds(R"(substr("hello", 1, 3) == "ell" and substr("hi", 5, 2) == "" and substr("hi", -3, 1) == "h")"), "substr clamps");
    expectTrue(holds(R"(contains("haystack", "st") and startsWith("haystack", "hay") and endsWith("haystack", "ack"))"), "searches");
    expectTrue(holds(R"(int("-42") == -42 and int("+7") == 7 and str(12) + "a" == "12a" and hex(255) == "ff")"), "conversions");
    expectTrue(holds(R"("abc" < "abd" and "b" > "abc" and "" <= "a" and "Z" < "a")"), "byte-wise ordering");
    expectTrue(holds(R"(len("\x41\n\"") == 3 and "\x41" == "A")"), "escapes");
    expectEqual(textOf(R"(reverse(w) + "-" + str(len(w)))", Environment({}, {{"w", "stressed"}})), std::string("desserts-8"));
    expectEqual(textOf("n * 2 + 1", Environment({{"n", 20}})), std::string("41"));
}

ALGEX_TEST(Expression, TextErrorsAreReported)
{
    expectTrue(textStatusOf(R"(str(int("12a")))") == EvaluationStatus::NotANumber, "int() of a non-number");
    expectTrue(textStatusOf(R"(str(int("")))") == EvaluationStatus::NotANumber, "int() of an empty text");
    expectEqual(textOf(R"(str(int("-099999999999999999999")))", Environment()), std::string("-99999999999999999999"));
    expectTrue(textStatusOf(std::format(R"(str(int("{}")))", std::string(20'000, '9'))) == EvaluationStatus::IntegerTooLarge, "int() beyond the integer limit");
    expectTrue(textStatusOf(R"("a" * -1)") == EvaluationStatus::NegativeRepetition, "negative repetition");
    expectTrue(textStatusOf(R"("ab" * 99999999999)") == EvaluationStatus::TextTooLong, "repetition beyond the text limit");
}

ALGEX_TEST(Expression, TextTypeErrorsAreExplicit)
{
    const Environment environment({{"n", 1}}, {{"w", "x"}});
    expectTrue(typeErrorOf(R"("a" + 1)", ExpectedValue::IntegerOrText).contains("two integers or two texts"), "mixed addition");
    expectTrue(typeErrorOf("len(5)", ExpectedValue::Integer).contains("expects a text"), "len of an integer");
    expectTrue(typeErrorOf("w - 1", ExpectedValue::Integer, environment).contains("expects an integer"), "subtracting from a text");
    expectTrue(typeErrorOf(R"(w == 1)", ExpectedValue::Condition, environment).contains("on both sides"), "comparing a text and an integer");
    expectTrue(typeErrorOf(R"("abc")", ExpectedValue::Condition).contains("condition is expected"), "a text is not a condition");
    expectTrue(typeErrorOf("n > 1", ExpectedValue::IntegerOrText, environment).contains("text or an integer"), "a condition is not a value");
    expectTrue(typeErrorOf("w", ExpectedValue::Integer, environment).contains("integer expression"), "a text is not a count");
    expectTrue(typeErrorOf(R"("abc)", ExpectedValue::IntegerOrText).contains("unterminated"), "unterminated text literal");
    expectTrue(typeErrorOf("z + 1", ExpectedValue::Integer).contains("unknown variable"), "unknown variable");
}
