#pragma once

#include "Algex/CharacterClasses.hpp"
#include "Algex/CharacterSet.hpp"
#include "Algex/Integer.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/ReadingPlan.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <variant>
#include <vector>

// The rules of a pattern, written for a reader that goes through a word once, from left to right (docs/engine.md). A
// reading of the word stands at a place, and each step from there leads to another place. The reading may be inside a
// call of a rule, and it keeps the counts that a condition or another repetition will ask for.

namespace Algex {

using PlaceIndex = std::uint32_t;

// A set of characters that is quick to ask about the characters of ASCII.
class CharacterTest {
public:
    explicit CharacterTest(CharacterSet characterSet);

    [[nodiscard]] bool isPassedBy(char32_t character) const
    {
        return character < 128 ? (asciiCharacters[character / 64] >> (character % 64) & 1) != 0 : characters.contains(character);
    }
    [[nodiscard]] const CharacterSet& characterSet() const { return characters; }

private:
    std::array<std::uint64_t, 2> asciiCharacters{};
    CharacterSet characters;
};

// What may come at a place, looked at before the steps that cost something: it leaves nothing out.
struct WhatMayCome {
    CharacterTest characters;
    // The end of the rule that is called may come without another character.
    bool mayBeTheEndOfTheCall = false;
};

// ─── The steps ───────────────────────────────────────────────────────────────

struct ReadCharacter {
    std::uint32_t test = 0;
    PlaceIndex next = 0;

    bool operator==(const ReadCharacter&) const = default;
};

struct GoOn {
    PlaceIndex next = 0;

    bool operator==(const GoOn&) const = default;
};

// The reading waits until the rule is read, and goes on from one of two places.
struct CallRule {
    std::uint32_t calledRule = 0;
    PlaceIndex next = 0;
    PlaceIndex nextAfterTheEmptyWord = 0;
    // Nothing is left to do then but to end the call in which the reading is.
    bool isTheLastStep = false;
    // Known when the steps are written for an explanation, and when the rule calls itself.
    std::uint32_t whatMayComeNext = 0;

    bool operator==(const CallRule&) const = default;
};

// A repetition of one character whose turns are all counted, as a{n}. The readings that stand in the same block of the
// same call are kept together (WordReader).
struct ReadBlock {
    std::uint32_t block = 0;
    std::uint32_t test = 0;
    CountIndex count = 0;
    Integer mostTurns = AllowedValues::withoutLimit;
    PlaceIndex next = 0;
    std::uint32_t whatMayComeNext = 0;

    bool operator==(const ReadBlock&) const = default;
};

// A count whose value is known from the place itself: that of a variable, or of the turns of a repetition that begins.
struct SetCount {
    CountIndex count = 0;
    AllowedValues value;
    PlaceIndex next = 0;
    std::uint32_t whatMayComeNext = 0;

    bool operator==(const SetCount&) const = default;
};

// The other repetitions whose turns are counted go through these four steps, once the count of their turns is set. `turns`
// counts the turns that were taken, `count` keeps the value of the variable.
struct TakeOneTurnMore {
    CountIndex turns = 0;
    CountIndex count = 0;
    Integer mostTurns = AllowedValues::withoutLimit;
    PlaceIndex next = 0;

    bool operator==(const TakeOneTurnMore&) const = default;
};

struct EndTurn {
    CountIndex turns = 0;
    std::optional<Integer> worthCounting;
    PlaceIndex next = 0;

    bool operator==(const EndTurn&) const = default;
};

// A turn that took no character changes no word. It shows that there may be any number of turns beyond those counted.
struct EndTurnWithoutCharacter {
    CountIndex turns = 0;
    PlaceIndex next = 0;

    bool operator==(const EndTurnWithoutCharacter&) const = default;
};

struct LeaveTurns {
    CountIndex turns = 0;
    CountIndex count = 0;
    PlaceIndex next = 0;
    std::uint32_t whatMayComeNext = 0;

    bool operator==(const LeaveTurns&) const = default;
};

// Nothing is counted any more in this call of the rule: its condition has to hold, and its counts, from this one on, are
// forgotten.
struct CheckCondition {
    RuleIndex rule = 0;
    CountIndex firstCount = 0;
    PlaceIndex next = 0;
    std::uint32_t whatMayComeNext = 0;

    bool operator==(const CheckCondition&) const = default;
};

// The end of a rule that is called: its condition has to hold, and the readings that wait for it go on.
struct EndCall {
    RuleIndex rule = 0;

    bool operator==(const EndCall&) const = default;
};

using Step = std::variant<ReadCharacter, GoOn, CallRule, ReadBlock, SetCount, TakeOneTurnMore, EndTurn, EndTurnWithoutCharacter, LeaveTurns, CheckCondition, EndCall>;

// ─── The steps of a pattern ──────────────────────────────────────────────────

// What may come once a call of a rule is over, whoever made it: it leaves nothing out.
struct WhatFollows {
    CharacterTest characters = CharacterTest(CharacterSet::everyCharacter());
    bool mayBeTheEndOfTheWord = true;
};

struct CalledRule {
    RuleIndex rule = 0;
    PlaceIndex firstPlace = 0;
    // Its own counts and those of the rules that are written in it.
    CountIndex countCount = 0;
    std::uint32_t blockCount = 0;
    WhatMayCome beginning;
    WhatFollows follows;
};

struct ReadingSteps {
    // The rules that the steps read: those of the pattern, once their neighbouring blocks are joined (JoinedBlocks).
    KernelPattern pattern;
    std::vector<Step> steps;
    // Where the steps of each place begin, and one more: where those of the last place end.
    std::vector<std::uint32_t> firstStepOfPlace;
    // The rule that is called, among those below. The places of two of them are never the same.
    std::vector<std::uint32_t> ruleOfPlace;
    std::vector<CharacterTest> characterTests;
    std::vector<WhatMayCome> whatMayCome;
    std::vector<CountsOfRule> countsOfRule;
    // The start rule is the first one.
    std::vector<CalledRule> calledRules;
    CharacterClasses characterClasses;

    [[nodiscard]] std::size_t placeCount() const { return firstStepOfPlace.size() - 1; }
    [[nodiscard]] std::span<const Step> stepsFrom(PlaceIndex place) const
    {
        return std::span(steps).subspan(firstStepOfPlace[place], firstStepOfPlace[place + 1] - firstStepOfPlace[place]);
    }

    // Whether this character, or the end of the word, may come after a call of the rule.
    [[nodiscard]] bool mayFollow(char32_t character, std::uint32_t calledRule) const
    {
        const WhatFollows& follows = calledRules[calledRule].follows;
        return character == endOfTheWord ? follows.mayBeTheEndOfTheWord : follows.characters.isPassedBy(character);
    }
    // The same at a place of a call, which may end or not before the character.
    [[nodiscard]] bool mayCome(char32_t character, std::uint32_t whatMayComeThere, bool callMayEnd) const
    {
        const WhatMayCome& there = whatMayCome[whatMayComeThere];
        return there.characters.isPassedBy(character) || (there.mayBeTheEndOfTheCall && callMayEnd);
    }
};

// The pattern must be well-formed. The number of steps is proportional to the size of the pattern, times a thousand at
// the very most for a small one.
[[nodiscard]] ReadingSteps readingStepsOf(const KernelPattern& pattern, RuleIndex startRule, ReadingPurpose purpose = ReadingPurpose::Answer);

}
