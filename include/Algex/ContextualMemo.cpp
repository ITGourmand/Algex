#include "Algex/ContextualMemo.hpp"

#include <algorithm>

namespace Algex {

void ContextualMemo::clear()
{
    storedKeys.clear();
    slots.assign(1024, 0);
    entryCount = 0;
}

bool ContextualMemo::insertOrFind(std::span<const std::uint64_t> key)
{
    if (slots.empty()) {
        clear();
    }
    const std::size_t mask = slots.size() - 1;
    for (std::size_t slot = hashOf(key) & mask;; slot = (slot + 1) & mask) {
        const std::uint32_t stored = slots[slot];
        if (stored == 0) {
            if (storedKeys.size() + key.size() + 1 > maximumStoredWords) {
                return false;
            }
            slots[slot] = static_cast<std::uint32_t>(storedKeys.size() + 1);
            storedKeys.push_back(key.size());
            storedKeys.insert(storedKeys.end(), key.begin(), key.end());
            if (++entryCount * 2 > slots.size()) {
                grow();
            }
            return false;
        }
        if (storedKeyEquals(stored - 1, key)) {
            return true;
        }
    }
}

std::uint64_t ContextualMemo::hashOf(std::span<const std::uint64_t> key)
{
    std::uint64_t hash = 0x9E3779B97F4A7C15ULL ^ key.size();
    for (const std::uint64_t word : key) {
        hash ^= word + 0x9E3779B97F4A7C15ULL + (hash << 6) + (hash >> 2);
        hash *= 0xBF58476D1CE4E5B9ULL;
        hash ^= hash >> 31;
    }
    return hash;
}

bool ContextualMemo::storedKeyEquals(std::uint32_t offset, std::span<const std::uint64_t> key) const
{
    if (storedKeys[offset] != key.size()) {
        return false;
    }
    return std::ranges::equal(std::span(storedKeys).subspan(offset + 1, key.size()), key);
}

void ContextualMemo::grow()
{
    std::vector<std::uint32_t> previous(slots.size() * 2, 0);
    previous.swap(slots);
    const std::size_t mask = slots.size() - 1;
    for (const std::uint32_t stored : previous) {
        if (stored == 0) {
            continue;
        }
        const std::uint32_t offset = stored - 1;
        const auto key = std::span(storedKeys).subspan(offset + 1, storedKeys[offset]);
        std::size_t slot = hashOf(key) & mask;
        while (slots[slot] != 0) {
            slot = (slot + 1) & mask;
        }
        slots[slot] = stored;
    }
}

}
