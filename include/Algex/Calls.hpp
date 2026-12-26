#pragma once

#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/ReadingSteps.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace Algex {

using CallIndex = std::uint32_t;

// Between two characters, counted from the first word that a reader read: each position comes once.
using Position = std::uint64_t;

inline constexpr Position noPosition = std::numeric_limits<Position>::max();

// A reading that called a rule. It goes on when that rule is read.
struct WaitingReading {
    CallIndex call = 0;
    PlaceIndex next = 0;
    PlaceIndex nextAfterTheEmptyWord = 0;
    std::vector<AllowedValues> counts;

    bool operator==(const WaitingReading&) const = default;
};

// The readings of one call that stand in the same block. They take each turn together: where each one began tells how
// many it took.
struct ReadingsInABlock {
    Position standingAt = noPosition;
    // No reading may take a turn from there on.
    Position lastTurnEndsAt = 0;
    std::vector<Position> beginnings;
    // Those of the first one, then those of the second one, and so on.
    std::vector<AllowedValues> counts;
};

// One call of a rule from one position of the word, whoever asked for it.
struct Call {
    std::uint32_t calledRule = 0;
    Position begin = 0;
    Position endedAt = noPosition;
    // The last position where the call has a set of places, and which one of the sets there it is.
    Position hasPlacesAt = noPosition;
    std::size_t rankOfItsPlaces = 0;
    // The last place where a reading that counts nothing came, and at which position: many ends may send readings there.
    Position lastCameAt = noPosition;
    PlaceIndex placeWhereOneCame = 0;
    std::vector<WaitingReading> waiting;
    std::vector<ReadingsInABlock> blocks;
};

// The calls made while a word is read. Those that no reading can come back to are let go from time to time, so that they
// take no more room than what is still open.
class Calls {
public:
    explicit Calls(const ReadingSteps& stepsOfThePattern);

    // The first call that is made is the call 0, and so is the first one after every call was let go.
    [[nodiscard]] CallIndex begin(std::uint32_t calledRule, Position position);
    void wait(CallIndex call, WaitingReading reading);
    void enterBlock(ReadingsInABlock& block, Position position, std::span<const AllowedValues> counts);
    void emptyBlock(ReadingsInABlock& block);

    [[nodiscard]] Call& operator[](CallIndex call) { return calls[call]; }
    [[nodiscard]] const Call& operator[](CallIndex call) const { return calls[call]; }
    [[nodiscard]] std::size_t countCountOf(CallIndex call) const { return steps.calledRules[calls[call].calledRule].countCount; }

    // Letting go of what is over takes a time proportional to the number of calls, and is done once that many were made.
    [[nodiscard]] bool areWorthLookingThrough() const { return callCount - freeCalls.size() >= callsToLookThrough; }
    // A call is over when no reading stands in it, nor in a call that one of its readings waits for.
    void letGoOfThoseThatAreOver(std::vector<CallIndex> callsWhereAReadingStands);
    void letGoOfAll();
    void letGo(CallIndex call);

    // Of the calls, of the readings that wait in them and of those that stand in a block.
    [[nodiscard]] std::size_t byteCount() const { return bytesKept; }
    // At one time, since the first word.
    [[nodiscard]] std::size_t mostBytesKept() const { return std::max(mostBytes, bytesKept); }

private:
    void letGoOfBytes(std::size_t byteCount);

    static constexpr std::size_t fewestCallsToLookThrough = 1000;

    const ReadingSteps& steps;
    // The first ones are in use or free. The others wait for a longer word, with the room that they took in an earlier one.
    std::vector<Call> calls;
    std::size_t callCount = 0;
    std::vector<CallIndex> freeCalls;
    std::size_t callsToLookThrough = fewestCallsToLookThrough;
    std::size_t bytesKept = 0;
    std::size_t mostBytes = 0;
};

}
