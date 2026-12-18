#pragma once

#include "Algex/Diagnostic.hpp"
#include "Algex/Kernel.hpp"

#include <expected>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

// A set of rules written in the pattern syntax (docs/syntax.md), checked and translated to the kernel.
class Pattern {
public:
    // The pattern, or every reason why it is refused.
    [[nodiscard]] static std::expected<Pattern, std::vector<Diagnostic>> compile(std::string_view patternSource);

    // Whether the whole word belongs to the language of the start rule, the first rule of the source.
    // A word that is not valid UTF-8 belongs to no language. The answer comes from the reference recognizer, which
    // throws when the word is too long for it or a condition is beyond its solver (docs/reference-recognizer.md).
    [[nodiscard]] bool accepts(std::string_view utf8Word) const;
    [[nodiscard]] bool accepts(std::u32string_view word) const;

    // The same question for any rule of kernel().
    [[nodiscard]] bool ruleAccepts(RuleIndex rule, std::u32string_view word) const;

    [[nodiscard]] const KernelPattern& kernel() const { return kernelPattern; }
    [[nodiscard]] std::string describeKernel() const;

private:
    explicit Pattern(KernelPattern translatedPattern);

    KernelPattern kernelPattern;
};

}
