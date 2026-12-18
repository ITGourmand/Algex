#pragma once

#include "Algex/Algex.hpp"
#include "Testing.hpp"

#include <cstddef>
#include <cstdint>
#include <format>
#include <source_location>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace PatternTesting {

inline std::string describeEach(const std::vector<Algex::Diagnostic>& diagnostics, std::string_view patternSource)
{
    std::string description;
    for (const Algex::Diagnostic& diagnostic : diagnostics) {
        description += Algex::describeDiagnostic(diagnostic, patternSource) + "\n";
    }
    return description;
}

inline Algex::Pattern compiled(std::string_view patternSource, std::source_location location = std::source_location::current())
{
    auto pattern = Algex::Pattern::compile(patternSource);
    if (!pattern) {
        throw Testing::FailedExpectation{std::format("the pattern is refused:\n{}", describeEach(pattern.error(), patternSource)), location};
    }
    return std::move(*pattern);
}

inline std::string kernelOf(std::string_view patternSource, std::source_location location = std::source_location::current())
{
    return compiled(patternSource, location).describeKernel();
}

inline void expectAccepted(std::string_view patternSource, std::vector<std::string_view> words, std::source_location location = std::source_location::current())
{
    const Algex::Pattern pattern = compiled(patternSource, location);
    for (const std::string_view word : words) {
        Testing::expectTrue(pattern.accepts(word), std::format("{} should accept \"{}\"", patternSource, word), location);
    }
}

inline void expectRefused(std::string_view patternSource, std::vector<std::string_view> words, std::source_location location = std::source_location::current())
{
    const Algex::Pattern pattern = compiled(patternSource, location);
    for (const std::string_view word : words) {
        Testing::expectTrue(!pattern.accepts(word), std::format("{} should refuse \"{}\"", patternSource, word), location);
    }
}

// The pattern must be refused, with a diagnostic at this line and column whose message holds this text.
inline void expectDiagnostic(std::string_view patternSource, std::size_t line, std::size_t column, std::string_view partOfTheMessage,
    std::source_location location = std::source_location::current())
{
    const auto pattern = Algex::Pattern::compile(patternSource);
    if (pattern) {
        throw Testing::FailedExpectation{std::format("the pattern should be refused: {}", patternSource), location};
    }
    for (const Algex::Diagnostic& diagnostic : pattern.error()) {
        const Algex::LineAndColumn position = Algex::lineAndColumnOf(patternSource, diagnostic.span.begin);
        if (position.line == line && position.column == column && diagnostic.message.contains(partOfTheMessage)) {
            return;
        }
    }
    throw Testing::FailedExpectation{
        std::format("no diagnostic at line {}, column {} holds \"{}\"; the diagnostics are:\n{}", line, column, partOfTheMessage, describeEach(pattern.error(), patternSource)),
        location};
}

// The same sequence on every platform, unlike the distributions of <random>.
class RepeatableRandom {
public:
    explicit RepeatableRandom(std::uint64_t seed)
        : state(seed * 0x9E3779B97F4A7C15ULL + 0x2545F4914F6CDD1DULL)
    {
    }

    // A number in [0, bound).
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
