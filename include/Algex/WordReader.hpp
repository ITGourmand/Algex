#pragma once

#include "Algex/Calls.hpp"
#include "Algex/ConditionAnswers.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/PlaceSets.hpp"
#include "Algex/ReadingSteps.hpp"
#include "Algex/Readings.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace Algex {

struct MemoryOfAReader {
    // For the readings that are kept at one time.
    std::size_t mostBytesOfReadings = 1'000'000'000;
    // From this position on, the reader remembers where a character led it. It would not pay for a short word.
    std::size_t firstPositionRemembered = 100;
};

class TooManyReadings : public std::length_error {
public:
    using std::length_error::length_error;
};

// Reads a word character by character, following every way to read it at once, and tells whether it belongs to the
// language of the rule that the steps were written for (docs/reader.md). Throws TooManyReadings, and what
// conditionHasSolution throws.
class WordReader {
public:
    explicit WordReader(const ReadingSteps& stepsOfThePattern, MemoryOfAReader memoryToUse = {});

    // Whether some reading goes on with this character. When none does, no word begins with what was read.
    bool read(char32_t nextCharacter);

    // Whether the characters that were read are a word. It is asked once, after the last one.
    [[nodiscard]] bool isAWord();

private:
    static constexpr char32_t endOfTheWord = std::numeric_limits<char32_t>::max();

    struct CallAtAPosition {
        std::size_t position = noPosition;
        CallIndex call = 0;
    };

    struct StandingBlock {
        CallIndex call = 0;
        const ReadBlock* step = nullptr;
    };

    void followEveryReading();
    void refuseTooManyReadings() const;
    void standAtTheKnownPlaces();
    void lookForAKnownSetOfPlaces(PlaceSetIndex setBeforeTheCharacter);
    [[nodiscard]] std::optional<std::vector<PlaceIndex>> placesThatTellEveryReading() const;
    void followTheStepsOf(std::size_t readingHere);
    void followStep(const Step& step, CallIndex call, std::span<const AllowedValues> counts);

    [[nodiscard]] CallIndex callHere(std::uint32_t calledRule);
    void callRule(const CallRule& step, CallIndex call, std::span<const AllowedValues> counts);
    [[nodiscard]] std::optional<WaitingReading> readingThatWaitsFor(const CallRule& step, CallIndex call, std::span<const AllowedValues> counts);
    void endCall(const EndCall& step, CallIndex call, std::span<const AllowedValues> counts);
    void checkCondition(const CheckCondition& step, CallIndex call, std::span<const AllowedValues> counts);
    void letGoOfTheCallsThatAreOver();
    [[nodiscard]] bool conditionHolds(RuleIndex rule, CountIndex firstCount, std::span<const AllowedValues> counts);
    [[nodiscard]] bool conditionHoldsForSomeCountsIn(ValuationBox& valuations, RuleIndex rule);

    void enterBlock(const ReadBlock& step, CallIndex call, std::span<const AllowedValues> counts);
    void leaveBlock(const StandingBlock& block);
    void leaveBlockAfter(Integer turns, const ReadBlock& step, CallIndex call, std::span<const AllowedValues> counts);
    void takeATurnInEachBlock();

    [[nodiscard]] bool mayComeNow(const WhatMayCome& whatMayCome, CallIndex call) const;
    [[nodiscard]] bool endOfTheCallMayComeNow(CallIndex call) const;
    [[nodiscard]] bool mayEndBeforeTheWord(CallIndex call) const { return call != 0 || !calls[0].waiting.empty(); }

    const ReadingSteps& steps;
    ConditionAnswers conditions;
    // For questions that have another way to an answer.
    ConditionAnswers quickConditions;
    MemoryOfAReader memory;

    std::size_t position = 0;
    // The one that stands after the position.
    char32_t character = endOfTheWord;
    Readings readingsHere;
    Readings readingsAfterTheCharacter;
    // The places of the readings here, when only they tell them apart. The readings themselves may then be those of an
    // earlier position.
    PlaceSetIndex setHere = PlaceSets::none;
    CallIndex callOfTheSet = 0;
    std::size_t positionOfTheReadings = 0;
    // Whether the last character did nothing but lead from some places to others.
    bool onlyPlacesChanged = false;
    std::unique_ptr<PlaceSets> placeSets;
    std::vector<StandingBlock> standingBlocks;
    // The first one is the call of the start rule. It is never over.
    Calls calls;
    // For each rule that is called, its last call.
    std::vector<CallAtAPosition> lastCallOf;
    std::vector<AllowedValues> countsFollowed;
    std::vector<AllowedValues> countsChanged;
};

// Whether the word belongs to the language of the rule that the steps were written for.
[[nodiscard]] bool isAWord(std::u32string_view word, const ReadingSteps& steps, MemoryOfAReader memory = {});

}
