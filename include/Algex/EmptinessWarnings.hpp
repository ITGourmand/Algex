#pragma once

#include "Algex/Diagnostic.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/PatternSyntax.hpp"

#include <vector>

namespace Algex {

// One warning for each written rule that matches no word, with what stands in its way (docs/syntax.md, section 7).
// The kernel is the translation of the written rules, each under its own number; the last argument tells which of
// them hold a computed count, whose hidden condition may be why no word is left.
[[nodiscard]] std::vector<Diagnostic> warningsAboutRulesThatMatchNoWord(const PatternSyntax& syntax, const KernelPattern& kernel,
    const std::vector<bool>& writtenRuleHoldsAComputedCount);

}
