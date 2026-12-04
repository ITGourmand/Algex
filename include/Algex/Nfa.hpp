#pragma once

#include "Algex/Base.hpp"
#include "Algex/ByteSet.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace Algex {

struct CompiledPattern;

enum class NfaStateKind : unsigned char {
    ConsumeByte,
    Split,
    Epsilon,
    Match,
};

struct NfaState {
    NfaStateKind kind = NfaStateKind::Epsilon;
    std::uint32_t byteSet = 0;
    std::uint32_t next = 0;
    std::uint32_t alternative = 0;
};

enum class NfaDirection : unsigned char {
    Forward,
    Reverse,
};

struct Nfa {
    std::vector<NfaState> states;
    std::vector<ByteSet> byteSets;
    std::uint32_t start = 0;
    std::array<std::uint8_t, 256> byteClassOf{};
    std::vector<std::uint8_t> representativeOfClass;
    bool exactForWholeMatch = true;
    bool exactForSearch = true;

    [[nodiscard]] std::size_t byteClassCount() const { return representativeOfClass.size(); }
};

[[nodiscard]] std::optional<Nfa> buildNfa(const CompiledPattern& pattern, NfaDirection direction);

}
