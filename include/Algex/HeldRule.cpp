#include "Algex/HeldRule.hpp"

#include "Algex/RuleFamily.hpp"
#include "Algex/SharedRule.hpp"

#include <stdexcept>
#include <utility>

namespace Algex {

void HeldRule::LetGo::operator()(SharedRule* heldRule) const noexcept
{
    RuleFamily::letGoOf(*heldRule);
}

HeldRule::HeldRule(std::string name, std::string expression, std::string condition)
    : rule(new SharedRule)
{
    rule->texts = {std::move(name), std::move(expression), std::move(condition)};
}

HeldRule::HeldRule(const HeldRule& other)
    : rule(new SharedRule)
{
    takeTheContentOf(*other);
}

HeldRule& HeldRule::operator=(const HeldRule& other)
{
    if (rule == nullptr) {
        rule = std::move(HeldRule(other).rule);
    } else if (this != &other) {
        RuleFamily::takeBackEveryRule(*rule);
        takeTheContentOf(*other);
    }
    return *this;
}

HeldRule& HeldRule::operator=(HeldRule&& other)
{
    const bool theRuleItselfMoves = rule == nullptr || other->wasGivenToAnotherRule;
    if (theRuleItselfMoves) {
        rule = std::move(other.rule);
        return *this;
    }
    return *this = std::as_const(other);
}

SharedRule& HeldRule::operator*() const
{
    if (rule == nullptr) {
        throw std::logic_error("Algex: this object holds no rule any more: its rule was moved to another object");
    }
    return *rule;
}

// The texts, and the rules it was given. A rule that was given itself is copied into one that is given itself.
void HeldRule::takeTheContentOf(const SharedRule& other)
{
    rule->texts = other.texts;
    rule->canBeGivenRules = other.canBeGivenRules;
    for (SharedRule* const given : other.givenRules.places()) {
        if (given != nullptr) {
            RuleFamily::give(*rule, given == &other ? *rule : *given);
        }
    }
}

}
