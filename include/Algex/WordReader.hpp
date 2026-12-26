#pragma once

#include "Algex/Calls.hpp"
#include "Algex/CharacterClasses.hpp"
#include "Algex/ConditionAnswers.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/PlaceSets.hpp"
#include "Algex/ReadingSteps.hpp"
#include "Algex/Readings.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

namespace Algex {

class TooManyReadings : public std::length_error {
public:
    using std::length_error::length_error;
};

// Reads words character by character, following every way to read one at once, and tells whether each one belongs to the
// language of the rule that the steps were written for (docs/engine.md). What it learns about the steps while it reads a
// word serves for the next ones. Throws TooManyReadings, and what conditionHasSolution throws.
class WordReader {
public:
    // The limit is for the readings that are kept at one time.
    explicit WordReader(const ReadingSteps& stepsOfThePattern, std::size_t mostBytesOfTheReadings = 1'000'000'000);

    [[nodiscard]] bool accepts(std::string_view utf8Word);
    [[nodiscard]] bool accepts(std::u32string_view word);

    // The same, for whoever gives the characters one by one.
    void beginAWord();
    // Whether some reading goes on with this character. When none does, no word begins with what was read.
    bool read(char32_t nextCharacter);
    // Whether the characters that were read are a word. It is asked once, after the last one.
    [[nodiscard]] bool isAWord();

    // The room that it took for the words read so far, and that it keeps for the next ones.
    [[nodiscard]] std::size_t byteCapacity() const;

private:
    static constexpr std::size_t fewReadings = 8;

    // The readings of one call that count nothing.
    struct PlacesInACall {
        CallIndex call = 0;
        PlaceSetIndex places = PlaceSets::empty;
    };

    struct CallAtAPosition {
        Position position = noPosition;
        CallIndex call = 0;
    };

    // Asked for by a call that has only its own rule left to read, as a list that ends with a list.
    struct NewStart {
        Position position = noPosition;
        CallIndex call = 0;
        // For the end of this call.
        WaitingReading waiting;
    };

    struct StandingBlock {
        CallIndex call = 0;
        const ReadBlock* step = nullptr;
    };

    template <typename Word, typename Decode>
    bool acceptsWhatIsDecodedFrom(Word word, const Decode& decodeCharacterAt);
    template <typename Word, typename Decode>
    std::size_t goOnWhileThereIsOneWay(Word word, std::size_t next, const Decode& decodeCharacterAt);
    [[nodiscard]] bool onlyOneCallHasReadings() const { return placesHere.size() == 1 && readingsHere.isEmpty() && standingBlocks.empty(); }
    [[nodiscard]] bool endsForOneReading(CallIndex call) const;
    [[nodiscard]] PlacesInACall placesAfterTheEndOf(CallIndex call);
    [[nodiscard]] PlacesInACall placesAfterTheCallsOf(PlaceSets::OnlyWay way, CallIndex call);
    template <typename Word, typename Decode>
    std::size_t goOnWhileEachBlockOnlyTakesATurn(Word word, std::size_t next, const Decode& decodeCharacterAt);
    [[nodiscard]] bool onlyBlocksHaveReadings() const { return placesHere.empty() && readingsHere.isEmpty() && !standingBlocks.empty(); }
    template <typename Word, typename Decode>
    std::size_t goOnWhileTheCountsStay(Word word, std::size_t next, const Decode& decodeCharacterAt);
    [[nodiscard]] bool onlyOneReadingCounts() const { return placesHere.empty() && readingsHere.size() == 1 && standingBlocks.empty(); }

    void lookAt(char32_t nextCharacter);
    void followEveryReading();
    void joinReadingsWhenTheyAreMany();
    void joinThoseThatCountNothingAnyMore();
    [[nodiscard]] bool isWhereOneThatCountsNothingWent(PlaceIndex place, CallIndex call) const;
    void leaveOutThoseThatAddNothing();
    void noteTheWayOnOf(PlacesInACall standing);
    void goToTheNextPosition();
    void refuseTooManyReadings() const;
    void keepOnlyThePlaceSetsInUse();

    void standAt(PlaceIndex place, CallIndex call, std::span<const AllowedValues> counts);
    void goThrough(const PlaceSets::Passage& passage, CallIndex call);
    void goOnTo(PlaceSetIndex places, CallIndex call);
    void followTheStepsOf(std::size_t readingHere);
    void followStep(const Step& step, CallIndex call, std::span<const AllowedValues> counts);
    template <typename StepThatCounts>
    void count(const StepThatCounts& step, CallIndex call, std::span<const AllowedValues> counts);
    [[nodiscard]] std::span<const AllowedValues> noCountIn(CallIndex call) const { return std::span(noCount).first(calls.countCountOf(call)); }
    // They may be changed, and last until others are asked for.
    [[nodiscard]] std::span<AllowedValues> copyOf(std::span<const AllowedValues> counts);

    [[nodiscard]] std::uint32_t ruleCalledBy(CallIndex call) const { return calls[call].calledRule; }
    [[nodiscard]] CallIndex callHere(std::uint32_t calledRule);
    void callRule(const CallRule& step, CallIndex call, std::span<const AllowedValues> counts);
    void waitForACallHere(std::uint32_t calledRule, WaitingReading waiting);
    void askForANewStart(CallIndex call, WaitingReading waiting);
    void startAgain();
    void standAtTheBeginningOf(std::uint32_t calledRule, CallIndex call);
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

    [[nodiscard]] bool mayComeNow(std::uint32_t whatMayCome, CallIndex call) const { return steps.mayCome(character, whatMayCome, mayEndBefore(character, call)); }
    [[nodiscard]] bool mayEndBefore(char32_t nextCharacter, CallIndex call) const;
    [[nodiscard]] AfterTheCall whatIsAfter(CallIndex call) const { return call == 0 && calls[0].waiting.empty() ? AfterTheCall::TheEndOfTheWord : AfterTheCall::WhatFollowsTheRule; }

    const ReadingSteps& steps;
    std::size_t mostBytes = 0;
    ConditionAnswers conditions;
    // For questions that have another way to an answer.
    ConditionAnswers quickConditions;
    PlaceSets placeSets;

    Position beginningOfTheWord = 0;
    Position position = 0;
    // The one that stands after the position.
    char32_t character = endOfTheWord;
    CharacterClass characterClass = 0;

    // Those of one position of the word: each call has one set of places at most.
    std::vector<PlacesInACall> placesHere;
    std::vector<PlacesInACall> placesAfterTheCharacter;
    // The readings that count something and, among the others, those that may do something else than to read the character.
    Readings readingsHere;
    Readings readingsAfterTheCharacter;
    Readings readingsLeft;
    std::size_t mostReadingsLeftApart = fewReadings;
    std::vector<StandingBlock> standingBlocks;

    // The first one is the call of the start rule. It is never over.
    Calls calls;
    // For each rule that is called, its last call, and the last one that asked for a new start.
    std::vector<CallAtAPosition> lastCallOf;
    std::vector<NewStart> lastNewStartOf;
    std::vector<std::uint32_t> rulesToStartAgain;
    // Each one holds as many counts as any call.
    std::vector<AllowedValues> noCount;
    std::vector<AllowedValues> countsFollowed;
    std::vector<AllowedValues> countsChanged;
};

}
