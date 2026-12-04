#pragma once

#include "Algex/Nfa.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Algex {

enum class DfaVerdict : unsigned char {
    Accepted,
    Rejected,
    GaveUp,
};

class LazyDfa {
public:
    enum class Mode : unsigned char {
        Anchored,
        Unanchored,
    };

    LazyDfa(const Nfa& nfa, Mode mode);

    [[nodiscard]] DfaVerdict matchesWhole(std::string_view text);
    [[nodiscard]] DfaVerdict containsMatch(std::string_view text, std::size_t from);
    [[nodiscard]] bool markMatchStarts(std::string_view text, std::size_t from, std::vector<std::uint64_t>& starts);

private:
    using StateId = std::int32_t;

    void beginRun();
    [[nodiscard]] StateId startState();
    [[nodiscard]] StateId step(StateId state, unsigned char byte);
    [[nodiscard]] StateId computeTransition(StateId state, std::uint8_t byteClass);
    [[nodiscard]] StateId intern(const std::vector<std::uint32_t>& closedSet);
    void closeOver(std::vector<std::uint32_t>& seeds);
    void clearCache();

    static constexpr StateId unknownState = -1;
    static constexpr StateId gaveUpState = -2;
    static constexpr std::uint8_t acceptingFlag = 1;
    static constexpr std::uint8_t deadFlag = 2;

    const Nfa* nfa;
    Mode mode;
    std::size_t classCount;
    std::vector<std::vector<std::uint32_t>> stateSets;
    std::vector<std::uint8_t> stateFlags;
    std::vector<StateId> transitions;
    std::unordered_map<std::string, StateId> stateIndex;
    StateId cachedStart = unknownState;
    std::vector<std::uint32_t> visitedGeneration;
    std::uint32_t generation = 0;
    std::vector<std::uint32_t> pending;
    std::vector<std::uint32_t> scratchSet;
    std::string scratchKey;
    std::size_t resetsThisRun = 0;
    std::size_t cacheEpoch = 0;
};

}
