#include "Algex/Pattern.hpp"

#include "Algex/ExplanationText.hpp"
#include "Algex/FirstWords.hpp"
#include "Algex/KernelTranslator.hpp"
#include "Algex/PatternParser.hpp"
#include "Algex/RandomWords.hpp"
#include "Algex/Utf8.hpp"
#include "Algex/WordExplainer.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <ranges>
#include <utility>

namespace Algex {

namespace {

constexpr std::size_t spacesOfOneLevelOfTheTree = 2;
constexpr std::string_view whatStandsForRulesAlreadyShown = "\u2026";

void appendLineOfTheTree(std::string& text, std::size_t depth, std::string_view line)
{
    text.append(spacesOfOneLevelOfTheTree * depth, ' ').append(line).push_back('\n');
}

// The rules that a rule was given: the ones it may call, itself left out.
std::vector<std::uint32_t> rulesGivenTo(std::uint32_t rule, const RuleSource& source)
{
    std::vector<std::uint32_t> givenRules = source.callableRules;
    std::erase(givenRules, rule);
    return givenRules;
}

}

Pattern::Compiled::Compiled(KernelPattern translatedPattern)
    : kernel(std::move(translatedPattern))
    , steps(readingStepsOf(kernel, kernel.startRule))
    , readers(steps)
{
}

Pattern::Pattern(KernelPattern translatedPattern, std::shared_ptr<const std::vector<RuleSource>> rulesAsWritten, Diagnostics warnings)
    : compiled(std::make_shared<const Compiled>(std::move(translatedPattern)))
    , writtenRules(std::move(rulesAsWritten))
    , compilationWarnings(std::move(warnings))
{
}

std::expected<Pattern, Diagnostics> Pattern::compile(std::string_view expression, std::string_view condition, PlaceInAProgram placeOfTheCall)
{
    return compileSources({RuleSource{.name = {}, .expression = std::string(expression), .condition = std::string(condition)}}, std::move(placeOfTheCall));
}

std::expected<Pattern, Diagnostics> Pattern::compile(const Rule& rule, PlaceInAProgram placeOfTheCall)
{
    return compileSources(rule.sourcesOfTheTree(), std::move(placeOfTheCall));
}

std::expected<Pattern, Diagnostics> Pattern::compile(const Rules& rules, PlaceInAProgram placeOfTheCall)
{
    return compileSources(rules.sourcesOfTheTree(), std::move(placeOfTheCall));
}

std::expected<Pattern, Diagnostics> Pattern::compileSources(std::vector<RuleSource> sources, PlaceInAProgram placeOfTheCall)
{
    const auto rules = std::make_shared<const std::vector<RuleSource>>(std::move(sources));
    const auto refusedFor = [&](std::vector<Diagnostic> refusals) { return std::unexpected(Diagnostics(Severity::Refusal, std::move(refusals), rules, placeOfTheCall)); };

    auto syntax = parseRules(*rules);
    if (!syntax) {
        return refusedFor(std::move(syntax.error()));
    }
    auto translated = translateToKernel(*syntax);
    if (!translated) {
        return refusedFor(std::move(translated.error()));
    }
    return Pattern(std::move(translated->kernel), rules, Diagnostics(Severity::Warning, std::move(translated->warnings), rules, placeOfTheCall));
}

bool Pattern::accepts(std::string_view utf8Word) const
{
    return someReaderAccepts(utf8Word);
}

bool Pattern::accepts(std::u32string_view word) const
{
    return someReaderAccepts(word);
}

// A reader that throws does not come back.
template <typename Word>
bool Pattern::someReaderAccepts(Word word) const
{
    std::unique_ptr<WordReader> reader = compiled->readers.take();
    const bool isAccepted = reader->accepts(word);
    compiled->readers.giveBack(std::move(reader));
    return isAccepted;
}

std::string Pattern::explain(std::string_view utf8Word) const
{
    const std::optional<std::u32string> word = decodeUtf8(utf8Word);
    if (!word) {
        return describeTextThatIsNotUtf8(utf8Word);
    }
    const KernelPattern& kernel = compiled->kernel;
    return describe(explanationOf(*word, kernel, kernel.startRule), utf8Word, kernel, *writtenRules);
}

std::vector<std::string> Pattern::generate(std::size_t exampleCount, std::uint64_t seed) const
{
    const KernelPattern& kernel = compiled->kernel;
    const std::vector<std::u32string> words = seed == 0 ? firstWordsOfRule(kernel, kernel.startRule, exampleCount) : randomWordsOfRule(kernel, kernel.startRule, exampleCount, seed);
    std::vector<std::string> examples;
    for (const std::u32string& word : words) {
        examples.push_back(encodeUtf8(word));
    }
    return examples;
}

std::string Pattern::show() const
{
    // A rule that waits to be shown, and how deep it stands in the tree.
    struct RuleToShow {
        std::uint32_t rule = 0;
        std::size_t depth = 0;
    };
    std::string text;
    std::vector<bool> givenRulesAreShown(writtenRules->size(), false);
    std::vector<RuleToShow> rulesToShow{RuleToShow{}};
    while (!rulesToShow.empty()) {
        const RuleToShow shown = rulesToShow.back();
        rulesToShow.pop_back();
        const RuleSource& source = (*writtenRules)[shown.rule];
        appendLineOfTheTree(text, shown.depth, shownOnOneLine(source.name, source.expression, source.condition));
        const std::vector<std::uint32_t> givenRules = rulesGivenTo(shown.rule, source);
        if (givenRules.empty()) {
            continue;
        }
        if (givenRulesAreShown[shown.rule]) {
            appendLineOfTheTree(text, shown.depth + 1, whatStandsForRulesAlreadyShown);
            continue;
        }
        givenRulesAreShown[shown.rule] = true;
        for (const std::uint32_t givenRule : givenRules | std::views::reverse) {
            rulesToShow.push_back({givenRule, shown.depth + 1});
        }
    }
    return text;
}

std::string Pattern::_show() const
{
    return describeKernelPattern(compiled->kernel);
}

}
