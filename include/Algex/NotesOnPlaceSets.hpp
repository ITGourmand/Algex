#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace Algex {

// The number of a set of places. Sets that are found one after the other have numbers that are far apart: what is noted
// about them is then spread over a table without any more calculation, which would cost something at each character.
using PlaceSetIndex = std::uint32_t;

// What was noted about sets of places, each time with something else: a class of characters, or another set.
template <typename Noted>
class NotesOnPlaceSets {
public:
    // Nothing when it was not noted.
    [[nodiscard]] const Noted* find(PlaceSetIndex set, std::uint32_t with) const
    {
        const Slot& slot = slots[slotOf(set, with)];
        return slot.set == set ? &slot.noted : nullptr;
    }

    // In the place of what was noted before, if something was.
    void note(PlaceSetIndex set, std::uint32_t with, Noted noted)
    {
        if (2 * (takenSlots + 1) > slots.size()) {
            takeTwiceAsManySlots();
        }
        Slot& slot = slots[slotOf(set, with)];
        takenSlots += slot.set == set ? 0 : 1;
        slot = {set, with, noted};
    }

    void clear()
    {
        takeSlots(fewestSlots);
        takenSlots = 0;
    }

    [[nodiscard]] std::size_t size() const { return takenSlots; }
    // With the room that is kept for others.
    [[nodiscard]] std::size_t byteCapacity() const { return slots.capacity() * sizeof(Slot); }

private:
    struct Slot {
        // Nothing is noted about the set of no place: such a slot is free.
        PlaceSetIndex set = 0;
        std::uint32_t with = 0;
        Noted noted{};
    };

    // A power of two, as every number of slots.
    static constexpr std::size_t fewestSlots = 64;

    // The slot of what was noted, or the free one where it would go.
    [[nodiscard]] std::size_t slotOf(PlaceSetIndex set, std::uint32_t with) const
    {
        constexpr std::uint32_t slotsFromOneToTheNext = 0x85EB'CA6B;
        std::size_t slot = (set + with * slotsFromOneToTheNext) & lastSlot;
        while (slots[slot].set != 0 && (slots[slot].set != set || slots[slot].with != with)) {
            slot = (slot + 1) & lastSlot;
        }
        return slot;
    }

    void takeSlots(std::size_t count)
    {
        slots.assign(count, Slot{});
        lastSlot = count - 1;
    }

    void takeTwiceAsManySlots()
    {
        const std::vector<Slot> former = std::exchange(slots, {});
        takeSlots(2 * former.size());
        for (const Slot& slot : former) {
            if (slot.set != 0) {
                slots[slotOf(slot.set, slot.with)] = slot;
            }
        }
    }

    std::vector<Slot> slots = std::vector<Slot>(fewestSlots);
    std::size_t lastSlot = fewestSlots - 1;
    std::size_t takenSlots = 0;
};

}
