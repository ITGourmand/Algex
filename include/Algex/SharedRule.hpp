#pragma once

#include "Algex/GivenRules.hpp"

#include <string>

namespace Algex {

class RuleFamily;

struct RuleTexts {
    std::string name;
    std::string expression;
    std::string condition;
};

// A rule, shared by the object of the program that holds it (HeldRule) and by the rules that were given it.
struct SharedRule {
    RuleTexts texts;
    // Whether it is the rule of a Rules, which calls the rules it was given; otherwise it calls nothing but itself.
    bool canBeGivenRules = false;
    GivenRules givenRules;
    bool wasGivenToAnotherRule = false;

    // What decides how long the rule lives. It belongs to the family, which a rule has once it is tied to another one.
    RuleFamily* family = nullptr;
    bool isHeldByTheProgram = true;
    bool isReached = false;
    SharedRule* nextToFollow = nullptr;
};

}
