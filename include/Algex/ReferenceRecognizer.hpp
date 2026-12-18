#pragma once

#include "Algex/Kernel.hpp"

#include <cstddef>
#include <stdexcept>
#include <string_view>

namespace Algex {

// The recognizer remembers one answer per part of the pattern and per span of the word. A word that would take more
// than this many answers is too long for it.
inline constexpr std::size_t maximumAnswersRememberedForOneWord = 16'000'000;

class WordTooLongForTheReferenceRecognizer : public std::length_error {
public:
    using std::length_error::length_error;
};

// Whether the word belongs to the language of the rule, decided by following the equations of docs/semantics.md.
// This recognizer is the reference: simple rather than fast, and the answer any other recognizer is compared with.
// Its time and its memory grow with the square of the length of the word and beyond (docs/reference-recognizer.md).
// The pattern must be well-formed. Throws WordTooLongForTheReferenceRecognizer, and what conditionHasSolution throws.
[[nodiscard]] bool wordBelongsToRule(const KernelPattern& pattern, RuleIndex rule, std::u32string_view word);

}
