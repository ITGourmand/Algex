#pragma once

#include "Algex/CharacterSet.hpp"

#include <cstddef>
#include <string>

namespace Algex {

// The order in which examples take the characters: the ones that are easy to read come first. They are a to z, A to Z,
// 0 to 9, the other visible characters of ASCII, the space, then every other character by its number, the control
// characters and the no-break space (U+0000 to U+001F, U+007F to U+00A0) being the last ones.
// The place of a character in that order is a number too, from 0 up: words written with places instead of characters
// compare in that order.
[[nodiscard]] char32_t characterAtPlace(char32_t place);

// The places of the first characters of the set, as many as asked, or all of them when it has fewer.
[[nodiscard]] std::u32string firstPlacesOf(const CharacterSet& characters, std::size_t mostPlaces);

// How many characters come before every one that ASCII does not have.
inline constexpr std::size_t visibleAsciiCharacterCount = 95;

}
