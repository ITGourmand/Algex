#include "Algex/Readings.hpp"

#include <algorithm>
#include <compare>
#include <iterator>
#include <optional>
#include <ranges>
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

bool holdTheValuesOf(std::span<const AllowedValues> counts, std::span<const AllowedValues> others)
{
    return std::ranges::equal(counts, others, [](const AllowedValues& values, const AllowedValues& other) { return values.least <= other.least && values.most >= other.most; });
}

// Whether the counts could take the values of the others without taking any more: when one of the two holds the other one,
// or when they differ by one count and no value lies between.
bool takeTheValuesOf(std::span<const AllowedValues> others, std::span<AllowedValues> counts)
{
    if (holdTheValuesOf(counts, others)) {
        return true;
    }
    if (holdTheValuesOf(others, counts)) {
        std::ranges::copy(others, counts.begin());
        return true;
    }
    const auto [count, other] = std::ranges::mismatch(counts, others);
    const std::optional<AllowedValues> both = valuesInEither(*count, *other);
    if (!both || !std::ranges::equal(std::next(count), counts.end(), std::next(other), others.end())) {
        return false;
    }
    *count = *both;
    return true;
}

struct ReadingAndItsCounts {
    CallIndex call = 0;
    PlaceIndex place = 0;
    std::vector<AllowedValues> counts;

    auto operator<=>(const ReadingAndItsCounts&) const = default;
};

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

bool Readings::add(CallIndex call, PlaceIndex place, std::span<const AllowedValues> itsCounts)
{
    makeRoomForTwoSlots();
    const std::size_t slot = slotOf(call, place, itsCounts);
    if (isTaken(slot)) {
        return false;
    }
    take(slot, static_cast<std::uint32_t>(readings.size()), false);
    readings.push_back({call, place, static_cast<std::uint32_t>(counts.size())});
    counts.insert(counts.end(), itsCounts.begin(), itsCounts.end());
    return true;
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
    if (add(call, place, itsCounts)) {
        take(slotOfThePlace(call, place), static_cast<std::uint32_t>(readings.size() - 1), true);
    }
}

void Readings::joinThoseOfEachPlace()
{
    std::size_t mostCounts = 0;
    for (std::size_t index = 0; index < readings.size(); ++index) {
        mostCounts = std::max(mostCounts, countsOf(index).size());
    }
    for (std::size_t count = 0; count < mostCounts; ++count) {
        joinThoseThatDifferBy(count);
    }
}

// Once this count is the last one of each reading, those that it alone tells apart are neighbours in their order.
void Readings::joinThoseThatDifferBy(std::size_t count)
{
    const auto exchangeWithTheLastOne = [&](ReadingAndItsCounts& reading) { std::swap(reading.counts[count], reading.counts.back()); };
    std::vector<ReadingAndItsCounts> inOrder;
    std::vector<ReadingAndItsCounts> withoutThisCount;
    for (std::size_t index = 0; index < readings.size(); ++index) {
        const std::span<const AllowedValues> itsCounts = countsOf(index);
        (count < itsCounts.size() ? inOrder : withoutThisCount).push_back({readings[index].call, readings[index].place, {itsCounts.begin(), itsCounts.end()}});
    }
    std::ranges::for_each(inOrder, exchangeWithTheLastOne);
    std::ranges::sort(inOrder);
    std::vector<ReadingAndItsCounts> joined = std::move(withoutThisCount);
    const std::size_t firstWithThisCount = joined.size();
    const auto isTakenByTheLastOne = [&](const ReadingAndItsCounts& reading) {
        return joined.size() > firstWithThisCount && joined.back().call == reading.call && joined.back().place == reading.place && takeTheValuesOf(reading.counts, joined.back().counts);
    };
    for (ReadingAndItsCounts& reading : inOrder) {
        if (!isTakenByTheLastOne(reading)) {
            joined.push_back(std::move(reading));
        }
    }
    std::ranges::for_each(joined | std::views::drop(firstWithThisCount), exchangeWithTheLastOne);
    clear();
    for (const ReadingAndItsCounts& reading : joined) {
        add(reading.call, reading.place, reading.counts);
    }
}

// Whether the reading stands for the others as well from now on.
bool Readings::widen(std::uint32_t reading, std::span<const AllowedValues> otherCounts)
{
    const Reading& widened = readings[reading];
    const std::span<AllowedValues> itsCounts = std::span(counts).subspan(widened.firstCount, otherCounts.size());
    if (holdTheValuesOf(itsCounts, otherCounts)) {
        return true;
    }
    if (!takeTheValuesOf(otherCounts, itsCounts)) {
        return false;
    }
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
