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
    [[nodiscard]] DfaVerdict findEarliestMatchEnd(std::string_view text, std::size_t from, std::size_t& end);
    [[nodiscard]] bool markMatchStarts(std::string_view text, std::size_t from, std::size_t to, std::vector<std::uint64_t>& starts);

private:
    using EncodedState = std::int32_t;

    void beginRun();
    [[nodiscard]] EncodedState startState();
    [[nodiscard]] EncodedState computeTransition(EncodedState state, std::uint8_t byteClass);
    [[nodiscard]] EncodedState intern(const std::vector<std::uint32_t>& closedSet);
    void closeOver(std::vector<std::uint32_t>& seeds);
    void clearCache();

    static constexpr EncodedState unknownState = -1;
    static constexpr EncodedState gaveUpState = -2;
    static constexpr EncodedState acceptingBit = EncodedState{1} << 30;
    static constexpr EncodedState deadBit = EncodedState{1} << 29;
    static constexpr EncodedState rowMask = deadBit - 1;

    const Nfa* nfa;
    Mode mode;
    std::size_t classCount;
    std::vector<std::vector<std::uint32_t>> stateSets;
    std::vector<EncodedState> transitions;
    std::unordered_map<std::string, EncodedState> stateIndex;
    EncodedState cachedStart = unknownState;
    std::vector<std::uint32_t> visitedGeneration;
    std::uint32_t generation = 0;
    std::vector<std::uint32_t> pending;
    std::vector<std::uint32_t> scratchSet;
    std::string scratchKey;
    std::size_t resetsThisRun = 0;
    std::size_t cacheEpoch = 0;
};

}
