#include "Algex/Algex.hpp"
#include "Algex/WordBeginnings.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"
#include "tools/RandomKernels.hpp"

#include <cstddef>
#include <format>
#include <source_location>
#include <string>
#include <string_view>

using namespace Algex;
using PatternTesting::kernelOf;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;
using RandomKernels::RandomKernelWriter;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

// The set as an expression writes it, and "or nothing" when the word may be empty.
void expectBeginning(const TestedRules& rules, std::string_view characters, bool mayBeTheEmptyWord, std::source_location location = std::source_location::current())
{
    const KernelPattern kernel = kernelOf(rules, location);
    const WordBeginning beginning = wordBeginningsOf(kernel, kernel.startRule).ofRule[kernel.startRule];
    expectEqual(beginning.characters.describe(), characters, location);
    expectEqual(beginning.mayBeTheEmptyWord, mayBeTheEmptyWord, location);
}

}

TEST_CASE(wordsBeginAsTheirFirstPartDoes)
{
    expectBeginning("abc", "a", false);
    expectBeginning("()", "[]", true);
    expectBeginning("[]", "[]", false);
    expectBeginning("ab|cd|e?", "[ace]", true);
    expectBeginning("a?b?c", "[a-c]", false);
    expectBeginning("a*b+c", "[ab]", false);
    expectBeginning("(a|())(b|())", "[ab]", true);
    expectBeginning(R"(\d{2,}x)", R"(\d)", false);
    expectBeginning(R"(\d{,2}x)", "[0-9x]", false);
}

TEST_CASE(wordsBeginInViewOfTheTurnsThatTheConditionAllows)
{
    expectBeginning({"a{n}b", "n >= 1"}, "a", false);
    expectBeginning({"a{n}b", "n >= 0"}, "[ab]", false);
    expectBeginning({"a{n}b{m}c", "n > m"}, "a", false);
}

// Each count may be zero, and not both: c begins no word.
TEST_CASE(wordsMayBeSaidToBeginInAWayThatNoneDoes)
{
    expectBeginning({"a{n}b{m}c", "n != m"}, "[a-c]", false);
}

TEST_CASE(wordsBeginThroughTheRulesThatAreCalled)
{
    expectBeginning({{"E", R"(<E>\+<T>|<T>)"}, {"T", R"(<T>\*<F>|<F>)"}, {"F", R"(\(<E>\)|[0-9]+)"}}, R"([(0-9])", false);
    expectBeginning({{"S", "<S>a|<T>b"}, {"T", "<S>|()"}}, "b", false);
    expectBeginning({{"A", "<B>x"}, {"B", "<C>?y?"}, {"C", "<B>z|w"}}, "[w-z]", false);
    expectBeginning({{"A", "<A>"}}, "[]", false);
}

TEST_CASE(wordsThatMayBeginInTooManyWaysMayBeginAnyhow)
{
    std::string everySecondCharacter;
    for (char32_t character = 0x4E00; character < 0x4E00 + 200; character += 2) {
        appendUtf8(everySecondCharacter, character);
        everySecondCharacter += "x|";
    }
    expectBeginning(everySecondCharacter + "a", ".", false);
}

// Whatever a rule matches begins as it was said that it may.
TEST_CASE(noWordOfARandomKernelBeginsOtherwise)
{
    constexpr std::size_t maximumLength = 3;
    RepeatableRandom random(27122026);
    RandomKernelWriter writer(random, static_cast<Integer>(maximumLength));
    for (int trial = 0; trial < 500; ++trial) {
        const KernelPattern kernel = writer.writeKernel();
        const LanguageEnumeration::EquationsAppliedDirectly equations(kernel, U"ab", maximumLength, static_cast<Integer>(maximumLength));
        for (RuleIndex rule = 0; rule < kernel.rules.size(); ++rule) {
            const WordBeginning beginning = wordBeginningsOf(kernel, rule).ofRule[rule];
            for (const std::u32string& word : equations.languageOf(rule)) {
                expectTrue(word.empty() ? beginning.mayBeTheEmptyWord : beginning.characters.contains(word.front()),
                    std::format("rule {} matches \"{}\" in\n{}", kernel.rules[rule].name, encodeUtf8(word), describeKernelPattern(kernel)));
            }
        }
    }
}
