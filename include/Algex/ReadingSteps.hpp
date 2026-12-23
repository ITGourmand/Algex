#pragma once

#include "Algex/CharacterSet.hpp"
#include "Algex/Integer.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/ReadingPlan.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <variant>
#include <vector>

// The rules of a pattern, written for a reader that goes through a word once, from left to right (docs/reader.md). A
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
};

struct GoOn {
    PlaceIndex next = 0;
};

// The reading waits until the rule is read, and goes on from one of two places.
struct CallRule {
    std::uint32_t calledRule = 0;
    PlaceIndex next = 0;
    PlaceIndex nextAfterTheEmptyWord = 0;
    // Nothing is left to do then but to end the call in which the reading is.
    bool isTheLastStep = false;
    // Known when the steps are written for an explanation.
    std::uint32_t whatMayComeNext = 0;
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
};

// The other repetitions whose turns are counted go through these five steps. `turns` counts the turns that were taken,
// `count` keeps the value of the variable.
struct BeginTurns {
    CountIndex turns = 0;
    AllowedValues noTurn;
    PlaceIndex next = 0;
};

struct TakeOneTurnMore {
    CountIndex turns = 0;
    CountIndex count = 0;
    Integer mostTurns = AllowedValues::withoutLimit;
    PlaceIndex next = 0;
};

struct EndTurn {
    CountIndex turns = 0;
    std::optional<Integer> worthCounting;
    PlaceIndex next = 0;
};

// A turn that took no character changes no word. It shows that there may be any number of turns beyond those counted.
struct EndTurnWithoutCharacter {
    CountIndex turns = 0;
    PlaceIndex next = 0;
};

struct LeaveTurns {
    CountIndex turns = 0;
    CountIndex count = 0;
    PlaceIndex next = 0;
};

// The value of a variable, known from the place itself.
struct SetCount {
    CountIndex count = 0;
    AllowedValues value;
    PlaceIndex next = 0;
};

// Nothing is counted any more in this call of the rule: its condition has to hold, and its counts, from this one on, are
// forgotten.
struct CheckCondition {
    RuleIndex rule = 0;
    CountIndex firstCount = 0;
    PlaceIndex next = 0;
    std::uint32_t whatMayComeNext = 0;
};

// The end of a rule that is called: its condition has to hold, and the readings that wait for it go on.
struct EndCall {
    RuleIndex rule = 0;
};

using Step = std::variant<ReadCharacter, GoOn, CallRule, ReadBlock, BeginTurns, TakeOneTurnMore, EndTurn, EndTurnWithoutCharacter, LeaveTurns, SetCount, CheckCondition, EndCall>;

// ─── The steps of a pattern ──────────────────────────────────────────────────

struct CalledRule {
    RuleIndex rule = 0;
    PlaceIndex firstPlace = 0;
    // Its own counts and those of the rules that are written in it.
    CountIndex countCount = 0;
    std::uint32_t blockCount = 0;
    WhatMayCome beginning;
};

struct ReadingSteps {
    // The rules that the steps read: those of the pattern, once their neighbouring blocks are joined (JoinedBlocks).
    KernelPattern pattern;
    std::vector<Step> steps;
    // Where the steps of each place begin, and one more: where those of the last place end.
    std::vector<std::uint32_t> firstStepOfPlace;
    std::vector<CharacterTest> characterTests;
    std::vector<WhatMayCome> whatMayCome;
    std::vector<CountsOfRule> countsOfRule;
    // The start rule is the first one.
    std::vector<CalledRule> calledRules;

    [[nodiscard]] std::span<const Step> stepsFrom(PlaceIndex place) const
    {
        return std::span(steps).subspan(firstStepOfPlace[place], firstStepOfPlace[place + 1] - firstStepOfPlace[place]);
    }
};

// The pattern must be well-formed. The number of steps is proportional to the size of the pattern, times a thousand at
// the very most for a small one.
[[nodiscard]] ReadingSteps readingStepsOf(const KernelPattern& pattern, RuleIndex startRule, ReadingPurpose purpose = ReadingPurpose::Answer);

}
