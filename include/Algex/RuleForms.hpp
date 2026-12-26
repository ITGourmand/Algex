#pragma once

#include "Algex/PlaceComparison.hpp"
#include "Algex/ReadingSteps.hpp"
#include "Algex/WrittenPlaces.hpp"

#include <map>
#include <optional>
#include <set>

namespace Algex {

using StepsLeftOut = std::set<StepAt>;

// For each call of a rule to itself, the steps of the rule that it never takes. Nothing for a call that nobody makes.
using WhatCallsLeaveOut = std::map<StepAt, std::optional<StepsLeftOut>>;

// Writes the rule once more for each kind of call, without what this kind leaves out. The whole rule keeps its number, and
// its other forms are added to the rules that are called. A step that goes on to the first place of the rule starts it
// again: it becomes a call that nothing comes after.
void writeTheFormsOf(const RuleThatCallsItself& rule, const WhatCallsLeaveOut& leftOutBy, WrittenPlaces& places, ReadingSteps& written);

}
