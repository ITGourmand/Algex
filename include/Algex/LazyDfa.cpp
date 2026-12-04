#include "Algex/LazyDfa.hpp"

#include <algorithm>
#include <cstring>

namespace Algex {

namespace {

constexpr std::size_t maximumCachedStates = 4096;
constexpr std::size_t maximumCachedTransitions = std::size_t{1} << 21;
constexpr std::size_t maximumResetsPerRun = 16;

}

LazyDfa::LazyDfa(const Nfa& automaton, Mode runMode)
    : nfa(&automaton)
    , mode(runMode)
    , classCount(automaton.byteClassCount())
    , visitedGeneration(automaton.states.size(), 0)
{
}

void LazyDfa::beginRun()
{
    resetsThisRun = 0;
}

DfaVerdict LazyDfa::matchesWhole(std::string_view text)
{
    beginRun();
    EncodedState state = startState();
    const std::uint8_t* classOf = nfa->byteClassOf.data();
    const EncodedState* table = transitions.data();
    for (const char character : text) {
        const std::uint8_t byteClass = classOf[static_cast<unsigned char>(character)];
        EncodedState next = table[static_cast<std::uint32_t>(state & rowMask) + byteClass];
        if (next < 0) {
            next = computeTransition(state, byteClass);
            if (next < 0) {
                return DfaVerdict::GaveUp;
            }
            table = transitions.data();
        }
        state = next;
        if ((state & deadBit) != 0) {
            return DfaVerdict::Rejected;
        }
    }
    return (state & acceptingBit) != 0 ? DfaVerdict::Accepted : DfaVerdict::Rejected;
}

DfaVerdict LazyDfa::findEarliestMatchEnd(std::string_view text, std::size_t from, std::size_t& end)
{
    beginRun();
    EncodedState state = startState();
    if ((state & acceptingBit) != 0) {
        end = from;
        return DfaVerdict::Accepted;
    }
    const auto* bytes = reinterpret_cast<const unsigned char*>(text.data());
    const std::uint8_t* classOf = nfa->byteClassOf.data();
    const EncodedState* table = transitions.data();
    for (std::size_t position = from; position < text.size(); ++position) {
        const std::uint8_t byteClass = classOf[bytes[position]];
        EncodedState next = table[static_cast<std::uint32_t>(state & rowMask) + byteClass];
        if (next < 0) {
            next = computeTransition(state, byteClass);
            if (next < 0) {
                return DfaVerdict::GaveUp;
            }
            table = transitions.data();
        }
        state = next;
        if ((state & acceptingBit) != 0) {
            end = position + 1;
            return DfaVerdict::Accepted;
        }
    }
    return DfaVerdict::Rejected;
}

bool LazyDfa::markMatchStarts(std::string_view text, std::size_t from, std::size_t to, std::vector<std::uint64_t>& starts)
{
    beginRun();
    starts.assign((to - from) / 64 + 1, 0);
    EncodedState state = startState();
    std::uint64_t* words = starts.data();
    words[(to - from) / 64] |= static_cast<std::uint64_t>(static_cast<std::uint32_t>(state) >> 30) << ((to - from) % 64);
    const auto* bytes = reinterpret_cast<const unsigned char*>(text.data()) + from;
    const std::uint8_t* classOf = nfa->byteClassOf.data();
    const EncodedState* table = transitions.data();
    std::size_t offset = to - from;
    while (offset > 0) {
        const std::size_t wordStart = (offset - 1) & ~std::size_t{63};
        std::uint64_t acceptedBits = 0;
        while (offset > wordStart) {
            --offset;
            const std::uint8_t byteClass = classOf[bytes[offset]];
            EncodedState next = table[static_cast<std::uint32_t>(state & rowMask) + byteClass];
            if (next < 0) {
                next = computeTransition(state, byteClass);
                if (next < 0) {
                    return false;
                }
                table = transitions.data();
            }
            state = next;
            acceptedBits |= static_cast<std::uint64_t>(static_cast<std::uint32_t>(state) >> 30) << (offset & 63);
            if ((state & deadBit) != 0) {
                offset = 0;
                break;
            }
        }
        words[wordStart / 64] |= acceptedBits;
    }
    return true;
}

LazyDfa::EncodedState LazyDfa::startState()
{
    if (cachedStart == unknownState) {
        pending.assign(1, nfa->start);
        closeOver(pending);
        cachedStart = intern(scratchSet);
    }
    return cachedStart;
}

LazyDfa::EncodedState LazyDfa::computeTransition(EncodedState state, std::uint8_t byteClass)
{
    const unsigned char representative = nfa->representativeOfClass[byteClass];
    const std::size_t row = static_cast<std::size_t>(state & rowMask);
    pending.clear();
    for (const std::uint32_t nfaState : stateSets[row / classCount]) {
        const NfaState& candidate = nfa->states[nfaState];
        if (candidate.kind == NfaStateKind::ConsumeByte && nfa->byteSets[candidate.byteSet].contains(representative)) {
            pending.push_back(candidate.next);
        } else if (candidate.kind == NfaStateKind::ConsumeByteRanges) {
            const ByteRangeTransition* first = nfa->rangeTransitions.data() + candidate.firstRangeTransition;
            const ByteRangeTransition* last = first + candidate.rangeTransitionCount;
            const ByteRangeTransition* found = std::upper_bound(first, last, representative, [](unsigned char byte, const ByteRangeTransition& transition) { return byte < transition.first; });
            if (found != first && std::prev(found)->last >= representative) {
                pending.push_back(std::prev(found)->next);
            }
        }
    }
    if (mode == Mode::Unanchored) {
        pending.push_back(nfa->start);
    }
    closeOver(pending);
    const std::size_t epochBefore = cacheEpoch;
    const EncodedState target = intern(scratchSet);
    if (target != gaveUpState && cacheEpoch == epochBefore) {
        transitions[row + byteClass] = target;
    }
    return target;
}

void LazyDfa::closeOver(std::vector<std::uint32_t>& seeds)
{
    if (++generation == 0) {
        std::ranges::fill(visitedGeneration, 0);
        generation = 1;
    }
    scratchSet.clear();
    while (!seeds.empty()) {
        const std::uint32_t current = seeds.back();
        seeds.pop_back();
        if (visitedGeneration[current] == generation) {
            continue;
        }
        visitedGeneration[current] = generation;
        const NfaState& state = nfa->states[current];
        switch (state.kind) {
        case NfaStateKind::ConsumeByte:
        case NfaStateKind::ConsumeByteRanges:
        case NfaStateKind::Match:
            scratchSet.push_back(current);
            break;
        case NfaStateKind::Split:
            seeds.push_back(state.alternative);
            seeds.push_back(state.next);
            break;
        case NfaStateKind::Epsilon:
            seeds.push_back(state.next);
            break;
        }
    }
    std::ranges::sort(scratchSet);
}

LazyDfa::EncodedState LazyDfa::intern(const std::vector<std::uint32_t>& closedSet)
{
    scratchKey.assign(reinterpret_cast<const char*>(closedSet.data()), closedSet.size() * sizeof(std::uint32_t));
    if (const auto found = stateIndex.find(scratchKey); found != stateIndex.end()) {
        return found->second;
    }
    if (stateSets.size() >= maximumCachedStates || (stateSets.size() + 1) * classCount > maximumCachedTransitions) {
        if (++resetsThisRun > maximumResetsPerRun) {
            return gaveUpState;
        }
        const std::vector<std::uint32_t> kept = closedSet;
        clearCache();
        return intern(kept);
    }
    const bool accepting = std::ranges::any_of(closedSet, [this](std::uint32_t nfaState) { return nfa->states[nfaState].kind == NfaStateKind::Match; });
    const auto encoded = static_cast<EncodedState>(stateSets.size() * classCount) | (accepting ? acceptingBit : 0) | (closedSet.empty() ? deadBit : 0);
    stateSets.push_back(closedSet);
    transitions.resize(transitions.size() + classCount, unknownState);
    stateIndex.emplace(scratchKey, encoded);
    return encoded;
}

void LazyDfa::clearCache()
{
    stateSets.clear();
    transitions.clear();
    stateIndex.clear();
    cachedStart = unknownState;
    ++cacheEpoch;
}

}
