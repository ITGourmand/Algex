#include "Algex/PlaceSets.hpp"

#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <iterator>
#include <set>
#include <utility>
#include <variant>

namespace Algex {

PlaceSets::PlaceSets(const ReadingSteps& stepsOfThePattern)
    : steps(stepsOfThePattern)
    , isReached(stepsOfThePattern.placeCount(), false)
{
    forgetAll();
}

void PlaceSets::forgetAll()
{
    numberOfSet.clear();
    placesOfSet.clear();
    setOfPlace.assign(steps.placeCount(), empty);
    placeCount = 0;
    unions.clear();
    passages.clear();
    placesToFollowOfEach.clear();
    onlyWays.clear();
    callsOfWay.clear();
    // The first one.
    static_cast<void>(ofThePlaces({}));
}

std::size_t PlaceSets::HashOfPlaces::operator()(const std::vector<PlaceIndex>& places) const
{
    std::uint64_t hash = places.size();
    for (const PlaceIndex place : places) {
        hash = (hash ^ place) * 0x9E37'79B9'7F4A'7C15;
        hash ^= hash >> 32;
    }
    return static_cast<std::size_t>(hash);
}

PlaceSetIndex PlaceSets::ofThePlaceForTheFirstTime(PlaceIndex place)
{
    return setOfPlace[place] = ofThePlaces({&place, 1});
}

PlaceSetIndex PlaceSets::ofThePlaces(std::span<const PlaceIndex> places)
{
    // What a set of no place takes, compared with what one place does.
    constexpr std::size_t placesThatASetIsWorth = 20;
    const auto [set, isNew] = numberOfSet.try_emplace(std::vector<PlaceIndex>(places.begin(), places.end()), static_cast<std::uint32_t>(placesOfSet.size()) * fromARankToANumber);
    if (isNew) {
        placesOfSet.push_back(&set->first);
        placeCount += places.size() + placesThatASetIsWorth;
    }
    return set->second;
}

PlaceSetIndex PlaceSets::ofEitherForTheFirstTime(PlaceSetIndex first, PlaceSetIndex second)
{
    std::vector<PlaceIndex> places;
    std::ranges::set_union(placesOf(first), placesOf(second), std::back_inserter(places));
    const PlaceSetIndex either = ofThePlaces(places);
    unions.note(first, second, either);
    return either;
}

PlaceSets::Passage PlaceSets::learnPassage(PlaceSetIndex set, CharacterClass characters)
{
    const char32_t character = steps.characterClasses.firstCharacterOf(characters);
    const bool someCallMayEnd = steps.mayFollow(character, ruleOf(set));
    Passage passage{.firstToFollow = static_cast<std::uint32_t>(placesToFollowOfEach.size())};
    std::vector<PlaceIndex> placesAfter;
    for (const PlaceIndex place : placesReachedByGoingOnFrom(set)) {
        for (const Step& step : steps.stepsFrom(place)) {
            const ReadCharacter* readCharacter = std::get_if<ReadCharacter>(&step);
            if (readCharacter != nullptr && steps.characterTests[readCharacter->test].isPassedBy(character)) {
                placesAfter.push_back(readCharacter->next);
            }
        }
        if (std::ranges::any_of(steps.stepsFrom(place), [&](const Step& step) { return isWorthFollowing(step, character, someCallMayEnd); })) {
            placesToFollowOfEach.push_back(place);
            ++passage.toFollowCount;
        }
    }
    std::ranges::sort(placesAfter);
    const auto repeated = std::ranges::unique(placesAfter);
    placesAfter.erase(repeated.begin(), repeated.end());
    passage.to = ofThePlaces(placesAfter);
    passages.note(set, characters, passage);
    return passage;
}

std::vector<PlaceIndex> PlaceSets::placesReachedByGoingOnFrom(PlaceSetIndex set)
{
    std::vector<PlaceIndex> reached;
    const auto reach = [&](PlaceIndex place) {
        if (!isReached[place]) {
            isReached[place] = true;
            reached.push_back(place);
        }
    };
    std::ranges::for_each(placesOf(set), reach);
    for (std::size_t next = 0; next < reached.size(); ++next) {
        for (const Step& step : steps.stepsFrom(reached[next])) {
            if (const GoOn* goOn = std::get_if<GoOn>(&step)) {
                reach(goOn->next);
            }
        }
    }
    for (const PlaceIndex place : reached) {
        isReached[place] = false;
    }
    return reached;
}

// Whether the step does something else than to go on or to read the character, and may lead to it. A turn that is taken or
// ended tells nothing of what may come after it, and one may be taken wherever the turns may be left.
bool PlaceSets::isWorthFollowing(const Step& step, char32_t character, bool callMayEnd) const
{
    const auto mayComeNext = [&](std::uint32_t whatMayComeNext) { return steps.mayCome(character, whatMayComeNext, callMayEnd); };
    return std::visit(
        Overloaded{
            [](const ReadCharacter&) { return false; },
            [](const GoOn&) { return false; },
            [&](const CallRule& call) {
                const WhatMayCome& beginning = steps.calledRules[call.calledRule].beginning;
                return beginning.mayBeTheEndOfTheCall || beginning.characters.isPassedBy(character);
            },
            [&](const EndCall&) { return callMayEnd; },
            [&](const ReadBlock& readBlock) { return steps.characterTests[readBlock.test].isPassedBy(character) || mayComeNext(readBlock.whatMayComeNext); },
            [&](const CheckCondition& check) { return mayComeNext(check.whatMayComeNext); },
            [&](const SetCount& setCount) { return mayComeNext(setCount.whatMayComeNext); },
            [](const auto&) { return true; },
        },
        step);
}

// ─── The only way on ─────────────────────────────────────────────────────────

// Follows what one call may do before a character, and the calls that it makes.
class PlaceSets::SearchOfTheOnlyWay {
public:
    SearchOfTheOnlyWay(PlaceSets& setsOfPlaces, CharacterClass classOfTheCharacter, std::uint32_t ruleOfTheCall, AfterTheCall afterTheCall)
        : sets(setsOfPlaces)
        , steps(setsOfPlaces.steps)
        , characters(classOfTheCharacter)
        , character(setsOfPlaces.steps.characterClasses.firstCharacterOf(classOfTheCharacter))
        , calledRule(ruleOfTheCall)
        , callMayEnd(afterTheCall == AfterTheCall::TheEndOfTheWord ? character == endOfTheWord : setsOfPlaces.steps.mayFollow(character, ruleOfTheCall))
    {
    }

    OnlyWay find(PlaceSetIndex set)
    {
        goOnFrom(set);
        for (std::size_t next = 0; next < placesToFollow.size(); ++next) {
            for (const Step& step : steps.stepsFrom(placesToFollow[next])) {
                if (sets.isWorthFollowing(step, character, callMayEnd) && !leavesOneWay(step)) {
                    return {};
                }
            }
        }
        const int wayCount = (placesAfter != empty ? 1 : 0) + (mayEnd ? 1 : 0) + (callThatGoesOn != nullptr ? 1 : 0);
        if (wayCount > 1) {
            return {};
        }
        if (callThatGoesOn != nullptr) {
            return wayThroughTheCall();
        }
        if (placesAfter != empty) {
            return {.to = placesAfter, .kind = WayOn::ToOtherPlaces};
        }
        return {.kind = mayEnd ? WayOn::ToTheEndOfTheCall : WayOn::None};
    }

private:
    void goOnFrom(PlaceSetIndex set)
    {
        const Passage passage = sets.passageFrom(set, characters);
        if (passage.to != empty) {
            placesAfter = placesAfter == empty ? passage.to : sets.ofEither(placesAfter, passage.to);
        }
        std::ranges::copy_if(sets.placesToFollow(passage), std::back_inserter(placesToFollow), [&](PlaceIndex place) { return isToFollow.insert(place).second; });
    }

    [[nodiscard]] bool leavesOneWay(const Step& step)
    {
        if (const CallRule* call = std::get_if<CallRule>(&step)) {
            return leavesOneWay(*call);
        }
        if (std::holds_alternative<EndCall>(step)) {
            mayEnd = true;
            return theCallMayEndFreely();
        }
        return false;
    }

    [[nodiscard]] bool leavesOneWay(const CallRule& call)
    {
        if (call.isTheLastStep && !theCallMayEndFreely()) {
            return false;
        }
        const PlaceSetIndex beginning = sets.ofThePlace(steps.calledRules[call.calledRule].firstPlace);
        if (call.isTheLastStep && call.calledRule == calledRule) {
            goOnFrom(beginning);
            return true;
        }
        const OnlyWay wayOfTheCalled = sets.onlyWayFrom(beginning, characters, AfterTheCall::WhatFollowsTheRule);
        switch (wayOfTheCalled.kind) {
        case WayOn::Several: return false;
        case WayOn::None: return true;
        case WayOn::ToTheEndOfTheCall: goOnFrom(sets.ofThePlace(call.nextAfterTheEmptyWord)); return true;
        case WayOn::ToOtherPlaces:
        case WayOn::ToPlacesOfANewCall: break;
        }
        const bool isTheFirstOne = callThatGoesOn == nullptr;
        callThatGoesOn = &call;
        wayAfterTheCall = wayOfTheCalled;
        return isTheFirstOne;
    }

    // No count is kept that a condition would ask about.
    [[nodiscard]] bool theCallMayEndFreely() const
    {
        const CountsOfRule& counts = steps.countsOfRule[steps.calledRules[calledRule].rule];
        return !counts.conditionIsToBeChecked() || counts.conditionIsKnownToHoldForSomeValues;
    }

    [[nodiscard]] OnlyWay wayThroughTheCall()
    {
        std::vector<const CallRule*> calls{callThatGoesOn};
        if (wayAfterTheCall.kind == WayOn::ToPlacesOfANewCall) {
            std::ranges::copy(sets.callsOf(wayAfterTheCall), std::back_inserter(calls));
        }
        sets.callsOfWay.push_back(std::move(calls));
        return {.to = wayAfterTheCall.to, .calls = static_cast<std::uint32_t>(sets.callsOfWay.size() - 1), .kind = WayOn::ToPlacesOfANewCall};
    }

    PlaceSets& sets;
    const ReadingSteps& steps;
    CharacterClass characters = 0;
    char32_t character = 0;
    std::uint32_t calledRule = 0;
    bool callMayEnd = false;

    std::vector<PlaceIndex> placesToFollow;
    std::set<PlaceIndex> isToFollow;
    PlaceSetIndex placesAfter = empty;
    bool mayEnd = false;
    const CallRule* callThatGoesOn = nullptr;
    OnlyWay wayAfterTheCall;
};

// Several ways is never wrong: the readings are then followed one by one. It is what a rule has that is called while its
// own way is looked for, and what is left once there are too many sets.
PlaceSets::OnlyWay PlaceSets::learnOnlyWay(PlaceSetIndex set, CharacterClass characters, AfterTheCall afterTheCall)
{
    constexpr int mostNestedSearches = 50;
    if (areTooMany()) {
        return {};
    }
    onlyWays.note(set, bothAsOne(characters, afterTheCall), {});
    if (nestedSearches == mostNestedSearches) {
        return {};
    }
    ++nestedSearches;
    const OnlyWay way = SearchOfTheOnlyWay(*this, characters, ruleOf(set), afterTheCall).find(set);
    --nestedSearches;
    onlyWays.note(set, bothAsOne(characters, afterTheCall), way);
    return way;
}

}
