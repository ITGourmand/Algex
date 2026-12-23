#include "Algex/Calls.hpp"

#include <algorithm>
#include <utility>

namespace Algex {

namespace {

std::size_t bytesOf(const WaitingReading& reading)
{
    return sizeof(WaitingReading) + reading.counts.size() * sizeof(AllowedValues);
}

std::size_t bytesOfTheReadingsIn(const ReadingsInABlock& block)
{
    return block.beginnings.size() * sizeof(std::size_t) + block.counts.size() * sizeof(AllowedValues);
}

}

Calls::Calls(const ReadingSteps& stepsOfThePattern)
    : steps(stepsOfThePattern)
{
}

CallIndex Calls::begin(std::uint32_t calledRule, std::size_t position)
{
    if (freeCalls.empty()) {
        freeCalls.push_back(static_cast<CallIndex>(calls.size()));
        calls.emplace_back();
    }
    const CallIndex index = freeCalls.back();
    freeCalls.pop_back();
    Call& call = calls[index];
    call.calledRule = calledRule;
    call.begin = position;
    call.blocks.resize(steps.calledRules[calledRule].blockCount);
    bytesKept += sizeof(Call) + call.blocks.size() * sizeof(ReadingsInABlock);
    return index;
}

void Calls::wait(CallIndex call, WaitingReading reading)
{
    bytesKept += bytesOf(reading);
    calls[call].waiting.push_back(std::move(reading));
}

void Calls::enterBlock(ReadingsInABlock& block, std::size_t position, std::span<const AllowedValues> counts)
{
    bytesKept -= bytesOfTheReadingsIn(block);
    block.beginnings.push_back(position);
    block.counts.insert(block.counts.end(), counts.begin(), counts.end());
    bytesKept += bytesOfTheReadingsIn(block);
}

void Calls::emptyBlock(ReadingsInABlock& block)
{
    bytesKept -= bytesOfTheReadingsIn(block);
    block.standingAt = noPosition;
    block.beginnings.clear();
    block.counts.clear();
}

void Calls::letGoOfThoseThatAreOver(std::vector<CallIndex> callsWhereAReadingStands)
{
    std::vector<bool> isKept(calls.size(), false);
    std::vector<CallIndex> neededCalls;
    const auto need = [&](CallIndex call) {
        if (!isKept[call]) {
            isKept[call] = true;
            neededCalls.push_back(call);
        }
    };
    std::ranges::for_each(callsWhereAReadingStands, need);
    for (std::size_t next = 0; next < neededCalls.size(); ++next) {
        for (const WaitingReading& reading : calls[neededCalls[next]].waiting) {
            need(reading.call);
        }
    }
    for (const CallIndex freeCall : freeCalls) {
        isKept[freeCall] = true;
    }
    for (CallIndex call = 0; call < calls.size(); ++call) {
        if (!isKept[call]) {
            letGo(call);
        }
    }
    callsToLookThrough = std::max({fewestCallsToLookThrough, 2 * neededCalls.size(), calls.size() / 2});
}

void Calls::letGo(CallIndex index)
{
    Call& call = calls[index];
    bytesKept -= sizeof(Call) + call.blocks.size() * sizeof(ReadingsInABlock);
    for (const WaitingReading& reading : call.waiting) {
        bytesKept -= bytesOf(reading);
    }
    call.endedAt = noPosition;
    call.waiting.clear();
    call.blocks.clear();
    freeCalls.push_back(index);
}

}
