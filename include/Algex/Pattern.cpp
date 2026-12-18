#include "Algex/Pattern.hpp"

#include "Algex/KernelTranslator.hpp"
#include "Algex/PatternParser.hpp"
#include "Algex/ReferenceRecognizer.hpp"
#include "Algex/Utf8.hpp"

#include <optional>
#include <utility>

namespace Algex {

Pattern::Pattern(KernelPattern translatedPattern)
    : kernelPattern(std::move(translatedPattern))
{
}

std::expected<Pattern, std::vector<Diagnostic>> Pattern::compile(std::string_view patternSource)
{
    std::expected<PatternSyntax, Diagnostic> syntax = parsePattern(patternSource);
    if (!syntax) {
        return std::unexpected(std::vector<Diagnostic>{std::move(syntax.error())});
    }
    std::expected<KernelPattern, std::vector<Diagnostic>> kernel = translateToKernel(*syntax);
    if (!kernel) {
        return std::unexpected(std::move(kernel.error()));
    }
    return Pattern(std::move(*kernel));
}

bool Pattern::accepts(std::string_view utf8Word) const
{
    const std::optional<std::u32string> word = decodeUtf8(utf8Word);
    return word && accepts(*word);
}

bool Pattern::accepts(std::u32string_view word) const
{
    return ruleAccepts(kernelPattern.startRule, word);
}

bool Pattern::ruleAccepts(RuleIndex rule, std::u32string_view word) const
{
    return wordBelongsToRule(kernelPattern, rule, word);
}

std::string Pattern::describeKernel() const
{
    return describeKernelPattern(kernelPattern);
}

}
