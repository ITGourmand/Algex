#pragma once

#include "Algex/RuleSource.hpp"
#include "Algex/WordExplainer.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace Algex {

// The explanation as a few lines of text: the rules that read the word, each one under the one that called it, or where
// the word had to stop and what was missing there. The written rules come first in the pattern, in the same order.
[[nodiscard]] std::string describe(const Explanation& explanation, std::string_view utf8Word, const KernelPattern& pattern, const std::vector<RuleSource>& writtenRules);

// The same for a text that is no word, since it is not valid UTF-8.
[[nodiscard]] std::string describeTextThatIsNotUtf8(std::string_view text);

}
