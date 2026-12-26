#pragma once

#include "Algex/ReadingSteps.hpp"
#include "Algex/WrittenPlaces.hpp"

#include <cstddef>

namespace Algex {

// A rule that is called and only reads characters is a regular expression. It is written in the place of its calls, where no
// reading has to wait for it, unless it takes more than this number of steps. A rule that called it may then only read
// characters in its turn: a sum, a line made of sums, a text made of lines.
void writeTheRegularRulesInThePlaceOfTheirCalls(const ReadingSteps& written, std::size_t mostStepsOfACopy, WrittenPlaces& places);

}
