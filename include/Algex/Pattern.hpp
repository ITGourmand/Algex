#pragma once

#include "Algex/Diagnostic.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/ReadersAtRest.hpp"
#include "Algex/ReadingSteps.hpp"
#include "Algex/RuleSource.hpp"
#include "Algex/Rules.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

// A set of rules checked and translated to the kernel, ready to answer about words.
// It is a picture of the rules at the moment of the compilation: later changes to them need another compilation.
class Pattern {
public:
    // The pattern, or the reasons why it is refused (docs/guide.md, section 5). The place of the call is kept for the
    // messages. The first form compiles one rule without a name.
    [[nodiscard]] static std::expected<Pattern, Diagnostics> compile(std::string_view expression, std::string_view condition = {},
        PlaceInAProgram placeOfTheCall = std::source_location::current());
    [[nodiscard]] static std::expected<Pattern, Diagnostics> compile(const Rule& rule, PlaceInAProgram placeOfTheCall = std::source_location::current());
    [[nodiscard]] static std::expected<Pattern, Diagnostics> compile(const Rules& rules, PlaceInAProgram placeOfTheCall = std::source_location::current());

    // To move a pattern is to copy it, which costs little: the object that it leaves can still be asked.
    Pattern(const Pattern&) = default;
    Pattern& operator=(const Pattern&) = default;

    // Whether the whole word belongs to the language of the start rule. A word that is not valid UTF-8 belongs to no
    // language. Throws when there are too many ways to read the word at once, or a condition is beyond the solver
    // (docs/guide.md, section 4).
    [[nodiscard]] bool accepts(std::string_view utf8Word) const;
    [[nodiscard]] bool accepts(std::u32string_view word) const;

    // Why the pattern accepts the word or refuses it, for whoever debugs a pattern: the rules that read each part of the
    // word and the values of their variables, or where the word had to stop, what was expected there and which conditions
    // did not hold (docs/guide.md, section 4). The word is read more slowly than accepts does. Throws what accepts throws.
    [[nodiscard]] std::string explain(std::string_view utf8Word) const;

    // Examples of words that the pattern accepts, all different: as many as asked, or all of them when the pattern has
    // fewer. The seed 0 gives the first ones, from the shortest to the longest, a before b; any other seed draws them at
    // random, always the same ones for one seed. Throws when the words are out of reach (docs/guide.md, section 4).
    [[nodiscard]] std::vector<std::string> generate(std::size_t exampleCount, std::uint64_t seed = 0) const;

    // What compiles and still looks like a mistake: a bare word that may be a call without its angle brackets, a rule
    // that a Rules was given and never calls, an invisible character, a rule that matches no word.
    [[nodiscard]] const Diagnostics& warnings() const { return compilationWarnings; }

    // The rules as they were written, one per line,  Name = expression where condition,  each one indented under the
    // rule that was given it. The rules of a Rules are shown the first time only; "…" stands for them afterwards.
    [[nodiscard]] std::string show() const;

    // For debugging: the rules once translated to the kernel, in the same notation. What it prints may change from
    // one version to the next.
    [[nodiscard]] std::string _show() const;

private:
    // What was compiled does not change: the copies of a pattern share it.
    struct Compiled {
        explicit Compiled(KernelPattern translatedPattern);

        KernelPattern kernel;
        ReadingSteps steps;
        mutable ReadersAtRest readers;
    };

    Pattern(KernelPattern translatedPattern, std::shared_ptr<const std::vector<RuleSource>> rulesAsWritten, Diagnostics warnings);

    [[nodiscard]] static std::expected<Pattern, Diagnostics> compileSources(std::vector<RuleSource> sources, PlaceInAProgram placeOfTheCall);
    template <typename Word>
    [[nodiscard]] bool someReaderAccepts(Word word) const;

    std::shared_ptr<const Compiled> compiled;
    std::shared_ptr<const std::vector<RuleSource>> writtenRules;
    Diagnostics compilationWarnings;
};

}
