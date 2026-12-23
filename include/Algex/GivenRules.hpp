#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Algex {

struct SharedRule;

// The rules that a rule was given, in the order it was given them, each of them once.
// Removing a rule empties its place, and the places are closed up once more than half of them are empty: removing a
// rule costs no more than giving one, and the rules that remain keep their order.
class GivenRules {
public:
    // Adds nothing when the rule is already there.
    void add(SharedRule& rule);
    // Both answer how many rules were removed.
    std::size_t remove(const SharedRule& rule);
    std::size_t removeThoseNamed(std::string_view name);

    // An empty place holds a null pointer.
    [[nodiscard]] std::span<SharedRule* const> places() const { return rulesInTheirPlaces; }

private:
    [[nodiscard]] std::optional<std::size_t> placeOf(const SharedRule& rule);
    [[nodiscard]] bool everyPlaceIsRemembered() const { return placeOfEachRuleWhenMany.size() == rulesInTheirPlaces.size() - emptyPlaceCount; }
    void rememberThePlaceOfEachRule();
    void emptyThePlace(std::size_t place);
    void closeUpTheEmptyPlacesWhenTheyAreMany();

    std::vector<SharedRule*> rulesInTheirPlaces;
    std::size_t emptyPlaceCount = 0;
    // To find a rule without looking at each place, once the places are many: empty until then.
    std::unordered_map<const SharedRule*, std::size_t> placeOfEachRuleWhenMany;
};

}
