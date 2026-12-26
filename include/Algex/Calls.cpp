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
    return block.beginnings.size() * sizeof(Position) + block.counts.size() * sizeof(AllowedValues);
}

void forgetTheReadingsIn(ReadingsInABlock& block)
{
    block.standingAt = noPosition;
    block.beginnings.clear();
    block.counts.clear();
}

void forgetWhatIsIn(Call& call)
{
    call.endedAt = noPosition;
    call.waiting.clear();
    std::ranges::for_each(call.blocks, forgetTheReadingsIn);
}

}

Calls::Calls(const ReadingSteps& stepsOfThePattern)
    : steps(stepsOfThePattern)
{
}

CallIndex Calls::begin(std::uint32_t calledRule, Position position)
{
    if (freeCalls.empty()) {
        freeCalls.push_back(static_cast<CallIndex>(callCount));
        ++callCount;
        calls.resize(std::max(calls.size(), callCount));
    }
    const CallIndex index = freeCalls.back();
    freeCalls.pop_back();
    Call& call = calls[index];
    call.calledRule = calledRule;
    call.begin = position;
    const std::size_t blockCount = steps.calledRules[calledRule].blockCount;
    call.blocks.resize(std::max(call.blocks.size(), blockCount));
    bytesKept += sizeof(Call) + blockCount * sizeof(ReadingsInABlock);
    return index;
}

void Calls::wait(CallIndex call, WaitingReading reading)
{
    bytesKept += bytesOf(reading);
    calls[call].waiting.push_back(std::move(reading));
}

void Calls::enterBlock(ReadingsInABlock& block, Position position, std::span<const AllowedValues> counts)
{
    block.beginnings.push_back(position);
    block.counts.insert(block.counts.end(), counts.begin(), counts.end());
    bytesKept += sizeof(Position) + counts.size() * sizeof(AllowedValues);
}

void Calls::emptyBlock(ReadingsInABlock& block)
{
    letGoOfBytes(bytesOfTheReadingsIn(block));
    forgetTheReadingsIn(block);
}

void Calls::letGoOfThoseThatAreOver(std::vector<CallIndex> callsWhereAReadingStands)
{
    std::vector<bool> isKept(callCount, false);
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
    for (CallIndex call = 0; call < callCount; ++call) {
        if (!isKept[call]) {
            letGo(call);
        }
    }
    callsToLookThrough = std::max({fewestCallsToLookThrough, 2 * neededCalls.size(), callCount / 2});
}

void Calls::letGoOfAll()
{
    for (Call& call : std::span(calls).first(callCount)) {
        forgetWhatIsIn(call);
    }
    callCount = 0;
    freeCalls.clear();
    callsToLookThrough = fewestCallsToLookThrough;
    letGoOfBytes(bytesKept);
}

void Calls::letGo(CallIndex index)
{
    Call& call = calls[index];
    std::size_t bytesOfTheCall = sizeof(Call) + steps.calledRules[call.calledRule].blockCount * sizeof(ReadingsInABlock);
    for (const WaitingReading& reading : call.waiting) {
        bytesOfTheCall += bytesOf(reading);
    }
    letGoOfBytes(bytesOfTheCall);
    forgetWhatIsIn(call);
    freeCalls.push_back(index);
}

void Calls::letGoOfBytes(std::size_t byteCount)
{
    mostBytes = std::max(mostBytes, bytesKept);
    bytesKept -= byteCount;
}

}
