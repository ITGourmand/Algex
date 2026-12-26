#pragma once

#include "Algex/ReadingSteps.hpp"
#include "Algex/WrittenPlaces.hpp"

namespace Algex {

// Gives the steps to the rules that were written, one place after the other. Only the places and the rules that a reading
// may reach from the first rule are kept, in the order in which they are found.
[[nodiscard]] ReadingSteps withTheStepsLaidOut(ReadingSteps written, const WrittenPlaces& places);

}
