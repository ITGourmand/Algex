#include "Algex/CharacterClasses.hpp"
#include "Algex/CharacterSet.hpp"
#include "tools/PatternTesting.hpp"
#include "tools/Testing.hpp"

#include <algorithm>
#include <format>
#include <vector>

using namespace Algex;
using PatternTesting::RepeatableRandom;
using Testing::expectTrue;

TEST_CASE(charactersBetweenTwoBordersAreOneClass)
{
    const CharacterClasses classes({CharacterSet::ofRange(U'a', U'z'), CharacterSet::ofRange(U'm', U'p'), CharacterSet::ofCharacter(U'\u00E9')});
    const auto areOne = [&](char32_t first, char32_t second) { return classes.classOf(first) == classes.classOf(second); };
    expectTrue(areOne(U'a', U'l') && areOne(U'm', U'p') && areOne(U'q', U'z') && areOne(0, U'`') && areOne(U'{', U'\u00E8') && areOne(U'\u00EA', 0x10FFFF), "no border lies between them");
    expectTrue(!areOne(U'`', U'a') && !areOne(U'l', U'm') && !areOne(U'p', U'q') && !areOne(U'z', U'{'), "a border of a set of ASCII lies between them");
    expectTrue(!areOne(U'\u00E8', U'\u00E9') && !areOne(U'\u00E9', U'\u00EA'), "a set of one character has a class of its own");
}

TEST_CASE(endOfTheWordIsAClassOfItsOwn)
{
    const std::vector<std::vector<CharacterSet>> everySets{{}, {CharacterSet::none()}, {CharacterSet::everyCharacter()}, {CharacterSet::ofCharacter(0x10FFFF)}, {CharacterSet::asciiDigits()}};
    for (const std::vector<CharacterSet>& sets : everySets) {
        const CharacterClasses classes(sets);
        const CharacterClass end = classes.classOf(endOfTheWord);
        expectTrue(classes.classOf(0) != end && classes.classOf(U'5') != end && classes.classOf(0x10FFFF) != end, "no character is taken for the end");
        expectTrue(classes.firstCharacterOf(end) == endOfTheWord, "and the end is found again from its class");
    }
}

// What is known of the first character of a class is known of the others.
TEST_CASE(charactersOfOneClassAreInTheSameSets)
{
    RepeatableRandom random(26122026);
    const auto someCharacter = [&] { return random.oneTimeIn(2) ? random.below(200) : random.oneTimeIn(2) ? 0xD700 + random.below(0x1000) : random.below(0x110000); };
    for (int trial = 0; trial < 200; ++trial) {
        std::vector<CharacterSet> sets;
        for (int set = random.between(0, 5); set > 0; --set) {
            std::vector<CharacterRange> ranges;
            for (int range = random.between(0, 4); range > 0; --range) {
                const char32_t first = someCharacter();
                ranges.push_back({first, first + random.below(300)});
            }
            sets.push_back(CharacterSet::ofRanges(ranges));
        }
        const CharacterClasses classes(sets);
        for (int question = 0; question < 100; ++question) {
            const char32_t character = someCharacter();
            const char32_t first = classes.firstCharacterOf(classes.classOf(character));
            expectTrue(first <= character && std::ranges::all_of(sets, [&](const CharacterSet& set) { return set.contains(first) == set.contains(character); }),
                std::format("U+{:04X} and U+{:04X}", static_cast<unsigned>(first), static_cast<unsigned>(character)));
        }
    }
}
