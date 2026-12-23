#pragma once

#include <string>

// The characters that whoever reads a rule or a message does not see.

namespace Algex {

// A character that a terminal obeys instead of showing: U+0000 to U+001F and U+007F to U+009F.
[[nodiscard]] constexpr bool isControlCharacter(char32_t character)
{
    return character < 0x20 || (character >= 0x7F && character < 0xA0);
}

// A character that shows as a blank or as nothing, and that a text gets by accident: copied from a page, typed with a
// key held down, or written by an editor at the start of a file. The joiners and the variation selectors take no room
// either, but emoji and several scripts are written with them on purpose: they are not counted here.
[[nodiscard]] bool isInvisibleCharacter(char32_t character);

// What a message calls an invisible character: "a no-break space (U+00A0)".
[[nodiscard]] std::string describeInvisibleCharacter(char32_t character);

// Neither a control character nor an invisible one.
[[nodiscard]] bool isShownAsItself(char32_t character);

// Writes a character that is not shown as itself the way an expression writes it, \n, \r, \t or \u{A0}, and answers
// true. Writes nothing and answers false for the others.
bool appendEscapeUnlessShownAsItself(std::string& text, char32_t character);

}
