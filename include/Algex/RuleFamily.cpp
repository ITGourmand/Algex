#include "Algex/RuleFamily.hpp"

#include <algorithm>
#include <iterator>
#include <mutex>
#include <ranges>
#include <utility>

namespace Algex {

namespace {

// Never destroyed: a rule with static storage duration may be let go after everything else in this file is gone.
std::mutex& lockOfTheFamilies()
{
    static std::mutex& lock = *new std::mutex;
    return lock;
}

using OneThreadAtATime = std::lock_guard<std::mutex>;

}

void RuleFamily::give(SharedRule& rule, SharedRule& givenRule)
{
    const OneThreadAtATime locked(lockOfTheFamilies());
    joinTheFamiliesOf(rule, givenRule);
    rule.givenRules.add(givenRule);
    givenRule.wasGivenToAnotherRule = givenRule.wasGivenToAnotherRule || &givenRule != &rule;
}

std::size_t RuleFamily::takeBack(SharedRule& rule, const SharedRule& givenRule)
{
    const OneThreadAtATime locked(lockOfTheFamilies());
    return rule.givenRules.remove(givenRule);
}

std::size_t RuleFamily::takeBackThoseNamed(SharedRule& rule, std::string_view name)
{
    const OneThreadAtATime locked(lockOfTheFamilies());
    return rule.givenRules.removeThoseNamed(name);
}

void RuleFamily::takeBackEveryRule(SharedRule& rule)
{
    const OneThreadAtATime locked(lockOfTheFamilies());
    rule.givenRules = GivenRules();
}

void RuleFamily::letGoOf(SharedRule& rule) noexcept
{
    const OneThreadAtATime locked(lockOfTheFamilies());
    RuleFamily* const family = rule.family;
    if (family == nullptr) {
        delete &rule;
        return;
    }
    rule.isHeldByTheProgram = false;
    --family->countOfRulesHeld;
    ++family->countOfRulesLetGo;
    if (family->isOutOfReach()) {
        delete family;
    } else if (family->manyRulesWereLetGo()) {
        family->forgetTheRulesThatAreNoLongerReached();
    }
}

RuleFamily::RuleFamily(SharedRule& onlyRule)
    : countOfRulesHeld(1)
{
    rules.emplace_back(&onlyRule);
    onlyRule.family = this;
}

RuleFamily& RuleFamily::familyOf(SharedRule& rule)
{
    return rule.family != nullptr ? *rule.family : *new RuleFamily(rule);
}

// The smaller family joins the larger one: a rule changes family a few times at most, however many it is tied to.
void RuleFamily::joinTheFamiliesOf(SharedRule& one, SharedRule& other)
{
    RuleFamily* larger = &familyOf(one);
    RuleFamily* smaller = &familyOf(other);
    if (larger == smaller) {
        return;
    }
    if (larger->rules.size() < smaller->rules.size()) {
        std::swap(larger, smaller);
    }
    larger->takeOverTheRulesOf(*smaller);
    delete smaller;
}

// Moving the rules is the only step that can fail, and then it changes nothing: it comes first.
void RuleFamily::takeOverTheRulesOf(RuleFamily& smaller)
{
    const std::size_t countBefore = rules.size();
    rules.insert(rules.end(), std::make_move_iterator(smaller.rules.begin()), std::make_move_iterator(smaller.rules.end()));
    std::ranges::for_each(rules | std::views::drop(countBefore), [&](const std::unique_ptr<SharedRule>& rule) { rule->family = this; });
    countOfRulesHeld += smaller.countOfRulesHeld;
    countOfRulesLetGo += smaller.countOfRulesLetGo;
}

void RuleFamily::forgetTheRulesThatAreNoLongerReached() noexcept
{
    markTheRulesThatAreReached();
    std::erase_if(rules, [](const std::unique_ptr<SharedRule>& rule) { return !rule->isReached; });
    std::ranges::for_each(rules, [](const std::unique_ptr<SharedRule>& rule) { rule->isReached = false; });
    countOfRulesLetGo = 0;
}

// The rules to follow are chained to one another, which takes no memory: nothing here can fail.
void RuleFamily::markTheRulesThatAreReached() noexcept
{
    SharedRule* lastToFollow = nullptr;
    const auto reach = [&](SharedRule& rule) {
        if (!rule.isReached) {
            rule.isReached = true;
            rule.nextToFollow = std::exchange(lastToFollow, &rule);
        }
    };
    for (const std::unique_ptr<SharedRule>& rule : rules) {
        if (rule->isHeldByTheProgram) {
            reach(*rule);
        }
    }
    while (lastToFollow != nullptr) {
        const SharedRule& followed = *std::exchange(lastToFollow, lastToFollow->nextToFollow);
        for (SharedRule* const given : followed.givenRules.places()) {
            if (given != nullptr) {
                reach(*given);
            }
        }
    }
}

}
