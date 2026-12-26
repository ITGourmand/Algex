#pragma once

#include "Algex/Integer.hpp"
#include "Algex/Kernel.hpp"

#include <cstddef>
#include <limits>
#include <vector>

namespace Algex {

// Why a rule matches no word. A way through a rule is one choice of branch at each of its alternatives.
enum class EmptinessCause : unsigned char {
    // No values of the variables satisfy the condition of the rule.
    ConditionHasNoSolution,
    // Whatever the values of the variables, every way through the rule goes through something that matches no word.
    EveryWayIsBlocked,
    // The same for the values that satisfy the condition, while other values would leave a way free.
    EveryWayTheConditionAllowsIsBlocked,
};

// A rule whose language is empty.
struct RuleWithoutWord {
    RuleIndex rule = 0;
    EmptinessCause cause = EmptinessCause::ConditionHasNoSolution;
    // For the last two causes, what blocks every way: each way goes through the call of one of these rules, which match
    // no word either and are listed in the order the rule first calls them, or through a character set without
    // character. The rule itself may be among the rules. If all that blocks matched a word, the rule would.
    // An alternative without branch, which no notation writes, counts as a character set without character.
    std::vector<RuleIndex> blockingRules;
    bool isBlockedByAnEmptyCharacterSet = false;
};

// The steps that the solver is allowed for one question about one rule: a hundred times what an ordinary condition
// takes, and a few milliseconds at most.
inline constexpr Integer maximumStepsOfOneEmptinessQuestion = 100'000;

// The rules of a well-formed pattern that match no word, generated rules included, in the order of the rules
// (docs/engine.md, section 7). A rule that is named matches no word. A rule whose question is beyond the solver, by its
// steps, its unknowns or the 64-bit range, is not named, and counts as matching a word for the rules that call it.
// Beside the questions to the solver, the work is proportional to the size of the pattern.
[[nodiscard]] std::vector<RuleWithoutWord> rulesThatMatchNoWord(const KernelPattern& pattern);

// How the words of a pattern can be made. The rules that match a word are ranked, from 0 up, so that each one has a word
// that calls rules of a lower rank only: whoever writes a word by going down the ranks comes to an end.
struct WordRanks {
    static constexpr std::size_t withoutWord = std::numeric_limits<std::size_t>::max();

    // A rule whose question is beyond the solver has a rank, as if it matched a word.
    std::vector<std::size_t> ofRule;
    // An expression has a word, for some values of the variables, as soon as the rules below this rank have one.
    std::vector<std::size_t> ofExpression;
};

// The ranks in a well-formed pattern, found by the same questions.
[[nodiscard]] WordRanks wordRanksOf(const KernelPattern& pattern);

}
