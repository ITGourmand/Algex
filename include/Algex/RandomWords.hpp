#pragma once

#include "Algex/Kernel.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Algex {

// Words of the language of the rule drawn at random, all different: as many as asked, or all of them when it has fewer.
// The same seed draws the same words on every system. The words are small, and every way through the rules has a
// chance, whatever the length of its words (docs/examples.md, section 3).
// The pattern must be well-formed. When too many draws give a word that was drawn already, the first words of the rule
// complete the list, and what firstWordsOfRule throws may come.
[[nodiscard]] std::vector<std::u32string> randomWordsOfRule(const KernelPattern& pattern, RuleIndex rule, std::size_t wordCount, std::uint64_t seed);

}
