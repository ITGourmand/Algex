#pragma once

#include "Algex/CharacterClasses.hpp"
#include "Algex/NotesOnPlaceSets.hpp"
#include "Algex/ReadingSteps.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace Algex {

// What the end of a call waits for: what may follow the rule, whoever calls it, or nothing but the end of the word for the
// call that reads the whole of it, when no reading waits for this call.
enum class AfterTheCall : unsigned char {
    WhatFollowsTheRule,
    TheEndOfTheWord,
};

// The readings of one call that count nothing differ by their places only: they are kept as one set of places. What a
// character does to a set is looked for once. The same sets come back all along a word, and from one word to the next.
class PlaceSets {
public:
    static constexpr PlaceSetIndex empty = 0;

    // What a character does to the readings that stand at the places of a set.
    struct Passage {
        // The places where it leads them.
        PlaceSetIndex to = empty;
        // Those where they may do something else before it comes: call a rule, end their call or begin to count.
        std::uint32_t firstToFollow = 0;
        std::uint32_t toFollowCount = 0;
    };

    enum class WayOn : unsigned char {
        // They have to be followed one by one.
        Several,
        None,
        ToOtherPlaces,
        // To places of a call that is made first, by the call itself or by another one that it makes.
        ToPlacesOfANewCall,
        // The character is for the readings that wait for the end of the call.
        ToTheEndOfTheCall,
    };

    // What a character does to a call when no reading stands anywhere else. It is asked for at most characters of most
    // words, and holds in a register.
    struct OnlyWay {
        PlaceSetIndex to = empty;
        std::uint32_t calls : 24 = 0;
        WayOn kind : 8 = WayOn::Several;
    };

    explicit PlaceSets(const ReadingSteps& stepsOfThePattern);

    [[nodiscard]] PlaceSetIndex ofThePlace(PlaceIndex place)
    {
        const PlaceSetIndex known = setOfPlace[place];
        return known != empty ? known : ofThePlaceForTheFirstTime(place);
    }
    // In increasing order, each one once.
    [[nodiscard]] PlaceSetIndex ofThePlaces(std::span<const PlaceIndex> places);
    // For two sets of one place or more.
    [[nodiscard]] PlaceSetIndex ofEither(PlaceSetIndex first, PlaceSetIndex second)
    {
        if (first == second) {
            return first;
        }
        const PlaceSetIndex* known = unions.find(first, second);
        return known != nullptr ? *known : ofEitherForTheFirstTime(first, second);
    }
    [[nodiscard]] std::span<const PlaceIndex> placesOf(PlaceSetIndex set) const { return *placesOfSet[set * fromANumberToARank]; }
    // The one that is called, for a set of one place or more.
    [[nodiscard]] std::uint32_t ruleOf(PlaceSetIndex set) const { return steps.ruleOfPlace[placesOf(set).front()]; }

    // From a set of one place or more.
    [[nodiscard]] Passage passageFrom(PlaceSetIndex set, CharacterClass characters)
    {
        const Passage* known = passages.find(set, characters);
        return known != nullptr ? *known : learnPassage(set, characters);
    }
    [[nodiscard]] std::span<const PlaceIndex> placesToFollow(const Passage& passage) const { return std::span(placesToFollowOfEach).subspan(passage.firstToFollow, passage.toFollowCount); }

    [[nodiscard]] OnlyWay onlyWayFrom(PlaceSetIndex set, CharacterClass characters, AfterTheCall afterTheCall)
    {
        const OnlyWay* known = onlyWays.find(set, bothAsOne(characters, afterTheCall));
        return known != nullptr ? *known : learnOnlyWay(set, characters, afterTheCall);
    }
    // For readings that were followed one by one to find it.
    void noteTheOnlyWay(PlaceSetIndex from, CharacterClass characters, AfterTheCall afterTheCall, PlaceSetIndex toOtherPlaces) { onlyWays.note(from, bothAsOne(characters, afterTheCall), {.to = toOtherPlaces, .kind = WayOn::ToOtherPlaces}); }
    // Each one is made by the one before it.
    [[nodiscard]] const std::vector<const CallRule*>& callsOf(OnlyWay way) const { return callsOfWay[way.calls]; }

    [[nodiscard]] bool areTooMany() const { return std::max({passages.size(), onlyWays.size(), unions.size()}) > mostNotes || placeCount + placesToFollowOfEach.size() > mostPlaces; }
    // The sets that are looked for afterwards are new ones.
    void forgetAll();
    // Of the sets and of what is noted about them, with the room that is kept for others.
    [[nodiscard]] std::size_t byteCapacity() const { return (placeCount + placesToFollowOfEach.capacity()) * sizeof(PlaceIndex) + unions.byteCapacity() + passages.byteCapacity() + onlyWays.byteCapacity(); }

private:
    class SearchOfTheOnlyWay;

    struct HashOfPlaces {
        [[nodiscard]] std::size_t operator()(const std::vector<PlaceIndex>& places) const;
    };

    static constexpr std::uint32_t fromARankToANumber = 0x9E37'79B1;
    static constexpr std::uint32_t fromANumberToARank = 0x0E8B'2F51;
    static_assert(fromARankToANumber * fromANumberToARank == 1);

    [[nodiscard]] static std::uint32_t bothAsOne(CharacterClass characters, AfterTheCall afterTheCall) { return 2 * characters + static_cast<std::uint32_t>(afterTheCall); }

    static constexpr std::size_t mostNotes = 50'000;
    static constexpr std::size_t mostPlaces = 500'000;

    [[nodiscard]] PlaceSetIndex ofThePlaceForTheFirstTime(PlaceIndex place);
    [[nodiscard]] PlaceSetIndex ofEitherForTheFirstTime(PlaceSetIndex first, PlaceSetIndex second);
    Passage learnPassage(PlaceSetIndex set, CharacterClass characters);
    OnlyWay learnOnlyWay(PlaceSetIndex set, CharacterClass characters, AfterTheCall afterTheCall);
    [[nodiscard]] std::vector<PlaceIndex> placesReachedByGoingOnFrom(PlaceSetIndex set);
    [[nodiscard]] bool isWorthFollowing(const Step& step, char32_t character, bool callMayEnd) const;

    const ReadingSteps& steps;
    std::unordered_map<std::vector<PlaceIndex>, PlaceSetIndex, HashOfPlaces> numberOfSet;
    // In the order in which they were found.
    std::vector<const std::vector<PlaceIndex>*> placesOfSet;
    // Empty for a place that was not asked about.
    std::vector<PlaceSetIndex> setOfPlace;
    // In every set.
    std::size_t placeCount = 0;
    NotesOnPlaceSets<PlaceSetIndex> unions;
    // While places are looked for.
    std::vector<bool> isReached;

    NotesOnPlaceSets<Passage> passages;
    std::vector<PlaceIndex> placesToFollowOfEach;
    NotesOnPlaceSets<OnlyWay> onlyWays;
    std::vector<std::vector<const CallRule*>> callsOfWay;
    int nestedSearches = 0;
};

}
