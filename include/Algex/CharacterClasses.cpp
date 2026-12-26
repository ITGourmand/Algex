#include "Algex/CharacterClasses.hpp"

#include <algorithm>

namespace Algex {

CharacterClasses::CharacterClasses(const std::vector<CharacterSet>& sets)
    : firstCharacters{0, endOfTheWord}
{
    for (const CharacterSet& set : sets) {
        for (const CharacterRange& range : set.ranges()) {
            firstCharacters.push_back(range.first);
            firstCharacters.push_back(range.last + 1);
        }
    }
    std::ranges::sort(firstCharacters);
    const auto repeated = std::ranges::unique(firstCharacters);
    firstCharacters.erase(repeated.begin(), repeated.end());
    for (char32_t character = 0; character < classOfAscii.size(); ++character) {
        classOfAscii[character] = classAmongAll(character);
    }
}

CharacterClass CharacterClasses::classAmongAll(char32_t character) const
{
    const auto firstOfTheNextClass = std::ranges::upper_bound(firstCharacters, character);
    return static_cast<CharacterClass>(firstOfTheNextClass - firstCharacters.begin() - 1);
}

}
