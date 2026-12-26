#include "Algex/AlikeParts.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <iterator>
#include <ranges>
#include <string>
#include <variant>
#include <vector>

using namespace Algex;
using PatternTesting::kernelOf;
using PatternTesting::TestedRules;
using Testing::expectTrue;

namespace {

// The start rule is a choice between two parts or more.
bool areAlike(const TestedRules& rules)
{
    const KernelPattern kernel = kernelOf(rules);
    const ReadingPlan plan(kernel, kernel.startRule, ReadingPurpose::Answer);
    AlikeParts parts(kernel, plan);
    std::vector<std::uint32_t> numbers;
    for (const ExpressionIndex branch : partsOf(kernel.expressions[kernel.rules[kernel.startRule].body])) {
        numbers.push_back(parts.numberOf(branch));
    }
    return std::ranges::all_of(numbers, [&](std::uint32_t number) { return number == numbers.front(); });
}

}

TEST_CASE(partsAreAlikeWhenTheyAreWrittenInTheSameWay)
{
    expectTrue(areAlike("a|a|a") && areAlike("[ab]|[ba]") && areAlike(R"(\d|[0-9])"), "characters");
    expectTrue(areAlike("ab*|ab*") && areAlike("(a|b)c|(a|b)c"), "sequences and choices");
    expectTrue(areAlike("(a)|a") && areAlike("((ab))|ab"), "parentheses change nothing");
    expectTrue(areAlike(" *| *") && areAlike("a+|a+|a{1,}") && areAlike("a{2,40}|a{2,40}") && areAlike("((ab)*c)*|((ab)*c)*"), "loops");
    expectTrue(areAlike({{"S", "<Word>|<Word>"}, {"Word", "[a-z]+"}}), "a rule that is written in the place of its calls");
    expectTrue(areAlike({{"S", "<Block>;|<Block>;"}, {"Block", "a{n}b{n}"}}), "even when it counts: its counts end with it");
}

TEST_CASE(partsAreNotAlikeWhenSomethingTellsThemApart)
{
    expectTrue(!areAlike("a|b") && !areAlike("ab|ba") && !areAlike("ab|abc") && !areAlike("ab|(a|b)"), "other words");
    expectTrue(!areAlike("a*|a+") && !areAlike("a{2,40}|a{2,41}") && !areAlike("a{2,40}|a{3,40}") && !areAlike("a{3,}|a{,3}") && !areAlike("a*|b*"), "other turns");
    expectTrue(!areAlike("a{n}|a{n}") && !areAlike("(a{n}|b)|(a{n}|b)"), "turns that the rule itself counts");
    expectTrue(!areAlike({{"S", "<A>|<B>"}, {"A", "a"}, {"B", "b"}}), "two rules");
    expectTrue(!areAlike({{"S", R"(<List>|<List>)"}, {"List", R"(\(<List>*\))"}}), "two calls of a rule that has to be called");
}

// Nobody writes such rules: the translation makes them, with nothing but bounds. A kernel may come from elsewhere.
TEST_CASE(generatedRulesAreAlikeForTheirBoundsOnly)
{
    KernelPattern kernel;
    const auto addComparison = [&](Integer constant, Integer coefficient) {
        LinearExpression comparison = LinearExpression::ofConstant(constant);
        if (coefficient != 0) {
            comparison.scaledVariables.push_back({0, coefficient});
        }
        return kernel.add(AtMostZero{comparison});
    };
    const ConditionIndex atMostThree = addComparison(-3, 1);
    const ConditionIndex atLeastFive = addComparison(5, -1);
    const ConditionIndex conditions[] = {
        kernel.add(Conjunction{{atMostThree, atLeastFive}}),
        kernel.add(Disjunction{{atMostThree, atLeastFive}}),
        kernel.add(Conjunction{{atMostThree, addComparison(-1, 0)}}),
        kernel.add(Conjunction{{atMostThree, addComparison(1, 0)}}),
        atMostThree,
        kernel.add(Conjunction{{atMostThree}}),
    };
    const ExpressionIndex a = kernel.add(OneCharacter{CharacterSet::ofCharacter(U'a')});
    Alternative choice;
    kernel.rules.push_back({.name = "S", .condition = kernel.add(Conjunction{}), .variableNames = {}});
    for (const ConditionIndex condition : conditions) {
        choice.branches.push_back(kernel.add(RuleCall{static_cast<RuleIndex>(kernel.rules.size())}));
        kernel.rules.push_back({.name = std::format("S#{}", kernel.rules.size()), .isGenerated = true, .body = kernel.add(BoundRepetition{a, 0}), .condition = condition, .variableNames = {"#1"}});
    }
    const std::vector<ExpressionIndex> branches = choice.branches;
    kernel.rules.front().body = kernel.add(std::move(choice));
    const ReadingPlan plan(kernel, kernel.startRule, ReadingPurpose::Answer);
    AlikeParts parts(kernel, plan);
    std::vector<std::uint32_t> numbers;
    std::ranges::transform(branches, std::back_inserter(numbers), [&](ExpressionIndex branch) { return parts.numberOf(branch); });
    expectTrue(numbers[4] == numbers[5], "the same bound, however it is held");
    numbers.pop_back();
    std::ranges::sort(numbers);
    expectTrue(std::ranges::adjacent_find(numbers) == numbers.end(), "and nothing else is taken for it");
}
