#include "Algex/Readings.hpp"

#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>

namespace Algex {

namespace {

constexpr std::uint64_t mixed(std::uint64_t bits)
{
    bits *= 0x9E37'79B9'7F4A'7C15;
    return bits ^ (bits >> 32);
}

std::uint64_t hashOf(CallIndex call, PlaceIndex place)
{
    return mixed((std::uint64_t{call} << 32) | place);
}

std::uint64_t hashOf(CallIndex call, PlaceIndex place, std::span<const AllowedValues> counts)
{
    constexpr std::uint64_t farFromTheOtherOne = 0x1'0001;
    std::uint64_t hash = hashOf(call, place);
    for (const AllowedValues& count : counts) {
        hash = mixed(hash ^ (static_cast<std::uint64_t>(count.least) * farFromTheOtherOne + static_cast<std::uint64_t>(count.most)));
    }
    return hash;
}

}

void Readings::clear()
{
    readings.clear();
    counts.clear();
    takenSlots = 0;
    ++round;
    if (round == 0) {
        std::ranges::fill(slots, Slot{});
        round = 1;
    }
}

// The slot that holds the reading, or the free one where it would go. Every step of every reading comes here.
inline std::size_t Readings::slotOf(CallIndex call, PlaceIndex place, std::span<const AllowedValues> itsCounts) const
{
    const std::size_t lastSlot = slots.size() - 1;
    std::size_t slot = hashOf(call, place, itsCounts) & lastSlot;
    while (isTaken(slot) && !holdsTheReading(slots[slot], call, place, itsCounts)) {
        slot = (slot + 1) & lastSlot;
    }
    return slot;
}

inline std::size_t Readings::slotOfThePlace(CallIndex call, PlaceIndex place) const
{
    const std::size_t lastSlot = slots.size() - 1;
    std::size_t slot = hashOf(call, place) & lastSlot;
    while (isTaken(slot) && !holdsThePlace(slots[slot], call, place)) {
        slot = (slot + 1) & lastSlot;
    }
    return slot;
}

void Readings::add(CallIndex call, PlaceIndex place, std::span<const AllowedValues> itsCounts)
{
    makeRoomForTwoSlots();
    const std::size_t slot = slotOf(call, place, itsCounts);
    if (isTaken(slot)) {
        return;
    }
    take(slot, static_cast<std::uint32_t>(readings.size()), false);
    readings.push_back({call, place, static_cast<std::uint32_t>(counts.size())});
    counts.insert(counts.end(), itsCounts.begin(), itsCounts.end());
}

void Readings::addToTheLastOneOfItsPlace(CallIndex call, PlaceIndex place, std::span<const AllowedValues> itsCounts)
{
    if (itsCounts.empty()) {
        add(call, place, itsCounts);
        return;
    }
    makeRoomForTwoSlots();
    const std::size_t slot = slotOfThePlace(call, place);
    if (isTaken(slot) && widen(slots[slot].reading, itsCounts)) {
        return;
    }
    const std::size_t readingCountBefore = readings.size();
    add(call, place, itsCounts);
    if (readings.size() > readingCountBefore) {
        take(slotOfThePlace(call, place), static_cast<std::uint32_t>(readingCountBefore), true);
    }
}

// Nothing changes when more than one count differs, or when some value lies between those of the count that does.
bool Readings::widen(std::uint32_t reading, std::span<const AllowedValues> otherCounts)
{
    const Reading& widened = readings[reading];
    const std::span<AllowedValues> itsCounts = std::span(counts).subspan(widened.firstCount, otherCounts.size());
    const auto [count, otherCount] = std::ranges::mismatch(itsCounts, otherCounts);
    if (count == itsCounts.end()) {
        return true;
    }
    const std::optional<AllowedValues> both = valuesInEither(*count, *otherCount);
    if (!both || !std::ranges::equal(std::next(count), itsCounts.end(), std::next(otherCount), otherCounts.end())) {
        return false;
    }
    *count = *both;
    const std::size_t slot = slotOf(widened.call, widened.place, itsCounts);
    if (!isTaken(slot)) {
        take(slot, reading, false);
    }
    return true;
}

void Readings::take(std::size_t slot, std::uint32_t reading, bool isOfThePlace)
{
    takenSlots += isTaken(slot) ? 0 : 1;
    slots[slot] = {round, reading, isOfThePlace};
}

void Readings::takeTwiceAsManySlots()
{
    constexpr std::size_t fewestSlots = 64;
    std::vector<Slot> former(std::max(fewestSlots, 2 * slots.size()));
    former.swap(slots);
    const std::uint32_t formerRound = std::exchange(round, 1);
    takenSlots = 0;
    for (const Slot& slot : former) {
        if (slot.round == formerRound) {
            const Reading& reading = readings[slot.reading];
            take(slot.isOfThePlace ? slotOfThePlace(reading.call, reading.place) : slotOf(reading.call, reading.place, countsOf(slot.reading)), slot.reading, slot.isOfThePlace);
        }
    }
}

}
