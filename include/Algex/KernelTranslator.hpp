#pragma once

#include "Algex/Diagnostic.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/PatternSyntax.hpp"

#include <cstddef>
#include <expected>
#include <vector>

namespace Algex {

// A constant repetition whose body holds a repetition counted by a variable, as in ('a'{n} 'b'){3}, is written out as
// copies of that body. This is the largest number of copies one repetition may ask for; such repetitions inside one
// another multiply their copies, and the product obeys the same limit.
inline constexpr std::size_t maximumCopiesOfOneRepetition = 1000;

// Rewrites the sugar into the five constructions of the kernel (docs/syntax.md gives each translation) and applies
// the static rules: every rule called is defined, no repetition counted by a variable lies inside a loop, and the
// variables of a condition, a computed count being one, are bound on every path of their rule.
[[nodiscard]] std::expected<KernelPattern, std::vector<Diagnostic>> translateToKernel(const PatternSyntax& syntax);

}
