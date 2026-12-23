#include "Algex/WordReader.hpp"

#include "Algex/CountingSteps.hpp"
#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <format>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>
#include <variant>

namespace Algex {

namespace {

constexpr Integer fewStepsOfTheSolver = 10'000;

}

WordReader::WordReader(const ReadingSteps& stepsOfThePattern, MemoryOfAReader memoryToUse)
    : steps(stepsOfThePattern)
    , conditions(stepsOfThePattern.pattern)
    , quickConditions(stepsOfThePattern.pattern, fewStepsOfTheSolver)
    , memory(memoryToUse)
    , calls(stepsOfThePattern)
    , lastCallOf(stepsOfThePattern.calledRules.size())
{
    static_cast<void>(callHere(0));
}

bool WordReader::read(char32_t nextCharacter)
{
    character = nextCharacter;
    if (setHere != PlaceSets::none) {
        const PlaceSetIndex setAfterTheCharacter = placeSets->setAfter(setHere, character);
        if (setAfterTheCharacter != PlaceSets::none) {
            setHere = setAfterTheCharacter;
            ++position;
            return true;
        }
        standAtTheKnownPlaces();
    }
    onlyPlacesChanged = true;
    followEveryReading();
    takeATurnInEachBlock();
    ++position;
    std::swap(readingsHere, readingsAfterTheCharacter);
    readingsAfterTheCharacter.clear();
    positionOfTheReadings = position;
    if (calls.areWorthLookingThrough()) {
        letGoOfTheCallsThatAreOver();
    }
    if (position >= memory.firstPositionRemembered) {
        lookForAKnownSetOfPlaces(setHere);
    }
    return !readingsHere.isEmpty() || !standingBlocks.empty();
}

bool WordReader::isAWord()
{
    character = endOfTheWord;
    if (setHere != PlaceSets::none) {
        standAtTheKnownPlaces();
    }
    followEveryReading();
    return calls[0].endedAt == position;
}

void WordReader::standAtTheKnownPlaces()
{
    if (positionOfTheReadings == position) {
        return;
    }
    readingsHere.clear();
    const std::vector<AllowedValues> noCount(calls.countCountOf(callOfTheSet));
    for (const PlaceIndex place : placeSets->placesOf(setHere)) {
        readingsHere.add(callOfTheSet, place, noCount);
    }
}

void WordReader::lookForAKnownSetOfPlaces(PlaceSetIndex setBeforeTheCharacter)
{
    setHere = PlaceSets::none;
    if (!placeSets) {
        placeSets = std::make_unique<PlaceSets>();
    }
    std::optional<std::vector<PlaceIndex>> places = placeSets->isFull() ? std::nullopt : placesThatTellEveryReading();
    if (!places) {
        return;
    }
    callOfTheSet = readingsHere[0].call;
    setHere = placeSets->indexOf(std::move(*places), mayEndBeforeTheWord(callOfTheSet));
    if (setBeforeTheCharacter != PlaceSets::none && onlyPlacesChanged) {
        placeSets->remember(setBeforeTheCharacter, character, setHere);
    }
}

// Nothing when some reading stands in a block, in another call than the others, or keeps a count.
std::optional<std::vector<PlaceIndex>> WordReader::placesThatTellEveryReading() const
{
    if (!standingBlocks.empty() || readingsHere.isEmpty()) {
        return std::nullopt;
    }
    std::vector<PlaceIndex> places;
    for (std::size_t index = 0; index < readingsHere.size(); ++index) {
        const Reading& reading = readingsHere[index];
        if (reading.call != readingsHere[0].call || !std::ranges::all_of(readingsHere.countsOf(index), &AllowedValues::isEveryValue)) {
            return std::nullopt;
        }
        places.push_back(reading.place);
    }
    std::ranges::sort(places);
    return places;
}

// The readings that the others lead to without a character come after them, and are followed in their turn.
void WordReader::followEveryReading()
{
    for (std::size_t block = 0; block < standingBlocks.size(); ++block) {
        leaveBlock(standingBlocks[block]);
        refuseTooManyReadings();
    }
    refuseTooManyReadings();
    for (std::size_t index = 0; index < readingsHere.size(); ++index) {
        followTheStepsOf(index);
        constexpr std::size_t readingsBetweenTwoLooks = 1000;
        if (index % readingsBetweenTwoLooks == readingsBetweenTwoLooks - 1) {
            refuseTooManyReadings();
        }
    }
}

void WordReader::refuseTooManyReadings() const
{
    if (calls.byteCount() + readingsHere.byteCount() + readingsAfterTheCharacter.byteCount() > memory.mostBytesOfReadings) {
        throw TooManyReadings(std::format("Algex: there are too many ways to read the first {} characters of this word with this pattern", position));
    }
}

void WordReader::followTheStepsOf(std::size_t readingHere)
{
    const Reading reading = readingsHere[readingHere];
    const std::span<const AllowedValues> counts = readingsHere.countsOf(readingHere);
    countsFollowed.assign(counts.begin(), counts.end());
    for (const Step& step : steps.stepsFrom(reading.place)) {
        if (const ReadCharacter* readCharacter = std::get_if<ReadCharacter>(&step)) {
            if (steps.characterTests[readCharacter->test].isPassedBy(character)) {
                readingsAfterTheCharacter.addToTheLastOneOfItsPlace(reading.call, readCharacter->next, countsFollowed);
            }
        } else {
            followStep(step, reading.call, countsFollowed);
        }
    }
}

void WordReader::followStep(const Step& step, CallIndex call, std::span<const AllowedValues> counts)
{
    std::visit(
        Overloaded{
            [](const ReadCharacter&) {},
            [&](const CallRule& callOfRule) { callRule(callOfRule, call, counts); },
            [&](const EndCall& end) { endCall(end, call, counts); },
            [&](const CheckCondition& check) { checkCondition(check, call, counts); },
            [&](const ReadBlock& readBlock) { enterBlock(readBlock, call, counts); },
            [&](const auto& stepThatCounts) {
                countsChanged.assign(counts.begin(), counts.end());
                if (take(stepThatCounts, countsChanged)) {
                    readingsHere.add(call, stepThatCounts.next, countsChanged);
                }
            },
        },
        step);
}

// ─── Calls ───────────────────────────────────────────────────────────────────

CallIndex WordReader::callHere(std::uint32_t calledRule)
{
    CallAtAPosition& lastCall = lastCallOf[calledRule];
    if (lastCall.position != position) {
        lastCall = {position, calls.begin(calledRule, position)};
        const std::vector<AllowedValues> noCount(steps.calledRules[calledRule].countCount);
        readingsHere.add(lastCall.call, steps.calledRules[calledRule].firstPlace, noCount);
    }
    return lastCall.call;
}

void WordReader::callRule(const CallRule& step, CallIndex call, std::span<const AllowedValues> counts)
{
    const WhatMayCome& beginning = steps.calledRules[step.calledRule].beginning;
    if (!beginning.mayBeTheEndOfTheCall && !beginning.characters.isPassedBy(character)) {
        return;
    }
    onlyPlacesChanged = false;
    const std::optional<WaitingReading> waiting = readingThatWaitsFor(step, call, counts);
    if (!waiting) {
        return;
    }
    const CallIndex called = callHere(step.calledRule);
    calls.wait(called, *waiting);
    if (calls[called].endedAt == position) {
        readingsHere.add(waiting->call, waiting->nextAfterTheEmptyWord, waiting->counts);
    }
}

// The one that calls or, when its own call has nothing left to do but to end, the only one that waits for this end.
// Without that, the end of a list that ends with a list would go through every list that it ends. Nothing when the
// condition of the call that ends does not hold. The end of the word waits for the first call.
std::optional<WaitingReading> WordReader::readingThatWaitsFor(const CallRule& step, CallIndex call, std::span<const AllowedValues> counts)
{
    const Call& caller = calls[call];
    const bool oneReadingWaitsForTheCaller = call != 0 && caller.begin < position && caller.waiting.size() == 1;
    if (!step.isTheLastStep || !oneReadingWaitsForTheCaller) {
        return WaitingReading{call, step.next, step.nextAfterTheEmptyWord, std::vector<AllowedValues>(counts.begin(), counts.end())};
    }
    if (!conditionHolds(steps.calledRules[caller.calledRule].rule, 0, counts)) {
        return std::nullopt;
    }
    const WaitingReading& waiting = caller.waiting.front();
    return WaitingReading{waiting.call, waiting.next, waiting.next, waiting.counts};
}

void WordReader::endCall(const EndCall& step, CallIndex call, std::span<const AllowedValues> counts)
{
    if (!endOfTheCallMayComeNow(call)) {
        return;
    }
    onlyPlacesChanged = false;
    Call& ended = calls[call];
    if (ended.endedAt == position || !conditionHolds(step.rule, 0, counts)) {
        return;
    }
    ended.endedAt = position;
    for (const WaitingReading& waiting : ended.waiting) {
        readingsHere.add(waiting.call, ended.begin == position ? waiting.nextAfterTheEmptyWord : waiting.next, waiting.counts);
    }
}

void WordReader::letGoOfTheCallsThatAreOver()
{
    std::vector<CallIndex> callsWhereAReadingStands{0};
    for (std::size_t index = 0; index < readingsHere.size(); ++index) {
        callsWhereAReadingStands.push_back(readingsHere[index].call);
    }
    std::ranges::transform(standingBlocks, std::back_inserter(callsWhereAReadingStands), &StandingBlock::call);
    calls.letGoOfThoseThatAreOver(std::move(callsWhereAReadingStands));
}

void WordReader::checkCondition(const CheckCondition& step, CallIndex call, std::span<const AllowedValues> counts)
{
    if (!mayComeNow(steps.whatMayCome[step.whatMayComeNext], call) || !conditionHolds(step.rule, step.firstCount, counts)) {
        return;
    }
    countsChanged.assign(counts.begin(), counts.end());
    std::ranges::fill(std::span(countsChanged).subspan(step.firstCount, steps.countsOfRule[step.rule].countCount), AllowedValues());
    readingsHere.add(call, step.next, countsChanged);
}

bool WordReader::conditionHolds(RuleIndex rule, CountIndex firstCount, std::span<const AllowedValues> counts)
{
    if (!steps.countsOfRule[rule].conditionIsToBeChecked) {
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
    leaveBlockAfter(0, step, call, counts);
    const Integer mostTurns = std::min(step.mostTurns, counts[step.count].most);
    if (mostTurns == 0 || !steps.characterTests[step.test].isPassedBy(character)) {
        return;
    }
    onlyPlacesChanged = false;
    ReadingsInABlock& block = calls[call].blocks[step.block];
    if (block.standingAt != position) {
        block.standingAt = position;
        block.lastTurnEndsAt = position;
        standingBlocks.push_back({call, &step});
    }
    const bool hasNoLimit = static_cast<std::uint64_t>(mostTurns) >= std::numeric_limits<std::size_t>::max() - position;
    block.lastTurnEndsAt = std::max(block.lastTurnEndsAt, hasNoLimit ? std::numeric_limits<std::size_t>::max() : position + static_cast<std::size_t>(mostTurns));
    calls.enterBlock(block, position, counts);
}

void WordReader::leaveBlock(const StandingBlock& block)
{
    if (!mayComeNow(steps.whatMayCome[block.step->whatMayComeNext], block.call)) {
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
    if (turns < allowed.least || turns > allowed.most || turns > step.mostTurns || !mayComeNow(steps.whatMayCome[step.whatMayComeNext], call)) {
        return;
    }
    countsChanged.assign(counts.begin(), counts.end());
    countsChanged[step.count] = AllowedValues::exactly(turns);
    readingsHere.add(call, step.next, countsChanged);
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

// ─── What may come ───────────────────────────────────────────────────────────

bool WordReader::mayComeNow(const WhatMayCome& whatMayCome, CallIndex call) const
{
    return whatMayCome.characters.isPassedBy(character) || (whatMayCome.mayBeTheEndOfTheCall && endOfTheCallMayComeNow(call));
}

// The end of the first call is of no use before the end of the word, unless some reading waits for it. Which ones do is
// known once its first position is behind.
bool WordReader::endOfTheCallMayComeNow(CallIndex call) const
{
    return mayEndBeforeTheWord(call) || character == endOfTheWord || position == 0;
}

bool isAWord(std::u32string_view word, const ReadingSteps& steps, MemoryOfAReader memory)
{
    WordReader reader(steps, memory);
    return std::ranges::all_of(word, [&](char32_t character) { return reader.read(character); }) && reader.isAWord();
}

}
