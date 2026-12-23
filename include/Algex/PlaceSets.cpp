#include "Algex/PlaceSets.hpp"

namespace Algex {

PlaceSetIndex PlaceSets::indexOf(std::vector<PlaceIndex> places, bool theCallMayEndBeforeTheWord)
{
    // What a set of no place takes, compared with what one place does.
    constexpr std::size_t placesThatASetIsWorth = 20;
    const auto [found, isNew] = indexOfKey.try_emplace({std::move(places), theCallMayEndBeforeTheWord}, static_cast<PlaceSetIndex>(keys.size()));
    if (isNew) {
        keys.push_back(&found->first);
        placeCount += found->first.first.size() + placesThatASetIsWorth;
    }
    return found->second;
}

// A passage takes the slot of another one. When that has happened to all of them, the table is too small.
void PlaceSets::remember(PlaceSetIndex from, char32_t character, PlaceSetIndex to)
{
    if (passagesSinceTheTableGrew == passages.size() && passages.size() < mostSlots) {
        passages.assign(2 * passages.size(), Passage{});
        passagesSinceTheTableGrew = 0;
    }
    ++passagesSinceTheTableGrew;
    passages[slotOf(from, character)] = {from, character, to};
}

}
