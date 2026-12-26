#include "Algex/WordReader.hpp"

#include "Algex/CountingSteps.hpp"
#include "Algex/Overloaded.hpp"
#include "Algex/Utf8.hpp"

#include <algorithm>
#include <format>
#include <functional>
#include <iterator>
#include <limits>
#include <optional>
#include <ranges>
#include <utility>
#include <variant>

namespace Algex {

namespace {

constexpr Integer fewStepsOfTheSolver = 10'000;

bool countNothing(std::span<const AllowedValues> counts)
{
    return std::ranges::all_of(counts, &AllowedValues::isEveryValue);
}

}

WordReader::WordReader(const ReadingSteps& stepsOfThePattern, std::size_t mostBytesOfTheReadings)
    : steps(stepsOfThePattern)
    , mostBytes(mostBytesOfTheReadings)
    , conditions(stepsOfThePattern.pattern)
    , quickConditions(stepsOfThePattern.pattern, fewStepsOfTheSolver)
    , placeSets(stepsOfThePattern)
    , calls(stepsOfThePattern)
    , lastCallOf(stepsOfThePattern.calledRules.size())
    , lastNewStartOf(stepsOfThePattern.calledRules.size())
    , noCount(std::ranges::max(stepsOfThePattern.calledRules, {}, &CalledRule::countCount).countCount)
    , countsFollowed(noCount.size())
    , countsChanged(noCount.size())
{
    beginAWord();
}

// ─── Words ───────────────────────────────────────────────────────────────────

bool WordReader::accepts(std::string_view utf8Word)
{
    return acceptsWhatIsDecodedFrom(utf8Word, [](std::string_view word, std::size_t byte) { return decodeUtf8CharacterAt(word, byte); });
}

bool WordReader::accepts(std::u32string_view word)
{
    return acceptsWhatIsDecodedFrom(word, [](std::u32string_view characters, std::size_t index) { return std::optional(DecodedCharacter{characters[index], 1}); });
}

template <typename Word, typename Decode>
bool WordReader::acceptsWhatIsDecodedFrom(Word word, const Decode& decodeCharacterAt)
{
    beginAWord();
    for (std::size_t next = 0; next < word.size();) {
        if (onlyOneCallHasReadings()) {
            next = goOnWhileThereIsOneWay(word, next, decodeCharacterAt);
        } else if (onlyBlocksHaveReadings()) {
            next = goOnWhileEachBlockOnlyTakesATurn(word, next, decodeCharacterAt);
        } else if (onlyOneReadingCounts()) {
            next = goOnWhileTheCountsStay(word, next, decodeCharacterAt);
        }
        if (next == word.size()) {
            break;
        }
        const std::optional<DecodedCharacter> decoded = decodeCharacterAt(word, next);
        if (!decoded || !read(decoded->character)) {
            return false;
        }
        next += decoded->byteCount;
    }
    return isAWord();
}

// Most characters of most words find the readings in one call, and leave them one way on. Tells where something else is to
// be done.
template <typename Word, typename Decode>
std::size_t WordReader::goOnWhileThereIsOneWay(Word word, std::size_t next, const Decode& decodeCharacterAt)
{
    PlacesInACall standing = placesHere.front();
    AfterTheCall afterTheCall = whatIsAfter(standing.call);
    while (next < word.size()) {
        const std::optional<DecodedCharacter> decoded = decodeCharacterAt(word, next);
        if (!decoded) {
            break;
        }
        const PlaceSets::OnlyWay way = placeSets.onlyWayFrom(standing.places, steps.characterClasses.classOf(decoded->character), afterTheCall);
        if (way.kind == PlaceSets::WayOn::ToTheEndOfTheCall && endsForOneReading(standing.call)) {
            // The character is still to be read.
            standing = placesAfterTheEndOf(standing.call);
            afterTheCall = whatIsAfter(standing.call);
            continue;
        }
        if (way.kind == PlaceSets::WayOn::ToOtherPlaces) {
            standing.places = way.to;
        } else if (way.kind == PlaceSets::WayOn::ToPlacesOfANewCall) {
            standing = placesAfterTheCallsOf(way, standing.call);
            afterTheCall = AfterTheCall::WhatFollowsTheRule;
        } else {
            break;
        }
        next += decoded->byteCount;
        ++position;
    }
    placesHere.front() = standing;
    return next;
}

// The same inside of blocks: the character is one of theirs, and what comes after them cannot begin with it.
template <typename Word, typename Decode>
std::size_t WordReader::goOnWhileEachBlockOnlyTakesATurn(Word word, std::size_t next, const Decode& decodeCharacterAt)
{
    const auto onlyTakesATurn = [&](const StandingBlock& standing, char32_t nextCharacter) {
        const ReadBlock& step = *standing.step;
        return position < calls[standing.call].blocks[step.block].lastTurnEndsAt && steps.characterTests[step.test].isPassedBy(nextCharacter)
            && !steps.mayCome(nextCharacter, step.whatMayComeNext, mayEndBefore(nextCharacter, standing.call));
    };
    while (next < word.size()) {
        const std::optional<DecodedCharacter> decoded = decodeCharacterAt(word, next);
        if (!decoded || !std::ranges::all_of(standingBlocks, [&](const StandingBlock& standing) { return onlyTakesATurn(standing, decoded->character); })) {
            break;
        }
        next += decoded->byteCount;
        ++position;
    }
    for (const StandingBlock& standing : standingBlocks) {
        calls[standing.call].blocks[standing.step->block].standingAt = position;
    }
    return next;
}

// The same for one reading that keeps its counts, as in the words of (\w+,){n}.
template <typename Word, typename Decode>
std::size_t WordReader::goOnWhileTheCountsStay(Word word, std::size_t next, const Decode& decodeCharacterAt)
{
    const Reading reading = readingsHere[0];
    PlaceSetIndex places = placeSets.ofThePlace(reading.place);
    const Position firstPosition = position;
    while (next < word.size() && !placeSets.areTooMany()) {
        const std::optional<DecodedCharacter> decoded = decodeCharacterAt(word, next);
        const PlaceSets::Passage passage = decoded ? placeSets.passageFrom(places, steps.characterClasses.classOf(decoded->character)) : PlaceSets::Passage();
        if (passage.to == PlaceSets::empty || passage.toFollowCount != 0) {
            break;
        }
        places = passage.to;
        next += decoded->byteCount;
        ++position;
    }
    if (position != firstPosition) {
        std::ranges::copy(readingsHere.countsOf(0), countsFollowed.begin());
        readingsHere.clear();
        for (const PlaceIndex place : placeSets.placesOf(places)) {
            readingsHere.add(reading.call, place, std::span(countsFollowed).first(calls.countCountOf(reading.call)));
        }
    }
    return next;
}

bool WordReader::endsForOneReading(CallIndex call) const
{
    const Call& ending = calls[call];
    return ending.endedAt != position && ending.waiting.size() == 1 && countNothing(ending.waiting.front().counts);
}

// No reading of a call waits for one that began after it: once such a call has ended, it is over.
WordReader::PlacesInACall WordReader::placesAfterTheEndOf(CallIndex call)
{
    calls[call].endedAt = position;
    const WaitingReading& waiting = calls[call].waiting.front();
    const PlacesInACall after{waiting.call, placeSets.ofThePlace(waiting.next)};
    if (calls[after.call].begin < calls[call].begin) {
        calls.letGo(call);
    }
    return after;
}

WordReader::PlacesInACall WordReader::placesAfterTheCallsOf(PlaceSets::OnlyWay way, CallIndex call)
{
    for (const CallRule* step : placeSets.callsOf(way)) {
        WaitingReading waiting = readingThatWaitsFor(*step, call, noCountIn(call)).value();
        call = calls.begin(step->calledRule, position);
        calls.wait(call, std::move(waiting));
    }
    refuseTooManyReadings();
    placesHere.front() = {call, way.to};
    if (calls.areWorthLookingThrough()) {
        letGoOfTheCallsThatAreOver();
    }
    return placesHere.front();
}

// What was noted at a position of the last word is never taken for something noted in this one.
void WordReader::beginAWord()
{
    ++position;
    beginningOfTheWord = position;
    placesHere.clear();
    placesAfterTheCharacter.clear();
    readingsHere.clear();
    readingsAfterTheCharacter.clear();
    mostReadingsLeftApart = fewReadings;
    standingBlocks.clear();
    rulesToStartAgain.clear();
    calls.letGoOfAll();
    lastCallOf[0] = {position, calls.begin(0, position)};
    placesHere.push_back({lastCallOf[0].call, placeSets.ofThePlace(steps.calledRules[0].firstPlace)});
}

bool WordReader::read(char32_t nextCharacter)
{
    lookAt(nextCharacter);
    const bool onlyOneCallHasThem = onlyOneCallHasReadings();
    followEveryReading();
    takeATurnInEachBlock();
    joinReadingsWhenTheyAreMany();
    joinThoseThatCountNothingAnyMore();
    leaveOutThoseThatAddNothing();
    if (onlyOneCallHasThem) {
        noteTheWayOnOf(placesHere.front());
    }
    goToTheNextPosition();
    return !placesHere.empty() || !readingsHere.isEmpty() || !standingBlocks.empty();
}

bool WordReader::isAWord()
{
    lookAt(endOfTheWord);
    if (onlyOneCallHasReadings() && placesHere.front().call == 0) {
        const PlaceSets::WayOn way = placeSets.onlyWayFrom(placesHere.front().places, characterClass, AfterTheCall::TheEndOfTheWord).kind;
        if (way != PlaceSets::WayOn::Several) {
            return way == PlaceSets::WayOn::ToTheEndOfTheCall;
        }
    }
    followEveryReading();
    return calls[0].endedAt == position;
}

std::size_t WordReader::byteCapacity() const
{
    const std::size_t bytesOfTheReadings = readingsHere.byteCapacity() + readingsAfterTheCharacter.byteCapacity() + readingsLeft.byteCapacity();
    return calls.mostBytesKept() + bytesOfTheReadings + placeSets.byteCapacity() + conditions.byteCount() + quickConditions.byteCount();
}

void WordReader::lookAt(char32_t nextCharacter)
{
    character = nextCharacter;
    characterClass = steps.characterClasses.classOf(nextCharacter);
}

void WordReader::goToTheNextPosition()
{
    ++position;
    std::swap(placesHere, placesAfterTheCharacter);
    placesAfterTheCharacter.clear();
    std::swap(readingsHere, readingsAfterTheCharacter);
    readingsAfterTheCharacter.clear();
    if (calls.areWorthLookingThrough()) {
        letGoOfTheCallsThatAreOver();
    }
    if (placeSets.areTooMany()) {
        keepOnlyThePlaceSetsInUse();
    }
}

// Whatever these readings did in between, when nothing is left of it but other places of the same call, they will do it
// again each time that they stand there before such a character.
void WordReader::noteTheWayOnOf(PlacesInACall standing)
{
    const Call& call = calls[standing.call];
    const bool onlyTheirCallGoesOn = placesAfterTheCharacter.size() == 1 && placesAfterTheCharacter.front().call == standing.call && readingsAfterTheCharacter.isEmpty() && standingBlocks.empty();
    if (onlyTheirCallGoesOn && call.begin != position && call.endedAt != position) {
        placeSets.noteTheOnlyWay(standing.places, characterClass, whatIsAfter(standing.call), placesAfterTheCharacter.front().places);
    }
}

// This takes longer than to put each reading with the last one of its place: it waits until there are twice as many of them
// as the last time, or as there were since.
void WordReader::joinReadingsWhenTheyAreMany()
{
    if (readingsAfterTheCharacter.size() > mostReadingsLeftApart) {
        readingsAfterTheCharacter.joinThoseOfEachPlace();
        mostReadingsLeftApart = std::numeric_limits<std::size_t>::max();
    }
    mostReadingsLeftApart = std::min(mostReadingsLeftApart, 2 * readingsAfterTheCharacter.size() + fewReadings);
}

// When the readings of one place were put together, their counts may have become any value.
void WordReader::joinThoseThatCountNothingAnyMore()
{
    for (std::size_t index = 0; index < readingsAfterTheCharacter.size(); ++index) {
        if (countNothing(readingsAfterTheCharacter.countsOf(index))) {
            goOnTo(placeSets.ofThePlace(readingsAfterTheCharacter[index].place), readingsAfterTheCharacter[index].call);
        }
    }
}

// It goes on in every way that one with some counts has there.
bool WordReader::isWhereOneThatCountsNothingWent(PlaceIndex place, CallIndex call) const
{
    const Call& goingOn = calls[call];
    return goingOn.hasPlacesAt == position + 1 && std::ranges::binary_search(placeSets.placesOf(placesAfterTheCharacter[goingOn.rankOfItsPlaces].places), place);
}

void WordReader::leaveOutThoseThatAddNothing()
{
    const auto addsNothing = [&](std::size_t index) { return isWhereOneThatCountsNothingWent(readingsAfterTheCharacter[index].place, readingsAfterTheCharacter[index].call); };
    const auto indexes = std::views::iota(std::size_t{0}, readingsAfterTheCharacter.size());
    if (placesAfterTheCharacter.empty() || std::ranges::none_of(indexes, addsNothing)) {
        return;
    }
    readingsLeft.clear();
    for (const std::size_t index : indexes | std::views::filter(std::not_fn(addsNothing))) {
        readingsLeft.add(readingsAfterTheCharacter[index].call, readingsAfterTheCharacter[index].place, readingsAfterTheCharacter.countsOf(index));
    }
    std::swap(readingsAfterTheCharacter, readingsLeft);
}

// A word that goes through so many sets seldom comes back to one of them.
void WordReader::keepOnlyThePlaceSetsInUse()
{
    std::vector<std::vector<PlaceIndex>> placesInUse;
    for (const PlacesInACall& placesInACall : placesHere) {
        const std::span<const PlaceIndex> places = placeSets.placesOf(placesInACall.places);
        placesInUse.emplace_back(places.begin(), places.end());
    }
    placeSets.forgetAll();
    for (std::size_t rank = 0; rank < placesHere.size(); ++rank) {
        placesHere[rank].places = placeSets.ofThePlaces(placesInUse[rank]);
    }
}

void WordReader::refuseTooManyReadings() const
{
    const std::size_t bytesOfThePlaces = (placesHere.size() + placesAfterTheCharacter.size()) * sizeof(PlacesInACall);
    if (calls.byteCount() + readingsHere.byteCount() + readingsAfterTheCharacter.byteCount() + bytesOfThePlaces > mostBytes) {
        throw TooManyReadings(std::format("Algex: there are too many ways to read the first {} characters of this word with this pattern", position - beginningOfTheWord));
    }
}

// ─── Readings ────────────────────────────────────────────────────────────────

// The readings that the others lead to without a character come after them, and are followed in their turn. The calls that
// ask for a new start get it once every other reading is followed.
//
// The readings that count nothing are followed before those that do: the ones that only begin to count then come to each
// place first, and those that count one turn more are put together with them.
void WordReader::followEveryReading()
{
    const std::size_t readingsThatCount = readingsHere.size();
    std::size_t nextOfThoseAdded = readingsThatCount;
    const auto follow = [&](std::size_t reading) {
        followTheStepsOf(reading);
        constexpr std::size_t readingsBetweenTwoLooks = 1000;
        if (reading % readingsBetweenTwoLooks == readingsBetweenTwoLooks - 1) {
            refuseTooManyReadings();
        }
    };
    const auto followThoseAdded = [&] {
        while (nextOfThoseAdded < readingsHere.size()) {
            follow(nextOfThoseAdded++);
        }
    };
    for (std::size_t block = 0; block < standingBlocks.size(); ++block) {
        leaveBlock(standingBlocks[block]);
        refuseTooManyReadings();
    }
    for (const PlacesInACall& placesInACall : placesHere) {
        goThrough(placeSets.passageFrom(placesInACall.places, characterClass), placesInACall.call);
    }
    refuseTooManyReadings();
    followThoseAdded();
    for (std::size_t reading = 0; reading < readingsThatCount; ++reading) {
        follow(reading);
    }
    do {
        followThoseAdded();
        startAgain();
    } while (nextOfThoseAdded < readingsHere.size());
}

void WordReader::standAt(PlaceIndex place, CallIndex call, std::span<const AllowedValues> counts)
{
    if (!countNothing(counts)) {
        readingsHere.add(call, place, counts);
        return;
    }
    Call& standing = calls[call];
    if (standing.lastCameAt == position && standing.placeWhereOneCame == place) {
        return;
    }
    standing.lastCameAt = position;
    standing.placeWhereOneCame = place;
    const PlaceSets::Passage passage = placeSets.passageFrom(placeSets.ofThePlace(place), characterClass);
    const bool isToFollow = passage.toFollowCount > 0;
    if (!isToFollow || readingsHere.add(call, place, counts)) {
        goThrough(passage, call);
    }
}

void WordReader::goThrough(const PlaceSets::Passage& passage, CallIndex call)
{
    if (passage.to != PlaceSets::empty) {
        goOnTo(passage.to, call);
    }
    for (const PlaceIndex place : placeSets.placesToFollow(passage)) {
        readingsHere.add(call, place, noCountIn(call));
    }
}

void WordReader::goOnTo(PlaceSetIndex places, CallIndex call)
{
    Call& goingOn = calls[call];
    if (goingOn.hasPlacesAt != position + 1) {
        goingOn.hasPlacesAt = position + 1;
        goingOn.rankOfItsPlaces = placesAfterTheCharacter.size();
        placesAfterTheCharacter.push_back({call, places});
        return;
    }
    PlaceSetIndex& placesOfTheCall = placesAfterTheCharacter[goingOn.rankOfItsPlaces].places;
    placesOfTheCall = placeSets.ofEither(placesOfTheCall, places);
}

// A reading that counts nothing went on with its set of places: only its other steps are left.
void WordReader::followTheStepsOf(std::size_t readingHere)
{
    // The readings move while others are added to them.
    const Reading reading = readingsHere[readingHere];
    const std::span<const AllowedValues> itsCounts = readingsHere.countsOf(readingHere);
    std::ranges::copy(itsCounts, countsFollowed.begin());
    const std::span<const AllowedValues> counts = std::span(countsFollowed).first(itsCounts.size());
    const bool wentOn = countNothing(counts);
    for (const Step& step : steps.stepsFrom(reading.place)) {
        if (wentOn && (std::holds_alternative<ReadCharacter>(step) || std::holds_alternative<GoOn>(step))) {
            continue;
        }
        followStep(step, reading.call, counts);
    }
}

std::span<AllowedValues> WordReader::copyOf(std::span<const AllowedValues> counts)
{
    std::ranges::copy(counts, countsChanged.begin());
    return std::span(countsChanged).first(counts.size());
}

void WordReader::followStep(const Step& step, CallIndex call, std::span<const AllowedValues> counts)
{
    std::visit(
        Overloaded{
            [&](const ReadCharacter& readCharacter) {
                if (steps.characterTests[readCharacter.test].isPassedBy(character)) {
                    readingsAfterTheCharacter.addToTheLastOneOfItsPlace(call, readCharacter.next, counts);
                }
            },
            [&](const CallRule& callOfRule) { callRule(callOfRule, call, counts); },
            [&](const EndCall& end) { endCall(end, call, counts); },
            [&](const CheckCondition& check) { checkCondition(check, call, counts); },
            [&](const ReadBlock& readBlock) { enterBlock(readBlock, call, counts); },
            [&](const auto& stepThatCounts) { count(stepThatCounts, call, counts); },
        },
        step);
}

template <typename StepThatCounts>
void WordReader::count(const StepThatCounts& step, CallIndex call, std::span<const AllowedValues> counts)
{
    if constexpr (requires { step.whatMayComeNext; }) {
        if (!mayComeNow(step.whatMayComeNext, call)) {
            return;
        }
    }
    const std::span<AllowedValues> countsAfter = copyOf(counts);
    if (take(step, countsAfter)) {
        standAt(step.next, call, countsAfter);
    }
}

// ─── Calls ───────────────────────────────────────────────────────────────────

CallIndex WordReader::callHere(std::uint32_t calledRule)
{
    CallAtAPosition& lastCall = lastCallOf[calledRule];
    if (lastCall.position != position) {
        lastCall = {position, calls.begin(calledRule, position)};
        standAtTheBeginningOf(calledRule, lastCall.call);
        // It serves the call that asked for a new start here.
        if (lastNewStartOf[calledRule].position == position) {
            calls.wait(lastCall.call, lastNewStartOf[calledRule].waiting);
        }
    }
    return lastCall.call;
}

void WordReader::callRule(const CallRule& step, CallIndex call, std::span<const AllowedValues> counts)
{
    const WhatMayCome& beginning = steps.calledRules[step.calledRule].beginning;
    if (!beginning.mayBeTheEndOfTheCall && !beginning.characters.isPassedBy(character)) {
        return;
    }
    std::optional<WaitingReading> waiting = readingThatWaitsFor(step, call, counts);
    if (!waiting) {
        return;
    }
    if (step.isTheLastStep && calls[call].calledRule == step.calledRule) {
        askForANewStart(call, std::move(*waiting));
    } else {
        waitForACallHere(step.calledRule, std::move(*waiting));
    }
}

void WordReader::waitForACallHere(std::uint32_t calledRule, WaitingReading waiting)
{
    const CallIndex called = callHere(calledRule);
    if (!calls[called].waiting.empty() && calls[called].waiting.back() == waiting) {
        return;
    }
    if (calls[called].endedAt == position) {
        standAt(waiting.nextAfterTheEmptyWord, waiting.call, waiting.counts);
    }
    calls.wait(called, std::move(waiting));
}

// The call has only its own rule left to read. It reads it by itself, unless the rule is called here anyway or another call
// asks for the same: a call of the rule from here then does it for all of them. Two calls that the same reading waits for
// are worth one.
void WordReader::askForANewStart(CallIndex call, WaitingReading waiting)
{
    const std::uint32_t calledRule = calls[call].calledRule;
    NewStart& newStart = lastNewStartOf[calledRule];
    const bool someCallAskedForIt = newStart.position == position;
    if (calls[call].begin == position || (someCallAskedForIt && (newStart.call == call || newStart.waiting == waiting))) {
        return;
    }
    if (someCallAskedForIt || lastCallOf[calledRule].position == position) {
        waitForACallHere(calledRule, std::move(waiting));
        return;
    }
    newStart = {position, call, std::move(waiting)};
    rulesToStartAgain.push_back(calledRule);
}

// Every reading here is followed: the calls that they ask for are known.
void WordReader::startAgain()
{
    for (const std::uint32_t calledRule : rulesToStartAgain) {
        if (lastCallOf[calledRule].position != position) {
            standAtTheBeginningOf(calledRule, lastNewStartOf[calledRule].call);
        }
    }
    rulesToStartAgain.clear();
}

void WordReader::standAtTheBeginningOf(std::uint32_t calledRule, CallIndex call)
{
    standAt(steps.calledRules[calledRule].firstPlace, call, noCountIn(call));
}

// The one that calls or, when its own call has nothing left to do but to end, the only one that waits for this end.
// Without that, the end of a list that ends with a list would go through every list that it ends. Nothing when the
// condition of the call that ends does not hold. The end of the word waits for the first call.
std::optional<WaitingReading> WordReader::readingThatWaitsFor(const CallRule& step, CallIndex call, std::span<const AllowedValues> counts)
{
    const Call& caller = calls[call];
    if (step.isTheLastStep && !conditionHolds(steps.calledRules[caller.calledRule].rule, 0, counts)) {
        return std::nullopt;
    }
    const bool oneReadingWaitsForTheCaller = call != 0 && caller.begin < position && caller.waiting.size() == 1;
    if (!step.isTheLastStep || !oneReadingWaitsForTheCaller) {
        return WaitingReading{call, step.next, step.nextAfterTheEmptyWord, std::vector<AllowedValues>(counts.begin(), counts.end())};
    }
    const WaitingReading& waiting = caller.waiting.front();
    return WaitingReading{waiting.call, waiting.next, waiting.next, waiting.counts};
}

void WordReader::endCall(const EndCall& step, CallIndex call, std::span<const AllowedValues> counts)
{
    if (!mayEndBefore(character, call)) {
        return;
    }
    Call& ended = calls[call];
    if (ended.endedAt == position || !conditionHolds(step.rule, 0, counts)) {
        return;
    }
    ended.endedAt = position;
    for (const WaitingReading& waiting : ended.waiting) {
        standAt(ended.begin == position ? waiting.nextAfterTheEmptyWord : waiting.next, waiting.call, waiting.counts);
    }
}

// At the first position of the first call, some reading may still come that waits for it.
bool WordReader::mayEndBefore(char32_t nextCharacter, CallIndex call) const
{
    const bool endsWithTheWord = whatIsAfter(call) == AfterTheCall::TheEndOfTheWord && calls[call].begin != position;
    return endsWithTheWord ? nextCharacter == endOfTheWord : steps.mayFollow(nextCharacter, ruleCalledBy(call));
}

void WordReader::letGoOfTheCallsThatAreOver()
{
    std::vector<CallIndex> callsWhereAReadingStands{0};
    std::ranges::transform(placesHere, std::back_inserter(callsWhereAReadingStands), &PlacesInACall::call);
    for (std::size_t index = 0; index < readingsHere.size(); ++index) {
        callsWhereAReadingStands.push_back(readingsHere[index].call);
    }
    std::ranges::transform(standingBlocks, std::back_inserter(callsWhereAReadingStands), &StandingBlock::call);
    calls.letGoOfThoseThatAreOver(std::move(callsWhereAReadingStands));
}

void WordReader::checkCondition(const CheckCondition& step, CallIndex call, std::span<const AllowedValues> counts)
{
    if (!mayComeNow(step.whatMayComeNext, call) || !conditionHolds(step.rule, step.firstCount, counts)) {
        return;
    }
    const std::span<AllowedValues> countsAfter = copyOf(counts);
    std::ranges::fill(countsAfter.subspan(step.firstCount, steps.countsOfRule[step.rule].countCount), AllowedValues());
    standAt(step.next, call, countsAfter);
}

bool WordReader::conditionHolds(RuleIndex rule, CountIndex firstCount, std::span<const AllowedValues> counts)
{
    const CountsOfRule& counted = steps.countsOfRule[rule];
    if (!counted.conditionIsToBeChecked() || (counted.conditionIsKnownToHoldForSomeValues && countNothing(counts.subspan(firstCount, counted.countCount)))) {
        return true;
    }
    ValuationBox valuations = valuationsIn(steps, rule, counts.subspan(firstCount));
    return conditionHoldsForSomeCountsIn(valuations, rule);
}

// Readings were put together because one of their counts took values that follow each other. When this makes a question
// that takes the solver many steps, each value is asked about as if the readings had stayed apart.
bool WordReader::conditionHoldsForSomeCountsIn(ValuationBox& valuations, RuleIndex rule)
{
    const auto isARangeWithAnEnd = [&](VariableIndex variable) { return !valuations[variable].isExact() && valuations[variable].most != AllowedValues::withoutLimit; };
    const std::vector<VariableIndex>& variables = conditions.variablesInTheConditionOf(rule);
    const auto variable = std::ranges::find_if(variables, isARangeWithAnEnd);
    if (variable == variables.end()) {
        return conditions.conditionHoldsSomewhereIn(valuations, rule);
    }
    if (const std::optional<bool> answer = quickConditions.answerWithinReach(valuations, rule)) {
        return *answer;
    }
    const AllowedValues range = valuations[*variable];
    bool holds = false;
    for (Integer value = range.least; value <= range.most && !holds; ++value) {
        valuations[*variable] = AllowedValues::exactly(value);
        holds = conditionHoldsForSomeCountsIn(valuations, rule);
    }
    valuations[*variable] = range;
    return holds;
}

// ─── Blocks ──────────────────────────────────────────────────────────────────

void WordReader::enterBlock(const ReadBlock& step, CallIndex call, std::span<const AllowedValues> counts)
{
    if (mayComeNow(step.whatMayComeNext, call)) {
        leaveBlockAfter(0, step, call, counts);
    }
    const Integer mostTurns = std::min(step.mostTurns, counts[step.count].most);
    if (mostTurns == 0 || !steps.characterTests[step.test].isPassedBy(character)) {
        return;
    }
    ReadingsInABlock& block = calls[call].blocks[step.block];
    if (block.standingAt != position) {
        block.standingAt = position;
        block.lastTurnEndsAt = position;
        standingBlocks.push_back({call, &step});
    }
    const bool hasNoLimit = static_cast<Position>(mostTurns) >= std::numeric_limits<Position>::max() - position;
    block.lastTurnEndsAt = std::max(block.lastTurnEndsAt, hasNoLimit ? std::numeric_limits<Position>::max() : position + static_cast<Position>(mostTurns));
    calls.enterBlock(block, position, counts);
}

void WordReader::leaveBlock(const StandingBlock& block)
{
    if (!mayComeNow(block.step->whatMayComeNext, block.call)) {
        return;
    }
    const ReadingsInABlock& readings = calls[block.call].blocks[block.step->block];
    const std::size_t countCount = calls.countCountOf(block.call);
    for (std::size_t reading = 0; reading < readings.beginnings.size(); ++reading) {
        const Integer turns = static_cast<Integer>(position - readings.beginnings[reading]);
        leaveBlockAfter(turns, *block.step, block.call, std::span(readings.counts).subspan(reading * countCount, countCount));
    }
}

void WordReader::leaveBlockAfter(Integer turns, const ReadBlock& step, CallIndex call, std::span<const AllowedValues> counts)
{
    const AllowedValues allowed = counts[step.count];
    if (turns < allowed.least || turns > allowed.most || turns > step.mostTurns) {
        return;
    }
    const std::span<AllowedValues> countsAfter = copyOf(counts);
    countsAfter[step.count] = AllowedValues::exactly(turns);
    standAt(step.next, call, countsAfter);
}

void WordReader::takeATurnInEachBlock()
{
    std::erase_if(standingBlocks, [&](const StandingBlock& standing) {
        ReadingsInABlock& block = calls[standing.call].blocks[standing.step->block];
        const bool goesOn = position < block.lastTurnEndsAt && steps.characterTests[standing.step->test].isPassedBy(character);
        if (goesOn) {
            block.standingAt = position + 1;
        } else {
            calls.emptyBlock(block);
        }
        return !goesOn;
    });
}

}
