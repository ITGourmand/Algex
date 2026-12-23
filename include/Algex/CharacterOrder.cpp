#include "Algex/CharacterOrder.hpp"

#include <algorithm>
#include <stdexcept>

namespace Algex {

namespace {

// Every character of the alphabet, once.
constexpr CharacterRange alphabetInOrder[] = {
    {U'a', U'z'},
    {U'A', U'Z'},
    {U'0', U'9'},
    {U'!', U'/'},
    {U':', U'@'},
    {U'[', U'`'},
    {U'{', U'~'},
    {U' ', U' '},
    {0x00A1, 0xD7FF},
    {0xE000, 0x10FFFF},
    {0x0000, 0x001F},
    {0x007F, 0x00A0},
};

constexpr char32_t sizeOf(const CharacterRange& range)
{
    return range.last - range.first + 1;
}

}

char32_t characterAtPlace(char32_t place)
{
    char32_t firstPlace = 0;
    for (const CharacterRange& range : alphabetInOrder) {
        if (place - firstPlace < sizeOf(range)) {
            return range.first + (place - firstPlace);
        }
        firstPlace += sizeOf(range);
    }
    throw std::out_of_range("Algex: the alphabet has no character at this place");
}

std::u32string firstPlacesOf(const CharacterSet& characters, std::size_t mostPlaces)
{
    std::u32string places;
    char32_t firstPlace = 0;
    for (const CharacterRange& range : alphabetInOrder) {
        for (const CharacterRange& ofTheSet : characters.ranges()) {
            const char32_t last = std::min(range.last, ofTheSet.last);
            for (char32_t character = std::max(range.first, ofTheSet.first); character <= last && places.size() < mostPlaces; ++character) {
                places.push_back(firstPlace + (character - range.first));
            }
        }
        firstPlace += sizeOf(range);
    }
    return places;
}

}
