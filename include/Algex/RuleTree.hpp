#pragma once

#include "Algex/RuleSource.hpp"
#include "Algex/SharedRule.hpp"

#include <vector>

namespace Algex {

// The rules that are compiled together when this one is compiled: itself, then the rules it was given, each one
// followed by its own, and each rule once however many it was given to. It is rule 0.
[[nodiscard]] std::vector<RuleSource> sourcesOfTheTreeOf(const SharedRule& rule);

}
