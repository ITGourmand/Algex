#pragma once

#include "Algex/Diagnostic.hpp"
#include "Algex/PatternSyntax.hpp"

#include <vector>

namespace Algex {

// What compiles and looks like a mistake in the rules as they are written (docs/syntax.md, section 7): a bare word that
// may be a call without its angle brackets, a rule that is given and never called, an invisible character.
// The rules are ones that translateToKernel accepts: each name that they call leads to one rule.
[[nodiscard]] std::vector<Diagnostic> warningsAboutWhatIsWritten(const PatternSyntax& syntax);

}
