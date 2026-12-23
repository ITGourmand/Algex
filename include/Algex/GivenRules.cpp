#include "Algex/GivenRules.hpp"

#include "Algex/SharedRule.hpp"

#include <algorithm>

namespace Algex {

namespace {

// Up to this many places, looking at each of them costs no more than keeping a table: measured, finding a rule takes
// about 50 ns either way at this size.
constexpr std::size_t mostPlacesLookedAtOneByOne = 128;

}

std::optional<std::size_t> GivenRules::placeOf(const SharedRule& rule)
{
    if (rulesInTheirPlaces.size() <= mostPlacesLookedAtOneByOne) {
        const auto found = std::ranges::find(rulesInTheirPlaces, &rule);
        return found == rulesInTheirPlaces.end() ? std::nullopt : std::optional<std::size_t>(found - rulesInTheirPlaces.begin());
    }
    if (!everyPlaceIsRemembered()) {
        rememberThePlaceOfEachRule();
    }
    const auto found = placeOfEachRuleWhenMany.find(&rule);
    return found == placeOfEachRuleWhenMany.end() ? std::nullopt : std::optional<std::size_t>(found->second);
}

void GivenRules::rememberThePlaceOfEachRule()
{
    placeOfEachRuleWhenMany.clear();
    for (std::size_t place = 0; place < rulesInTheirPlaces.size(); ++place) {
        if (rulesInTheirPlaces[place] != nullptr) {
            placeOfEachRuleWhenMany.emplace(rulesInTheirPlaces[place], place);
        }
    }
}

void GivenRules::add(SharedRule& rule)
{
    if (placeOf(rule)) {
        return;
    }
    rulesInTheirPlaces.push_back(&rule);
    if (!placeOfEachRuleWhenMany.empty()) {
        placeOfEachRuleWhenMany.emplace(&rule, rulesInTheirPlaces.size() - 1);
    }
}

std::size_t GivenRules::remove(const SharedRule& rule)
{
    const std::optional<std::size_t> place = placeOf(rule);
    if (!place) {
        return 0;
    }
    emptyThePlace(*place);
    closeUpTheEmptyPlacesWhenTheyAreMany();
    return 1;
}

std::size_t GivenRules::removeThoseNamed(std::string_view name)
{
    std::size_t removedCount = 0;
    for (std::size_t place = 0; place < rulesInTheirPlaces.size(); ++place) {
        if (rulesInTheirPlaces[place] != nullptr && rulesInTheirPlaces[place]->texts.name == name) {
            emptyThePlace(place);
            ++removedCount;
        }
    }
    closeUpTheEmptyPlacesWhenTheyAreMany();
    return removedCount;
}

void GivenRules::emptyThePlace(std::size_t place)
{
    placeOfEachRuleWhenMany.erase(rulesInTheirPlaces[place]);
    rulesInTheirPlaces[place] = nullptr;
    ++emptyPlaceCount;
}

// The places keep their numbers until then; what is remembered of them is forgotten with the numbers.
void GivenRules::closeUpTheEmptyPlacesWhenTheyAreMany()
{
    if (2 * emptyPlaceCount <= rulesInTheirPlaces.size()) {
        return;
    }
    std::erase(rulesInTheirPlaces, nullptr);
    emptyPlaceCount = 0;
    placeOfEachRuleWhenMany.clear();
}

}
