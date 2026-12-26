#pragma once

#include "Algex/Kernel.hpp"

#include <vector>

namespace Algex {

// The condition of a rule, cut into parts that have to hold together. A part that speaks of a remainder speaks of the
// variables of the dividend.
struct ConditionParts {
    // For each variable of the rule: the parts that speak of it and of no other.
    std::vector<std::vector<ConditionIndex>> aboutOneVariable;
    // The parts that speak of several variables, and whether a variable is one of them.
    std::vector<ConditionIndex> aboutSeveral;
    std::vector<bool> isAmongSeveral;
    std::vector<ConditionIndex> aboutNone;
    // For each remainder of the rule: those that say what it is. They hold for some quotient, whatever the dividend.
    std::vector<std::vector<ConditionIndex>> definitionsOf;
};

[[nodiscard]] ConditionParts partsOfTheConditionOf(const KernelRule& rule, const KernelPattern& pattern);

// Some of the parts, with the definition of each remainder that they speak of.
[[nodiscard]] std::vector<ConditionIndex> withTheirDefinitions(std::vector<ConditionIndex> someParts, const ConditionParts& parts, const KernelRule& rule, const KernelPattern& pattern);

}
