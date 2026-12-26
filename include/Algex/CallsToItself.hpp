#pragma once

#include "Algex/ReadingSteps.hpp"
#include "Algex/WrittenPlaces.hpp"

#include <cstdint>

namespace Algex {

// Makes a rule that calls itself read a word in fewer ways: a call reads only what its caller cannot read by itself
// (docs/engine.md, section 3). S = <S>\+<S>|1 reads any sum as 1(\+1)* does, without a call. The steps of the rule are
// written, and not laid out yet. A rule that is called for less than the whole of it is added to those that are called.
void shortenTheCallsToItselfOf(std::uint32_t calledRule, WrittenPlaces& places, ReadingSteps& written);

}
