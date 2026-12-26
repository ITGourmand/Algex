#pragma once

#include "Algex/Calls.hpp"
#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/ReadingSteps.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace Algex {

// One way to read the beginning of a word: inside which call it is, where it stands there, and what it counted. A call
// keeps the same number of counts whatever the place.
struct Reading {
    CallIndex call = 0;
    PlaceIndex place = 0;
    // The counts of a reading end where those of the next one begin.
    std::uint32_t firstCount = 0;
};

// The readings of one beginning of the word, each one once: two readings that stand at the same place of the same call
// with the same counts go on in the same way.
class Readings {
public:
    void clear();

    [[nodiscard]] bool isEmpty() const { return readings.empty(); }
    [[nodiscard]] std::size_t size() const { return readings.size(); }
    [[nodiscard]] std::size_t byteCount() const { return readings.size() * sizeof(Reading) + counts.size() * sizeof(AllowedValues) + slots.size() * sizeof(Slot); }
    // With the room that is kept for others.
    [[nodiscard]] std::size_t byteCapacity() const { return readings.capacity() * sizeof(Reading) + counts.capacity() * sizeof(AllowedValues) + slots.size() * sizeof(Slot); }
    [[nodiscard]] const Reading& operator[](std::size_t index) const { return readings[index]; }
    [[nodiscard]] std::span<const AllowedValues> countsOf(std::size_t index) const
    {
        const std::size_t end = index + 1 < readings.size() ? readings[index + 1].firstCount : counts.size();
        return std::span(counts).subspan(readings[index].firstCount, end - readings[index].firstCount);
    }

    // Nothing changes when the reading is there already. The answer tells whether it is new.
    bool add(CallIndex call, PlaceIndex place, std::span<const AllowedValues> itsCounts);

    // The same, for readings that nobody follows yet. When the last one that came to this place differs from this one by
    // the values of one count, with no value between them, it takes the values of both, and so does one that holds the
    // other. After a{n}, the readings that stand in [ab]* are then one, where n is any number up to the last a.
    void addToTheLastOneOfItsPlace(CallIndex call, PlaceIndex place, std::span<const AllowedValues> itsCounts);

    // The same for all the readings, whatever the order in which they came. Which one is which changes.
    void joinThoseOfEachPlace();

private:
    // Where a reading is found again: by all that it is or, for the last one that came to its place, by this place. A slot
    // of an earlier round is free.
    struct Slot {
        std::uint32_t round = 0;
        std::uint32_t reading : 31 = 0;
        std::uint32_t isOfThePlace : 1 = 0;
    };

    [[nodiscard]] std::size_t slotOf(CallIndex call, PlaceIndex place, std::span<const AllowedValues> itsCounts) const;
    [[nodiscard]] std::size_t slotOfThePlace(CallIndex call, PlaceIndex place) const;
    [[nodiscard]] bool isTaken(std::size_t slot) const { return slots[slot].round == round; }
    [[nodiscard]] bool holdsTheReading(const Slot& slot, CallIndex call, PlaceIndex place, std::span<const AllowedValues> itsCounts) const
    {
        const Reading& reading = readings[slot.reading];
        return !slot.isOfThePlace && reading.call == call && reading.place == place && std::ranges::equal(std::span(counts).subspan(reading.firstCount, itsCounts.size()), itsCounts);
    }
    [[nodiscard]] bool holdsThePlace(const Slot& slot, CallIndex call, PlaceIndex place) const
    {
        return slot.isOfThePlace && readings[slot.reading].call == call && readings[slot.reading].place == place;
    }
    void take(std::size_t slot, std::uint32_t reading, bool isOfThePlace);
    void makeRoomForTwoSlots()
    {
        if (2 * (takenSlots + 2) > slots.size()) {
            takeTwiceAsManySlots();
        }
    }
    void takeTwiceAsManySlots();
    void joinThoseThatDifferBy(std::size_t count);
    bool widen(std::uint32_t reading, std::span<const AllowedValues> otherCounts);

    std::vector<Reading> readings;
    std::vector<AllowedValues> counts;
    std::vector<Slot> slots;
    std::size_t takenSlots = 0;
    std::uint32_t round = 1;
};

}
