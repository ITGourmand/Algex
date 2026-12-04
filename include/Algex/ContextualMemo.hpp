#pragma once

#include <cstdint>
#include <span>
#include <vector>

namespace Algex {

class ContextualMemo {
public:
    void clear();
    [[nodiscard]] bool insertOrFind(std::span<const std::uint64_t> key);

private:
    [[nodiscard]] static std::uint64_t hashOf(std::span<const std::uint64_t> key);
    [[nodiscard]] bool storedKeyEquals(std::uint32_t offset, std::span<const std::uint64_t> key) const;
    void grow();

    static constexpr std::size_t maximumStoredWords = std::size_t{1} << 24;

    std::vector<std::uint64_t> storedKeys;
    std::vector<std::uint32_t> slots;
    std::size_t entryCount = 0;
};

}
