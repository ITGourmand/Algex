#pragma once

#include "Algex/CharacterSet.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/LinearConstraintSolver.hpp"

#include <cstddef>
#include <string_view>
#include <vector>

namespace Algex {

// A rule that was called while a word was read: the characters that it read, and what its variables counted.
struct RuleInAWord {
    RuleIndex rule = 0;
    std::size_t begin = 0;
    std::size_t end = 0;
    // One entry for each variable of the rule: a number when it is known, every value that it may have otherwise.
    ValuationBox values;
};

// One way to read a word: each rule comes right before the ones that it called, which lie one level deeper.
struct RuleOfTheWay {
    RuleInAWord read;
    std::size_t depth = 0;
};

// A condition that kept a reading from going on: the one of a rule that was read to its end, or of a rule that is still
// being read, once no value that its variables may still take satisfies it.
struct FailedCondition {
    RuleInAWord read;
    bool isAtTheEndOfTheRule = false;
};

// What could have come where the word had to stop, in a rule that was being read: a character of one of these sets, or the
// end of the word.
struct WhatWasExpected {
    RuleInAWord read;
    std::vector<CharacterSet> characters;
    bool orTheEndOfTheWord = false;
};

// Why a word belongs to the language of a rule, or why it does not. The rules that the translation to the kernel made are
// left out: what they call is shown as called by the rule that was written.
struct Explanation {
    bool isAccepted = false;
    // The word takes too many readings for the rest to be known, but for the place where it stops.
    bool isCutShort = false;

    // The rules that read no character are left out, but for the first one. Only the beginning of a long way is kept.
    std::vector<RuleOfTheWay> way;
    std::size_t ruleCountOfTheWay = 0;

    // Where no reading could go on: the character that stands there, or the end of the word, was not possible.
    std::size_t stopsAt = 0;
    // Those without which the word could have been read further. In both lists the rule that began last comes first.
    std::vector<FailedCondition> failedConditions;
    std::vector<WhatWasExpected> expected;
};

struct LimitsOfAnExplanation {
    // Of the way that a word was read.
    std::size_t mostRules = 100;
    // Each reading of the word is kept, and none is joined with another one: ten million of them take some seconds.
    std::size_t mostReadings = 10'000'000;
    // The end of a rule sends on the readings that wait for it. Where a word can be read in many ways, they are sent on again
    // and again to places that were reached before.
    std::size_t mostReadingsSentOn = 200'000'000;
    std::size_t mostBytes = 1'000'000'000;
};

// The pattern must be well-formed. When the word takes too many readings, the answer comes from the reader, and the
// explanation is cut short. Throws what isAWord throws.
[[nodiscard]] Explanation explanationOf(std::u32string_view word, const KernelPattern& pattern, RuleIndex rule, LimitsOfAnExplanation limits = {});

}
