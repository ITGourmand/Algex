#pragma once

#include "Algex/ReadingSteps.hpp"
#include "Algex/WordReader.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <memory>

namespace Algex {

// The readers of a pattern, between two words. What a reader learned about the steps serves for the next words, and a short
// one is then read in less time than it takes to make a reader. Several threads may ask at once: each one reads with a
// reader of its own.
class ReadersAtRest {
public:
    explicit ReadersAtRest(const ReadingSteps& stepsOfThePattern)
        : steps(stepsOfThePattern)
    {
    }
    ~ReadersAtRest();

    ReadersAtRest(const ReadersAtRest&) = delete;
    ReadersAtRest& operator=(const ReadersAtRest&) = delete;

    // A new one when none is at rest.
    [[nodiscard]] std::unique_ptr<WordReader> take();
    void giveBack(std::unique_ptr<WordReader> reader);

private:
    // Each one in a cache line of its own, so that threads do not wait for one another.
    struct alignas(64) Seat {
        std::atomic<WordReader*> reader = nullptr;
    };

    static constexpr std::size_t seatCount = 16;

    const ReadingSteps& steps;
    std::array<Seat, seatCount> seats;
};

}
