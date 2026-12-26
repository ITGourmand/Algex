#include "Algex/ReadersAtRest.hpp"

#include <functional>
#include <thread>

namespace Algex {

namespace {

// Where a thread looks first: most often, it finds there the reader that it left.
std::size_t firstSeatOfThisThread()
{
    return std::hash<std::thread::id>()(std::this_thread::get_id());
}

}

ReadersAtRest::~ReadersAtRest()
{
    for (Seat& seat : seats) {
        delete seat.reader.load();
    }
}

std::unique_ptr<WordReader> ReadersAtRest::take()
{
    const std::size_t firstSeat = firstSeatOfThisThread();
    for (std::size_t next = 0; next < seats.size(); ++next) {
        std::atomic<WordReader*>& seat = seats[(firstSeat + next) % seats.size()].reader;
        if (seat.load(std::memory_order_relaxed) != nullptr) {
            if (WordReader* reader = seat.exchange(nullptr, std::memory_order_acquire)) {
                return std::unique_ptr<WordReader>(reader);
            }
        }
    }
    return std::make_unique<WordReader>(steps);
}

void ReadersAtRest::giveBack(std::unique_ptr<WordReader> reader)
{
    constexpr std::size_t fewBytes = 1'000'000;
    if (reader->byteCapacity() > fewBytes) {
        return;
    }
    const std::size_t firstSeat = firstSeatOfThisThread();
    for (std::size_t next = 0; next < seats.size(); ++next) {
        WordReader* nobody = nullptr;
        if (seats[(firstSeat + next) % seats.size()].reader.compare_exchange_strong(nobody, reader.get(), std::memory_order_release, std::memory_order_relaxed)) {
            static_cast<void>(reader.release());
            return;
        }
    }
}

}
