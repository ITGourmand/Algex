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

std::size_t stepsThatReadACharacterIn(const TestedRules& rules)
{
    return countOf<ReadCharacter>(stepsOf(rules));
}

}

TEST_CASE(stepsReadTheCommonBeginningOfSeveralBranchesOnce)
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

TEST_CASE(stepsWriteARuleInThePlaceOfItsCallsUnlessItComesBackToItself)
{
    const ReadingSteps flat = stepsOf({{"Lines", "<Line>*"}, {"Line", "<Word>=<Word>;"}, {"Word", "[a-z]+"}});
    expectTrue(flat.calledRules.size() == 1 && countOf<CallRule>(flat) == 0, "the start rule only");
    const ReadingSteps nested = stepsOf({{"S", R"(\(<S>\)*|())"}});
    expectTrue(nested.calledRules.size() == 1 && countOf<CallRule>(nested) == 1, "a rule that calls itself");
}

TEST_CASE(stepsStartAgainARuleThatEndsWithItself)
{
    const ReadingSteps list = stepsOf({{"List", "<Item>,<List>|<Item>"}, {"Item", "[a-z]+"}});
    expectTrue(list.calledRules.size() == 1 && countOf<CallRule>(list) == 0, "a list is a loop");
    const ReadingSteps choice = stepsOf({{"If", "if <E> then <If>|if <E> then <If> else <If>|x"}, {"E", "[a-z]"}});
    const auto isTheLastStep = [](const Step& step) { return std::holds_alternative<CallRule>(step) && std::get<CallRule>(step).isTheLastStep; };
    expectTrue(countOf<CallRule>(choice) == 3 && std::ranges::count_if(choice.steps, isTheLastStep) == 2, "two of its calls may come at once: they have to be one call");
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

TEST_CASE(stepsStayFewWhenBranchesShareALongBeginning)
{
    const std::string beginning = repeated("a", 5000);
    expectTrue(stepsOf(beginning + "b|" + beginning + "c").steps.size() < 12'000, "five thousand characters, twice at most");
}
