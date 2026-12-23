#pragma once

#include "Algex/Kernel.hpp"

#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace Algex {

// What a search for words may take, in steps of about ten nanoseconds: a few seconds, and a gigabyte at the very most,
// since a word that is kept takes a step for each of its characters.
inline constexpr std::size_t maximumStepsOfOneSearchForWords = 200'000'000;

class WordsOutOfReach : public std::length_error {
public:
    using std::length_error::length_error;
};

// The first words of the language of the rule: as many as asked, or all of them when it has fewer. They go from the
// shortest to the longest and, for one length, in the order of CharacterOrder.hpp (docs/examples.md, section 2).
// The pattern must be well-formed. Throws WordsOutOfReach when finding the next word takes more than this number of
// steps, and what conditionHasSolution throws.
[[nodiscard]] std::vector<std::u32string> firstWordsOfRule(const KernelPattern& pattern, RuleIndex rule, std::size_t wordCount,
    std::size_t mostSteps = maximumStepsOfOneSearchForWords);

}
