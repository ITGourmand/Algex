#include "Algex/Algex.hpp"
#include "Algex/JoinedBlocks.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"
#include "tools/RandomKernels.hpp"

#include <cstddef>
#include <format>
#include <source_location>
#include <string>
#include <utility>

using namespace Algex;
using PatternTesting::kernelOf;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;
using RandomKernels::randomCondition;
using RandomKernels::RandomKernelWriter;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

// The expression of the start rule once its blocks are joined, without what the condition says.
std::string onceJoined(const TestedRules& rules, BlocksToJoin blocksToJoin = BlocksToJoin::EveryOne, std::source_location location = std::source_location::current())
{
    const std::string text = describeKernelPattern(withNeighbouringBlocksJoined(kernelOf(rules, location), blocksToJoin));
    const std::string firstRule = text.substr(0, text.find('\n'));
    return firstRule.substr(0, firstRule.find(" where "));
}

void expectTheSameLanguageOnceJoined(const KernelPattern& kernel, const KernelPattern& joined, std::size_t maximumLength, std::source_location location = std::source_location::current())
{
    expectTrue(wellFormednessViolations(joined).empty(), "the joined kernel is well-formed", location);
    const auto maximumValue = static_cast<Integer>(maximumLength);
    const LanguageEnumeration::EquationsAppliedDirectly equations(kernel, U"ab", maximumLength, maximumValue);
    const LanguageEnumeration::EquationsAppliedDirectly equationsOnceJoined(joined, U"ab", maximumLength, maximumValue);
    for (RuleIndex rule = 0; rule < kernel.rules.size(); ++rule) {
        expectTrue(equations.languageOf(rule) == equationsOnceJoined.languageOf(rule), std::format("the same words in\n{}and in\n{}", describeKernelPattern(kernel), describeKernelPattern(joined)), location);
    }
}

// Blocks of one letter or the other, some of them under one variable, and a condition on these variables.
KernelPattern randomBlocks(RepeatableRandom& random)
{
    KernelPattern pattern;
    const ExpressionIndex letters[] = {pattern.add(OneCharacter{CharacterSet::ofCharacter(U'a')}), pattern.add(OneCharacter{CharacterSet::ofCharacter(U'b')})};
    KernelRule rule{.name = "R", .variableNames = {"v0", "v1", "v2"}};
    Concatenation concatenation;
    for (VariableIndex variable = 0; variable < 3; ++variable) {
        concatenation.parts.push_back(pattern.add(BoundRepetition{letters[random.below(4) / 3], variable}));
    }
    for (int count = random.between(0, 2); count > 0; --count) {
        const ExpressionIndex block = pattern.add(BoundRepetition{letters[random.below(4) / 3], random.below(3)});
        concatenation.parts.insert(concatenation.parts.begin() + random.between(0, 3), block);
    }
    rule.body = pattern.add(std::move(concatenation));
    rule.condition = randomCondition(pattern, random, 3, 2);
    pattern.rules.push_back(std::move(rule));
    return pattern;
}

}

TEST_CASE(neighbouringBlocksAreJoined)
{
    expectEqual(onceJoined({"a{n}a{m}b{p}", "p == n + m"}), "a{#joined3}b{p}");
    expectEqual(onceJoined({"a{n}a{m}a{p}a{q}", "n + m == p + q"}), "a{#joined4}");
    expectEqual(onceJoined({"xa{n}a{m}b{p}b{q}y", "n == p and m == q"}), "xa{#joined4}b{#joined5}y");
    expectEqual(onceJoined("a{n}a{n}b{n}"), "a{#joined1}b{n}");
    expectEqual(onceJoined({R"((\w{n}\w{m}|b{n})c{m})", "n < m"}), R"((\w{#joined2}|b{n})c{m})");
}

TEST_CASE(blocksStayApartWhenJoiningThemWouldNotHelp)
{
    expectEqual(onceJoined({"a{n}b{m}a{p}", "p == n + m"}), "a{n}b{m}a{p}");
    expectEqual(onceJoined({"a{n}[ab]{m}", "n < m"}), "a{n}[ab]{m}");
    expectEqual(onceJoined({"a{n}a{m}", "n > 2 and m > 3"}), "a{n}a{m}");
    expectEqual(onceJoined({"(ab){n}(ab){m}", "n < m"}), "(ab){n}(ab){m}");
    expectEqual(onceJoined({"a{n}a{m}", "n % 6 == 1 or m % 7 == 2 or n % 5 == m % 4"}).substr(0, 8), "a{n}a{m}");
}

// Any number of turns can then be shared between the blocks, so it is the condition of the rule that fails or holds.
TEST_CASE(blocksCountedApartAreJoinedAndTheOthersAreNot)
{
    const auto onceThoseCountedApartAreJoined = [](const TestedRules& rules) { return onceJoined(rules, BlocksToJoin::CountedApart); };
    expectEqual(onceThoseCountedApartAreJoined({"a{n}a{m}a{p}a{q}", "n + m == p + q"}), "a{#joined4}");
    expectEqual(onceThoseCountedApartAreJoined({"a{n}a{m}b{p}b{q}", "n == p and m == q"}), "a{#joined4}b{#joined5}");
    expectEqual(onceThoseCountedApartAreJoined("a{n}a{n}b"), "a{n}a{n}b");
    expectEqual(onceThoseCountedApartAreJoined({"a{n}a{m}b{n}", "n < m"}), "a{n}a{m}b{n}");
    expectEqual(onceThoseCountedApartAreJoined({"a{n}a{m}a{p}b{n}", "n < m and m < p"}), "a{n}a{#joined3}b{n}");
    expectEqual(onceThoseCountedApartAreJoined({"(a{n}a{m}b){2}", "n < m"}), "a{n}a{m}ba{n}a{m}b");
}

// Every way to share a block is found again by the solver.
TEST_CASE(joiningBlocksChangesNoLanguage)
{
    constexpr std::size_t maximumLength = 6;
    RepeatableRandom random(28122026);
    int joinedCount = 0;
    for (int trial = 0; trial < 300; ++trial) {
        const KernelPattern kernel = randomBlocks(random);
        const KernelPattern joined = withNeighbouringBlocksJoined(kernel);
        joinedCount += joined.expressions.size() != kernel.expressions.size() ? 1 : 0;
        expectTheSameLanguageOnceJoined(kernel, joined, maximumLength);
    }
    expectTrue(joinedCount > 150, std::format("most of them have blocks to join ({} of 300)", joinedCount));
}

TEST_CASE(joiningBlocksChangesNoLanguageOfAnyKernel)
{
    constexpr std::size_t maximumLength = 4;
    RepeatableRandom random(29122026);
    RandomKernelWriter writer(random, static_cast<Integer>(maximumLength));
    for (int trial = 0; trial < 300; ++trial) {
        const KernelPattern kernel = writer.writeKernel();
        expectTheSameLanguageOnceJoined(kernel, withNeighbouringBlocksJoined(kernel), maximumLength);
    }
}
