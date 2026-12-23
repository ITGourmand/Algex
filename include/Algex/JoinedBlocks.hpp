#pragma once

#include "Algex/Kernel.hpp"

namespace Algex {

enum class BlocksToJoin : unsigned char {
    EveryOne,
    // Those whose variables count nothing else. They can share any number of turns: when the condition of the rule fails
    // once they are joined, it fails however the word is shared between them.
    CountedApart,
};

// The same languages, with fewer ways to read a word. a{n}a{m} matches what a{t} does under the condition t == n + m,
// where no block counts n and m any more: the word gives one number, where it gave every way to share it between the two
// blocks, and the solver finds whether one of these ways satisfies the condition. Blocks stay apart when their turns are
// not counted to the end, and when sharing them takes the solver many steps.
[[nodiscard]] KernelPattern withNeighbouringBlocksJoined(KernelPattern pattern, BlocksToJoin blocksToJoin = BlocksToJoin::EveryOne);

}
