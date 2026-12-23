#pragma once

#include "Algex/SharedRule.hpp"

#include <cstddef>
#include <memory>
#include <string_view>
#include <vector>

namespace Algex {

// The rules that are tied to one another because one of them was given to another, directly or through others.
//
// A rule lives as long as the program reaches it: an object of the program holds it, or a rule that the program
// reaches was given it. Counting how many rules need each rule would not tell: two Rules that were given each other
// need each other for ever. So the family owns its rules, and looks from time to time for those that are no longer
// reached: once more than half of it was let go. On average, letting go of a rule thus costs no more than giving one,
// and a family never takes more than a few times what the program reached at one time. It ends with the last of its
// rules that the program holds.
//
// Several threads may build Rules of their own around one given rule, which ties them all. Each function below may be
// called from any thread: one thread at a time touches the families.
class RuleFamily {
public:
    static void give(SharedRule& rule, SharedRule& givenRule);
    // The first two answer how many rules were taken back.
    static std::size_t takeBack(SharedRule& rule, const SharedRule& givenRule);
    static std::size_t takeBackThoseNamed(SharedRule& rule, std::string_view name);
    static void takeBackEveryRule(SharedRule& rule);
    // The object of the program that held the rule is gone. The rule goes with it, unless it is still reached.
    static void letGoOf(SharedRule& rule) noexcept;

private:
    explicit RuleFamily(SharedRule& onlyRule);

    [[nodiscard]] static RuleFamily& familyOf(SharedRule& rule);
    static void joinTheFamiliesOf(SharedRule& one, SharedRule& other);
    void takeOverTheRulesOf(RuleFamily& smaller);

    [[nodiscard]] bool isOutOfReach() const { return countOfRulesHeld == 0; }
    [[nodiscard]] bool manyRulesWereLetGo() const { return 2 * countOfRulesLetGo > rules.size(); }
    void forgetTheRulesThatAreNoLongerReached() noexcept;
    void markTheRulesThatAreReached() noexcept;

    std::vector<std::unique_ptr<SharedRule>> rules;
    std::size_t countOfRulesHeld = 0;
    // Since the rules that are no longer reached were last looked for.
    std::size_t countOfRulesLetGo = 0;
};

}
