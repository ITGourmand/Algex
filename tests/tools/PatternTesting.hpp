#pragma once

#include "Algex/Algex.hpp"
#include "ReferenceRecognizer.hpp"
#include "Testing.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <initializer_list>
#include <source_location>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace PatternTesting {

struct TestedRule {
    TestedRule(std::string ruleName, std::string ruleExpression, std::string ruleCondition = {})
        : name(std::move(ruleName))
        , expression(std::move(ruleExpression))
        , condition(std::move(ruleCondition))
    {
    }

    std::string name;
    std::string expression;
    std::string condition;
};

// The rules of a test, the first one being the rule that is compiled:
//   "a{n}b{n}"                       one rule without a name
//   {"a{n}b{m}", "n < m"}            the same with its condition
//   {{"A", "<B>*"}, {"B", "b"}}      named rules, each {name, expression} or {name, expression, condition}
struct TestedRules {
    TestedRules(const char* expression)
        : rules{{"", expression}}
    {
    }

    TestedRules(std::string expression, std::string condition = {})
        : rules{{"", std::move(expression), std::move(condition)}}
    {
    }

    TestedRules(std::initializer_list<TestedRule> namedRules)
        : rules(namedRules)
    {
    }

    explicit TestedRules(std::vector<TestedRule> everyRule)
        : rules(std::move(everyRule))
    {
    }

    // Gives `use` the first rule as a program would hold it: every rule of the test is a Rules, which is given the
    // rules of the test whose names its expression writes between < and >.
    template <class Use>
    auto asRulesOfAProgram(Use use) const
    {
        std::vector<Algex::Rules> everyRules;
        everyRules.reserve(rules.size());
        for (const TestedRule& rule : rules) {
            everyRules.emplace_back(Algex::Rule(rule.name, rule.expression, rule.condition));
        }
        for (std::size_t calling = 0; calling < rules.size(); ++calling) {
            for (std::size_t called = 0; called < rules.size(); ++called) {
                if (called != calling && rules[calling].expression.contains(std::format("<{}>", rules[called].name))) {
                    everyRules[calling].add(everyRules[called]);
                }
            }
        }
        return use(everyRules.front());
    }

    std::vector<TestedRule> rules;
};

inline std::expected<Algex::Pattern, Algex::Diagnostics> compile(const TestedRules& tested, std::source_location location = std::source_location::current())
{
    return tested.asRulesOfAProgram([&](const Algex::Rules& rules) { return Algex::Pattern::compile(rules, location); });
}

using Compilation = std::expected<Algex::Pattern, Algex::Diagnostics>;

// The pattern of a compilation that must succeed.
inline Algex::Pattern patternOf(Compilation compilation, std::source_location location = std::source_location::current())
{
    if (!compilation) {
        throw Testing::FailedExpectation{std::format("the rules are refused:\n{}", compilation.error()), location};
    }
    return std::move(*compilation);
}

// The refusals of a compilation that must fail.
inline Algex::Diagnostics refusalsOf(Compilation compilation, std::source_location location = std::source_location::current())
{
    if (compilation) {
        throw Testing::FailedExpectation{std::format("the rules should be refused:\n{}", compilation->show()), location};
    }
    return std::move(compilation.error());
}

// The warnings of a compilation that must succeed.
inline Algex::Diagnostics warningsOf(Compilation compilation, std::source_location location = std::source_location::current())
{
    return patternOf(std::move(compilation), location).warnings();
}

inline Algex::Pattern compiled(const TestedRules& tested, std::source_location location = std::source_location::current())
{
    return patternOf(compile(tested, location), location);
}

// The kernel the rules are translated to.
inline Algex::KernelPattern kernelOf(const TestedRules& tested, std::source_location location = std::source_location::current())
{
    const std::vector<Algex::RuleSource> sources = tested.asRulesOfAProgram([](const Algex::Rules& rules) { return rules.sourcesOfTheTree(); });
    const auto syntax = Algex::parseRules(sources);
    if (!syntax) {
        throw Testing::FailedExpectation{std::format("the rules are refused: {}", syntax.error().front().message), location};
    }
    auto translated = Algex::translateToKernel(*syntax);
    if (!translated) {
        throw Testing::FailedExpectation{std::format("the rules are refused: {}", translated.error().front().message), location};
    }
    return std::move(translated->kernel);
}

// The same kernel, as text.
inline std::string kernelTextOf(const TestedRules& tested, std::source_location location = std::source_location::current())
{
    return compiled(tested, location)._show();
}

// How deep the reference recognizer goes into the pattern: it calls itself for each expression inside another one, and
// for each part of a concatenation after the first.
inline std::size_t depthForTheReference(const Algex::KernelPattern& kernel)
{
    std::vector<std::size_t> depthOf;
    for (const Algex::KernelExpression& expression : kernel.expressions) {
        const std::span<const Algex::ExpressionIndex> parts = Algex::partsOf(expression);
        std::size_t deepestPart = 0;
        for (const Algex::ExpressionIndex part : parts) {
            deepestPart = std::max(deepestPart, depthOf[part]);
        }
        depthOf.push_back(deepestPart + (std::holds_alternative<Algex::Concatenation>(expression) ? parts.size() : 1));
    }
    return std::ranges::max(depthOf);
}

// The pattern gives this answer for each word. So does the reference recognizer, when the word is short enough for it and
// the pattern not so deep that it would exhaust the stack.
inline void expectAnswer(bool expected, const TestedRules& tested, const std::vector<std::string_view>& words, std::source_location location)
{
    constexpr std::size_t longestWordForTheReference = 100;
    constexpr std::size_t greatestDepthForTheReference = 100;
    const Algex::Pattern pattern = compiled(tested, location);
    const Algex::KernelPattern kernel = kernelOf(tested, location);
    const bool isTooDeepForTheReference = depthForTheReference(kernel) > greatestDepthForTheReference;
    for (const std::string_view word : words) {
        const std::string_view answer = expected ? "accepted" : "refused";
        Testing::expectTrue(pattern.accepts(word) == expected, std::format("\"{}\" should be {} by\n{}", word, answer, pattern.show()), location);
        if (!isTooDeepForTheReference && word.size() <= longestWordForTheReference) {
            Testing::expectTrue(ReferenceRecognizer::wordBelongsToRule(kernel, kernel.startRule, *Algex::decodeUtf8(word)) == expected,
                std::format("\"{}\" should be {} by the reference recognizer for\n{}", word, answer, pattern.show()), location);
        }
    }
}

inline void expectAccepted(const TestedRules& tested, const std::vector<std::string_view>& words, std::source_location location = std::source_location::current())
{
    expectAnswer(true, tested, words, location);
}

inline void expectRefused(const TestedRules& tested, const std::vector<std::string_view>& words, std::source_location location = std::source_location::current())
{
    expectAnswer(false, tested, words, location);
}

// One of the diagnostics must stand at this place, such as "expression of rule A, column 3", with a message that
// holds this text. The place of what is about a rule as a whole is "".
inline void expectDiagnosticAt(const Algex::Diagnostics& diagnostics, std::string_view place, std::string_view partOfTheMessage,
    std::source_location location = std::source_location::current())
{
    for (const Algex::Diagnostic& diagnostic : diagnostics) {
        if (diagnostics.placeOf(diagnostic) == place && diagnostic.message.contains(partOfTheMessage)) {
            return;
        }
    }
    throw Testing::FailedExpectation{std::format("nothing at \"{}\" holds \"{}\"; what is said is:\n{}", place, partOfTheMessage, diagnostics), location};
}

// The rules must be refused, for this reason at this place.
inline void expectRefusal(const TestedRules& tested, std::string_view place, std::string_view partOfTheMessage, std::source_location location = std::source_location::current())
{
    expectDiagnosticAt(refusalsOf(compile(tested, location), location), place, partOfTheMessage, location);
}

// The rules must be accepted, with this warning at this place.
inline void expectWarning(const TestedRules& tested, std::string_view place, std::string_view partOfTheMessage, std::source_location location = std::source_location::current())
{
    expectDiagnosticAt(warningsOf(compile(tested, location), location), place, partOfTheMessage, location);
}

// What comes before each message: the place of the C++ source that asked for the compilation, then the severity.
inline std::string prefixOf(std::source_location placeOfTheCall, std::string_view severity)
{
    return std::format("{}:{}:{}: {}: ", placeOfTheCall.file_name(), placeOfTheCall.line(), placeOfTheCall.column(), severity);
}

inline std::string repeated(std::string_view piece, std::size_t count, std::string_view separator = "")
{
    std::string text;
    for (std::size_t index = 0; index < count; ++index) {
        text.append(index == 0 ? "" : separator).append(piece);
    }
    return text;
}

// The same sequence on every platform, unlike the distributions of <random>.
class RepeatableRandom {
public:
    explicit RepeatableRandom(std::uint64_t seed)
        : state(seed * 0x9E3779B97F4A7C15ULL + 0x2545F4914F6CDD1DULL)
    {
    }

    // A number in [0, bound), for a bound of 1 at least.
    std::uint32_t below(std::uint32_t bound)
    {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        return static_cast<std::uint32_t>(((state * 0x2545F4914F6CDD1DULL) >> 33) % bound);
    }

    // A number in [least, most].
    int between(int least, int most) { return least + static_cast<int>(below(static_cast<std::uint32_t>(most - least + 1))); }

    bool oneTimeIn(std::uint32_t count) { return below(count) == 0; }

private:
    std::uint64_t state;
};

}
