#include "Algex/Algex.hpp"
#include "Algex/ReadingSteps.hpp"
#include "tools/PatternTesting.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <span>
#include <string>
#include <variant>

using namespace Algex;
using PatternTesting::kernelOf;
using PatternTesting::repeated;
using PatternTesting::TestedRules;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

ReadingSteps stepsOf(const TestedRules& rules)
{
    const KernelPattern kernel = kernelOf(rules);
    return readingStepsOf(kernel, kernel.startRule);
}

template <typename KindOfStep>
std::size_t countOf(const ReadingSteps& steps)
{
    return static_cast<std::size_t>(std::ranges::count_if(steps.steps, [](const Step& step) { return std::holds_alternative<KindOfStep>(step); }));
}

// A call that is the last step of its rule leaves nobody waiting for its end.
std::size_t callsThatAreWaitedForIn(const ReadingSteps& steps)
{
    return static_cast<std::size_t>(std::ranges::count_if(steps.steps, [](const Step& step) { return std::holds_alternative<CallRule>(step) && !std::get<CallRule>(step).isTheLastStep; }));
}

std::size_t stepsThatReadACharacterIn(const TestedRules& rules)
{
    return countOf<ReadCharacter>(stepsOf(rules));
}

}

TEST_CASE(stepsReadOnceWhatSeveralBranchesBeginWith)
{
    expectEqual(stepsThatReadACharacterIn("abc|abd|abe"), std::size_t{5});
    expectEqual(stepsThatReadACharacterIn("abc|xbc"), std::size_t{6});
    expectEqual(stepsThatReadACharacterIn("[ab]c|[ab]d|ac"), std::size_t{5});
    std::string thousandWords = "w000";
    for (int number = 1; number < 1000; ++number) {
        thousandWords += std::format("|w{:03}", number);
    }
    expectEqual(stepsThatReadACharacterIn(thousandWords), std::size_t{1 + 10 + 100 + 1000});
}

TEST_CASE(stepsAreThoseOfTheBranchesWrittenWithTheirBeginningInCommon)
{
    const auto areAsMany = [](const TestedRules& branches, const TestedRules& inCommon) { return stepsOf(branches).steps.size() == stepsOf(inCommon).steps.size(); };
    expectTrue(areAsMany(" *a| *b| *c", " *(a|b|c)"), "loops");
    expectTrue(areAsMany("(ab|c)+a?x|(ab|c)+a?y|(ab|c)+z", "(ab|c)+(a?(x|y)|z)"), "loops, then what only some of the branches share");
    expectTrue(areAsMany(" *(a|b)c|( *(a|b)d|e)", " *(a|b)(c|d)|e"), "branches of a branch");
    expectTrue(areAsMany({{"List", "<Item>,<List>|<Item>"}, {"Item", R"([a-z]+|\[<List>\])"}}, {{"List", "<Item>(,<List>|())"}, {"Item", R"([a-z]+|\[<List>\])"}}), "a branch that is nothing else than what another one begins with");
    expectTrue(areAsMany({{"S", "<Left>|<Right>"}, {"Left", " *<Word>="}, {"Right", " *<Word>:"}, {"Word", "[a-z]+"}}, " *[a-z]+(=|:)"), "branches that are rules of their own");
}

// Each branch has its own count, and the rule may ask for different things of them.
TEST_CASE(stepsCountApartTheTurnsThatSeveralBranchesBeginWith)
{
    expectEqual(countOf<ReadBlock>(stepsOf("a{n}b{n}|a{m}c{m}")), std::size_t{4});
    expectEqual(countOf<ReadBlock>(stepsOf({{"S", "<Block>x|<Block>y"}, {"Block", "a{n}b{n}"}})), std::size_t{2});
}

TEST_CASE(stepsWriteARuleInThePlaceOfItsCallsUnlessItComesBackToItself)
{
    const ReadingSteps flat = stepsOf({{"Lines", "<Line>*"}, {"Line", "<Word>=<Word>;"}, {"Word", "[a-z]+"}});
    expectTrue(flat.calledRules.size() == 1 && countOf<CallRule>(flat) == 0, "the start rule only");
    const ReadingSteps nested = stepsOf({{"S", R"(\(<S>\)|())"}});
    expectTrue(nested.calledRules.size() == 1 && countOf<CallRule>(nested) == 1, "a rule that calls itself");
}

TEST_CASE(stepsHaveNoWayThroughARuleWhoseConditionNeverHolds)
{
    expectEqual(stepsThatReadACharacterIn({{"S", "<Never>|b"}, {"Never", "ac*d", "1 > 2"}}), std::size_t{1});
    expectEqual(stepsThatReadACharacterIn({{"S", "<Never>|b"}, {"Never", "a{n}c", "n < 0"}}), std::size_t{1});
}

TEST_CASE(stepsEndARuleWithTheCallThatComesLast)
{
    const ReadingSteps list = stepsOf({{"List", "<Item>,<List>|<Item>"}, {"Item", "[a-z]+"}});
    expectTrue(list.calledRules.size() == 1 && countOf<CallRule>(list) == 1 && callsThatAreWaitedForIn(list) == 0, "nothing comes after the rest of a list");
    const ReadingSteps choice = stepsOf({{"If", "if <E> then <If>|if <E> then <If> else <If>|x"}, {"E", "[a-z]"}});
    expectTrue(countOf<CallRule>(choice) == 3 && callsThatAreWaitedForIn(choice) == 1, "an else may come after one of the three calls");
}

// Once a condition is checked, the readings are told apart by their places only.
TEST_CASE(stepsCheckAConditionAsSoonAsNothingIsCountedAnyMore)
{
    const ReadingSteps steps = stepsOf({"a{n}b{m}[^;]*;", "n < m"});
    const auto block = std::ranges::find_if(steps.steps, [&](const Step& step) {
        const ReadBlock* readBlock = std::get_if<ReadBlock>(&step);
        return readBlock != nullptr && steps.characterTests[readBlock->test].isPassedBy(U'b');
    });
    expectTrue(block != steps.steps.end(), "the second block is read as a block");
    const std::span<const Step> next = steps.stepsFrom(std::get<ReadBlock>(*block).next);
    expectTrue(next.size() == 1 && std::holds_alternative<CheckCondition>(next.front()), "its end leads to the condition");
}

TEST_CASE(stepsCountOnlyWhatIsAskedFor)
{
    expectEqual(stepsOf("(\\w+|\\s+)*x{2,5}").calledRules.front().countCount, CountIndex{0});
    expectEqual(stepsOf("a{n}b{n}").calledRules.front().countCount, CountIndex{1});
    expectEqual(stepsOf("(ab){n}c{n}").calledRules.front().countCount, CountIndex{2});
    expectEqual(stepsOf({{"Pairs", "<Pair><Pair>"}, {"Pair", "a{n}b{n}"}}).calledRules.front().countCount, CountIndex{1});
}

TEST_CASE(stepsStayFewWhenBranchesAreAlike)
{
    const std::string beginning = repeated("a", 5000);
    expectEqual(stepsThatReadACharacterIn(beginning + "b|" + beginning + "c"), std::size_t{5002});
    expectEqual(stepsOf(repeated("a|", 5000) + "a").steps.size(), std::size_t{2});
    expectEqual(stepsOf(repeated("()|", 5000) + "()").steps.size(), std::size_t{1});
}
