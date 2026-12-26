#include "Algex/Algex.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"
#include "tools/RandomKernels.hpp"
#include "tools/RandomRules.hpp"
#include "tools/ReferenceRecognizer.hpp"
#include "tools/ViciousRules.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <source_location>
#include <string>
#include <string_view>

// The two recognizers against the equations of docs/engine.md applied directly, on every word up to some length; then
// one against the other on words too long for the equations.

using namespace Algex;
using PatternTesting::kernelOf;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRule;
using PatternTesting::TestedRules;
using RandomKernels::RandomKernelWriter;
using RandomRules::RandomRulesWriter;
using ReferenceRecognizer::wordBelongsToRule;
using Testing::expectTrue;
using ViciousRules::ViciousRulesWriter;

namespace {

void expectTheAnswerOfBothRecognizers(bool expected, const KernelPattern& kernel, RuleIndex rule, WordReader& reader, const std::u32string& word, std::source_location location)
{
    const auto said = [&](std::string_view recognizer) {
        return std::format("rule {} of\n{}should {} \"{}\", and {} says the opposite", kernel.rules[rule].name, describeKernelPattern(kernel), expected ? "accept" : "refuse", encodeUtf8(word), recognizer);
    };
    expectTrue(reader.accepts(word) == expected, said("the reader"), location);
    expectTrue(wordBelongsToRule(kernel, rule, word) == expected, said("the reference recognizer"), location);
}

// maximumValue must be large enough for the rules: no valuation with a larger value may be needed for these words.
void expectTheLanguagesOfTheEquations(const KernelPattern& kernel, std::u32string_view alphabet, std::size_t maximumLength, Integer maximumValue,
    std::source_location location = std::source_location::current())
{
    const LanguageEnumeration::EquationsAppliedDirectly equations(kernel, alphabet, maximumLength, maximumValue);
    for (RuleIndex rule = 0; rule < kernel.rules.size(); ++rule) {
        const ReadingSteps steps = readingStepsOf(kernel, rule);
        WordReader reader(steps);
        for (const std::u32string& word : LanguageEnumeration::everyWordUpTo(alphabet, maximumLength)) {
            expectTheAnswerOfBothRecognizers(equations.languageOf(rule).contains(word), kernel, rule, reader, word, location);
        }
    }
}

void expectTheLanguageOfTheEquations(const TestedRules& rules, std::u32string_view alphabet, std::size_t maximumLength, Integer maximumValue,
    std::source_location location = std::source_location::current())
{
    expectTheLanguagesOfTheEquations(kernelOf(rules, location), alphabet, maximumLength, maximumValue, location);
}

std::u32string randomWord(RepeatableRandom& random, std::u32string_view alphabet, int longest)
{
    std::u32string word;
    for (int length = random.between(0, longest); length > 0; --length) {
        // Blocks of one letter are what the counts are about.
        const char32_t letter = random.oneTimeIn(3) || word.empty() ? alphabet[random.below(static_cast<std::uint32_t>(alphabet.size()))] : word.back();
        word.push_back(letter);
    }
    return word;
}

}

TEST_CASE(recognizersAgreeWithTheEquationsOnWrittenPatterns)
{
    expectTheLanguageOfTheEquations({{"S", R"(\(<S>\)<S>|())"}}, U"()", 8, 0);
    expectTheLanguageOfTheEquations("a{n}b{n}c{n}", U"abc", 6, 6);
    expectTheLanguageOfTheEquations({"a{n}b{m}a{p}", "p == n + m"}, U"ab", 7, 7);
    expectTheLanguageOfTheEquations("(a*b)*|[ab]{n}a{n}", U"ab", 6, 6);
    expectTheLanguageOfTheEquations("(a{n}|b)c{n}a?", U"abc", 5, 5);
    expectTheLanguageOfTheEquations({"(a?){n}b{m}", "n == m + 1"}, U"ab", 5, 6);
    expectTheLanguageOfTheEquations({{"Rows", "<Row>*"}, {"Row", "a{n}b{n};"}}, U"ab;", 6, 6);
    expectTheLanguageOfTheEquations({{"S", "<S>a|b|<S><S>"}}, U"ab", 6, 0);
    expectTheLanguageOfTheEquations({"(a{n}b){2}a{m}", "m != n and n + m <= 3"}, U"ab", 7, 7);
    expectTheLanguageOfTheEquations({"a{n}b{m}", "n % 2 == m % 3 or n > m + 1"}, U"ab", 4, 4);
    expectTheLanguageOfTheEquations({"a{n}", "n % 1 == 1 or n < 3"}, U"ab", 6, 6);
    expectTheLanguageOfTheEquations({{"A", "<B>{k}c{k}<A>?"}, {"B", "a<B>?|<C>"}, {"C", "b{n}a{n+1}"}}, U"abc", 5, 5);
    expectTheLanguageOfTheEquations({{"A", "<Pair>*<Odd>?"}, {"Pair", "a{n}b{n}", "n >= 1"}, {"Odd", "b{n}", "n % 2 == 1"}}, U"ab", 6, 6);
    expectTheLanguageOfTheEquations({"(){q}a{n}b{2*q}", "n <= q"}, U"ab", 6, 6);
    expectTheLanguageOfTheEquations("b{n}[ab]{n,}a{,n}b{n,2*n}", U"ab", 5, 5);
    expectTheLanguageOfTheEquations({"(ab|a|()){n}b{m}", "n <= m"}, U"ab", 6, 6);
    expectTheLanguageOfTheEquations({{"A", "<B>{n}a{n}"}, {"B", "b<B>|()"}}, U"ab", 6, 6);
    expectTheLanguageOfTheEquations({"(ab|aba){n}(a|ba){m}", "n == m"}, U"ab", 8, 8);
    expectTheLanguageOfTheEquations({{"A", "<B>{n}b{m}", "m + 1 >= n"}, {"B", "<A>a|()"}}, U"ab", 5, 6);
    expectTheLanguageOfTheEquations({{"A", "(<B>|a){n}b{n}"}, {"B", "a{n}b{m}", "n == m"}}, U"ab", 6, 6);
    expectTheLanguageOfTheEquations({{"S", "a{n}<S>b{n}|c?"}}, U"abc", 5, 5);
    expectTheLanguageOfTheEquations({{"S", "a{n}b{m}(<S>|c)", "n <= m"}}, U"abc", 6, 6);
    expectTheLanguageOfTheEquations({{"S", "a{n}(b{m}|c(){m})<S>?", "n == 2*m"}}, U"abc", 5, 5);
    expectTheLanguageOfTheEquations({{"S", "<S>?a{n}(b{m}|c(){m})", "n == 2*m"}}, U"abc", 5, 5);
}

TEST_CASE(recognizersAgreeWithTheEquationsOnRandomRules)
{
    constexpr std::size_t maximumLength = 4;
    RepeatableRandom random(18122026);
    RandomRulesWriter writer(random);
    int comparedCount = 0;
    int countedByAVariableCount = 0;
    for (int trial = 0; trial < 400; ++trial) {
        const TestedRules rules = writer.writeRules();
        if (!PatternTesting::compile(rules)) {
            continue;
        }
        ++comparedCount;
        countedByAVariableCount += std::ranges::any_of(rules.rules, [](const TestedRule& rule) { return rule.expression.contains("{x}") || rule.expression.contains("{y}"); }) ? 1 : 0;
        expectTheLanguageOfTheEquations(rules, U"ab", maximumLength, static_cast<Integer>(maximumLength));
    }
    expectTrue(comparedCount > 300, std::format("most random rules compile ({} of 400)", comparedCount));
    expectTrue(countedByAVariableCount > 150, std::format("many of them count with variables ({})", countedByAVariableCount));
}

// The reader leaves out the calls that only give more ways to read a word (CallsToItself).
TEST_CASE(recognizersAgreeWithTheEquationsOnAmbiguousRules)
{
    constexpr std::size_t maximumLength = 4;
    RepeatableRandom random(27122026);
    RandomRulesWriter writer(random);
    int comparedCount = 0;
    for (int trial = 0; trial < 300; ++trial) {
        const TestedRules rules = writer.writeAmbiguousRules();
        if (PatternTesting::compile(rules)) {
            ++comparedCount;
            expectTheLanguageOfTheEquations(rules, U"ab", maximumLength, static_cast<Integer>(maximumLength));
        }
    }
    expectTrue(comparedCount > 250, std::format("most of these rules compile ({} of 300)", comparedCount));
}

// What the reader reads once, leaves out or writes in the place of a call is in these rules (docs/engine.md, section 3).
TEST_CASE(recognizersAgreeWithTheEquationsOnViciousRules)
{
    constexpr std::size_t maximumLength = 4;
    // An empty turn takes no character: a count may be more than the length, and another one twice as much.
    constexpr Integer maximumValue = 2 * maximumLength + 1;
    constexpr int trialsOfEach = 100;
    RepeatableRandom random(28122026);
    ViciousRulesWriter writer(random);
    int comparedCount = 0;
    for (int trial = 0; trial < trialsOfEach; ++trial) {
        for (const TestedRules& rules : {writer.writeBranchesThatBeginAlike(), writer.writeCallsBetweenMarks(), writer.writeCountsAroundCalls(), writer.writeListsOfLists()}) {
            if (PatternTesting::compile(rules)) {
                ++comparedCount;
                expectTheLanguageOfTheEquations(rules, U"ab", maximumLength, maximumValue);
            }
        }
    }
    expectTrue(comparedCount > 2 * trialsOfEach, std::format("most of these rules compile ({} of {})", comparedCount, 4 * trialsOfEach));
}

// S = T and T = (a|())(()[]|L|()), where L is a loop over the empty word followed by an alternative without branch: a reading
// that enters it never leaves it. An early form of the steps led such a reading somewhere else, and S matched every word
// of a. Random kernels found it after 47 million questions, and this is what was left once everything else was removed.
TEST_CASE(recognizersAgreeOnALoopThatLeadsNowhere)
{
    KernelPattern kernel;
    const ExpressionIndex emptyWord = kernel.add(Concatenation{});
    const ExpressionIndex noBranch = kernel.add(Alternative{});
    const ExpressionIndex loop = kernel.add(BoundRepetition{kernel.add(Alternative{{emptyWord}}), 0});
    const ExpressionIndex a = kernel.add(Concatenation{{kernel.add(OneCharacter{CharacterSet::ofCharacter(U'a')})}});
    const ExpressionIndex noWord = kernel.add(Concatenation{{emptyWord, kernel.add(OneCharacter{CharacterSet::none()})}});
    const ExpressionIndex withoutEnd = kernel.add(Concatenation{{kernel.add(RuleCall{2}), noBranch}});
    const ExpressionIndex beginning = kernel.add(Alternative{{a, kernel.add(Alternative{{emptyWord}})}});
    const ExpressionIndex end = kernel.add(Alternative{{noWord, withoutEnd, emptyWord}});
    const ConditionIndex always = kernel.add(Conjunction{});
    kernel.rules.push_back({.name = "S", .body = kernel.add(Alternative{{kernel.add(RuleCall{1})}}), .condition = always, .variableNames = {}});
    kernel.rules.push_back({.name = "T", .body = kernel.add(Concatenation{{beginning, end}}), .condition = always, .variableNames = {}});
    kernel.rules.push_back({.name = "L", .body = loop, .condition = always, .variableNames = {"n"}});
    expectTheLanguagesOfTheEquations(kernel, U"ab", 4, 4);
}

// These kernels hold what the notation rarely writes.
TEST_CASE(recognizersAgreeWithTheEquationsOnRandomKernels)
{
    constexpr std::size_t maximumLength = 4;
    RepeatableRandom random(19122026);
    RandomKernelWriter writer(random, static_cast<Integer>(maximumLength));
    for (int trial = 0; trial < 300; ++trial) {
        expectTheLanguagesOfTheEquations(writer.writeKernel(), U"ab", maximumLength, static_cast<Integer>(maximumLength));
    }
}

TEST_CASE(recognizersAgreeOnLongerWords)
{
    RepeatableRandom random(24122026);
    RandomRulesWriter writer(random);
    ViciousRulesWriter viciousWriter(random);
    const auto writeRules = [&](int trial) {
        switch (trial % 10) {
        case 0: return viciousWriter.writeBranchesThatBeginAlike();
        case 1: return viciousWriter.writeCallsBetweenMarks();
        case 2: return viciousWriter.writeCountsAroundCalls();
        case 3: return viciousWriter.writeListsOfLists();
        case 4:
        case 5: return viciousWriter.writeConditionsOnEveryCount();
        case 6:
        case 7: return writer.writeAmbiguousRules();
        default: return writer.writeRules();
        }
    };
    int acceptedCount = 0;
    for (int trial = 0; trial < 1000; ++trial) {
        const TestedRules rules = writeRules(trial);
        if (!PatternTesting::compile(rules)) {
            continue;
        }
        const KernelPattern kernel = kernelOf(rules);
        const ReadingSteps steps = readingStepsOf(kernel, kernel.startRule);
        WordReader reader(steps);
        for (int question = 0; question < 5; ++question) {
            const std::u32string word = randomWord(random, U"ab", 14);
            const bool expected = wordBelongsToRule(kernel, kernel.startRule, word);
            expectTheAnswerOfBothRecognizers(expected, kernel, kernel.startRule, reader, word, std::source_location::current());
            acceptedCount += expected ? 1 : 0;
        }
    }
    expectTrue(acceptedCount > 200, std::format("some of these words are accepted ({})", acceptedCount));
}
