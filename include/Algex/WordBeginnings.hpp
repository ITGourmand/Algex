#pragma once

#include "Algex/CharacterSet.hpp"
#include "Algex/Kernel.hpp"

#include <span>
#include <vector>

namespace Algex {

// What the words of a rule or of an expression may begin with.
struct WordBeginning {
    CharacterSet characters;
    bool mayBeTheEmptyWord = false;

    bool operator==(const WordBeginning&) const = default;
};

// A set of characters in so many pieces that it costs more to look at than it spares counts as every character.
[[nodiscard]] CharacterSet unionOrEveryCharacter(const CharacterSet& first, const CharacterSet& second);
[[nodiscard]] WordBeginning beginningOfEither(const WordBeginning& first, const WordBeginning& second);

// They leave no word out, and they may announce words that do not exist: a condition is asked about one variable at a
// time, and it is not looked at beyond the turns that it allows.
struct WordBeginnings {
    std::vector<WordBeginning> ofRule;
    std::vector<WordBeginning> ofExpression;

    // Of the words that these expressions read one after the other.
    [[nodiscard]] WordBeginning ofTheSequence(std::span<const ExpressionIndex> parts) const;
};

// The beginnings in the rules that the start rule reaches. The pattern must be well-formed.
[[nodiscard]] WordBeginnings wordBeginningsOf(const KernelPattern& pattern, RuleIndex startRule);

}
