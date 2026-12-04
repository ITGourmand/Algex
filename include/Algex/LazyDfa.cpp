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
    StateId state = startState();
    for (const char character : text) {
        state = step(state, static_cast<unsigned char>(character));
        if (state == gaveUpState) {
            return DfaVerdict::GaveUp;
        }
        if ((stateFlags[static_cast<std::size_t>(state)] & deadFlag) != 0) {
            return DfaVerdict::Rejected;
        }
    }
    return (stateFlags[static_cast<std::size_t>(state)] & acceptingFlag) != 0 ? DfaVerdict::Accepted : DfaVerdict::Rejected;
}

DfaVerdict LazyDfa::containsMatch(std::string_view text, std::size_t from)
{
    beginRun();
    StateId state = startState();
    if ((stateFlags[static_cast<std::size_t>(state)] & acceptingFlag) != 0) {
        return DfaVerdict::Accepted;
    }
    for (std::size_t position = from; position < text.size(); ++position) {
        state = step(state, static_cast<unsigned char>(text[position]));
        if (state == gaveUpState) {
            return DfaVerdict::GaveUp;
        }
        if ((stateFlags[static_cast<std::size_t>(state)] & acceptingFlag) != 0) {
            return DfaVerdict::Accepted;
        }
    }
    return DfaVerdict::Rejected;
}

bool LazyDfa::markMatchStarts(std::string_view text, std::size_t from, std::vector<std::uint64_t>& starts)
{
    beginRun();
    starts.assign(text.size() / 64 + 1, 0);
    const auto mark = [&](std::size_t position) { starts[position / 64] |= std::uint64_t{1} << (position % 64); };
    StateId state = startState();
    if ((stateFlags[static_cast<std::size_t>(state)] & acceptingFlag) != 0) {
        mark(text.size());
    }
    for (std::size_t position = text.size(); position-- > from;) {
        state = step(state, static_cast<unsigned char>(text[position]));
        if (state == gaveUpState) {
            return false;
        }
        if ((stateFlags[static_cast<std::size_t>(state)] & acceptingFlag) != 0) {
            mark(position);
        }
    }
    return true;
}

LazyDfa::StateId LazyDfa::startState()
{
    if (cachedStart == unknownState) {
        pending.assign(1, nfa->start);
        closeOver(pending);
        cachedStart = intern(scratchSet);
    }
    return cachedStart;
}

LazyDfa::StateId LazyDfa::step(StateId state, unsigned char byte)
{
    const std::uint8_t byteClass = nfa->byteClassOf[byte];
    const StateId known = transitions[static_cast<std::size_t>(state) * classCount + byteClass];
    return known != unknownState ? known : computeTransition(state, byteClass);
}

LazyDfa::StateId LazyDfa::computeTransition(StateId state, std::uint8_t byteClass)
{
    const unsigned char representative = nfa->representativeOfClass[byteClass];
    pending.clear();
    for (const std::uint32_t nfaState : stateSets[static_cast<std::size_t>(state)]) {
        const NfaState& candidate = nfa->states[nfaState];
        if (candidate.kind == NfaStateKind::ConsumeByte && nfa->byteSets[candidate.byteSet].contains(representative)) {
            pending.push_back(candidate.next);
        }
    }
    if (mode == Mode::Unanchored) {
        pending.push_back(nfa->start);
    }
    closeOver(pending);
    const std::size_t epochBefore = cacheEpoch;
    const StateId target = intern(scratchSet);
    if (target != gaveUpState && cacheEpoch == epochBefore) {
        transitions[static_cast<std::size_t>(state) * classCount + byteClass] = target;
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

LazyDfa::StateId LazyDfa::intern(const std::vector<std::uint32_t>& closedSet)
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
    const auto added = static_cast<StateId>(stateSets.size());
    stateSets.push_back(closedSet);
    const bool accepting = std::ranges::any_of(closedSet, [this](std::uint32_t nfaState) { return nfa->states[nfaState].kind == NfaStateKind::Match; });
    stateFlags.push_back(static_cast<std::uint8_t>((accepting ? acceptingFlag : 0) | (closedSet.empty() ? deadFlag : 0)));
    transitions.resize(transitions.size() + classCount, unknownState);
    stateIndex.emplace(scratchKey, added);
    return added;
}

void LazyDfa::clearCache()
{
    stateSets.clear();
    stateFlags.clear();
    transitions.clear();
    stateIndex.clear();
    cachedStart = unknownState;
    ++cacheEpoch;
}

}
