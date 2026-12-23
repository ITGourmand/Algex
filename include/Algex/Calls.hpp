#pragma once

#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/ReadingSteps.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace Algex {

using CallIndex = std::uint32_t;

inline constexpr std::size_t noPosition = std::numeric_limits<std::size_t>::max();

// A reading that called a rule. It goes on when that rule is read.
struct WaitingReading {
    CallIndex call = 0;
    PlaceIndex next = 0;
    PlaceIndex nextAfterTheEmptyWord = 0;
    std::vector<AllowedValues> counts;
};

// The readings of one call that stand in the same block. They take each turn together: where each one began tells how
// many it took.
struct ReadingsInABlock {
    std::size_t standingAt = noPosition;
    // No reading may take a turn from there on.
    std::size_t lastTurnEndsAt = 0;
    std::vector<std::size_t> beginnings;
    // Those of the first one, then those of the second one, and so on.
    std::vector<AllowedValues> counts;
};

// One call of a rule from one position of the word, whoever asked for it.
struct Call {
    std::uint32_t calledRule = 0;
    std::size_t begin = 0;
    std::size_t endedAt = noPosition;
    std::vector<WaitingReading> waiting;
    std::vector<ReadingsInABlock> blocks;
};

// The calls made while a word is read. Those that no reading can come back to are let go from time to time, so that they
// take no more room than what is still open.
class Calls {
public:
    explicit Calls(const ReadingSteps& stepsOfThePattern);

    [[nodiscard]] CallIndex begin(std::uint32_t calledRule, std::size_t position);
    void wait(CallIndex call, WaitingReading reading);
    void enterBlock(ReadingsInABlock& block, std::size_t position, std::span<const AllowedValues> counts);
    void emptyBlock(ReadingsInABlock& block);

    [[nodiscard]] Call& operator[](CallIndex call) { return calls[call]; }
    [[nodiscard]] const Call& operator[](CallIndex call) const { return calls[call]; }
    [[nodiscard]] std::size_t countCountOf(CallIndex call) const { return steps.calledRules[calls[call].calledRule].countCount; }

    // Letting go of what is over takes a time proportional to the number of calls, and is done once that many were made.
    [[nodiscard]] bool areWorthLookingThrough() const { return calls.size() - freeCalls.size() >= callsToLookThrough; }
    // A call is over when no reading stands in it, nor in a call that one of its readings waits for.
    void letGoOfThoseThatAreOver(std::vector<CallIndex> callsWhereAReadingStands);

    // Of the calls, of the readings that wait in them and of those that stand in a block.
    [[nodiscard]] std::size_t byteCount() const { return bytesKept; }

private:
    void letGo(CallIndex call);

    static constexpr std::size_t fewestCallsToLookThrough = 1000;

    const ReadingSteps& steps;
    std::vector<Call> calls;
    std::vector<CallIndex> freeCalls;
    std::size_t callsToLookThrough = fewestCallsToLookThrough;
    std::size_t bytesKept = 0;
};

}
