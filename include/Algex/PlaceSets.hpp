#pragma once

#include "Algex/ReadingSteps.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <utility>
#include <vector>

namespace Algex {

using PlaceSetIndex = std::uint32_t;

// Where the readings of a word stand when only their places tell them apart: they are in one call and count nothing.
// Long stretches of a word go through the same sets of places again and again, and where a character leads from one set to
// another is remembered, for as many characters as a table holds.
class PlaceSets {
public:
    static constexpr PlaceSetIndex none = 0xFFFF'FFFF;

    // The set of these places, given in increasing order. Some steps depend on whether their call may end before the
    // word does: the same places are then two sets.
    [[nodiscard]] PlaceSetIndex indexOf(std::vector<PlaceIndex> places, bool theCallMayEndBeforeTheWord);
    [[nodiscard]] std::span<const PlaceIndex> placesOf(PlaceSetIndex set) const { return keys[set]->first; }

    // None when it is not remembered.
    [[nodiscard]] PlaceSetIndex setAfter(PlaceSetIndex set, char32_t character) const
    {
        const Passage& passage = passages[slotOf(set, character)];
        return passage.from == set && passage.character == character ? passage.to : none;
    }
    void remember(PlaceSetIndex from, char32_t character, PlaceSetIndex to);

    // A pattern that goes through so many sets seldom comes back to one of them.
    [[nodiscard]] bool isFull() const { return placeCount >= mostPlaces; }

private:
    struct Passage {
        PlaceSetIndex from = none;
        char32_t character = 0;
        PlaceSetIndex to = none;
    };

    using Key = std::pair<std::vector<PlaceIndex>, bool>;

    // Powers of two.
    static constexpr std::size_t fewestSlots = 1024;
    static constexpr std::size_t mostSlots = 128 * fewestSlots;
    static constexpr std::size_t mostPlaces = 1'000'000;

    [[nodiscard]] std::size_t slotOf(PlaceSetIndex set, char32_t character) const { return (std::size_t{set} * 97 + character) & (passages.size() - 1); }

    std::map<Key, PlaceSetIndex> indexOfKey;
    std::vector<const Key*> keys;
    std::size_t placeCount = 0;
    std::vector<Passage> passages = std::vector<Passage>(fewestSlots);
    std::size_t passagesSinceTheTableGrew = 0;
};

}
