#include "Algex/WrittenPlaces.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <set>
#include <utility>

namespace Algex {

PlaceIndex WrittenPlaces::add()
{
    stepsOfPlace.emplace_back();
    isStillWritten.push_back(false);
    return static_cast<PlaceIndex>(stepsOfPlace.size() - 1);
}

PlaceIndex WrittenPlaces::addWith(Step step)
{
    const PlaceIndex place = add();
    addStep(step, place);
    return place;
}

void WrittenPlaces::addStepsOf(PlaceIndex other, PlaceIndex place)
{
    constexpr std::size_t fewSteps = 16;
    if (other == place) {
        return;
    }
    if (isStillWritten[other] || stepsOfPlace[other].size() > fewSteps) {
        addStep(GoOn{other}, place);
        return;
    }
    const std::vector<Step> steps = stepsOfPlace[other];
    stepsOfPlace[place].insert(stepsOfPlace[place].end(), steps.begin(), steps.end());
}

void WrittenPlaces::gatherTheStepsFrom(PlaceIndex place)
{
    std::vector<Step> steps;
    for (const PlaceIndex reached : placesReachedByGoingOn(place)) {
        std::ranges::remove_copy_if(stepsOfPlace[reached], std::back_inserter(steps), [](const Step& step) { return std::holds_alternative<GoOn>(step); });
    }
    stepsOfPlace[place] = std::move(steps);
}

std::vector<PlaceIndex> WrittenPlaces::placesReachedByGoingOn(PlaceIndex place) const
{
    std::vector<PlaceIndex> reached{place};
    std::set<PlaceIndex> isReached{place};
    for (std::size_t next = 0; next < reached.size(); ++next) {
        for (const Step& step : stepsOfPlace[reached[next]]) {
            if (const GoOn* goOn = std::get_if<GoOn>(&step); goOn != nullptr && isReached.insert(goOn->next).second) {
                reached.push_back(goOn->next);
            }
        }
    }
    return reached;
}

std::vector<PlaceIndex> WrittenPlaces::placesReachedFrom(PlaceIndex firstPlace) const
{
    // Those of a rule were written one after the other: this is as long as the rule, and not as the pattern.
    std::vector<bool> isReached;
    std::vector<PlaceIndex> reached;
    const auto reach = [&](PlaceIndex place) {
        const std::size_t rank = place - firstPlace;
        isReached.resize(std::max(isReached.size(), rank + 1));
        if (!isReached[rank]) {
            isReached[rank] = true;
            reached.push_back(place);
        }
    };
    reach(firstPlace);
    for (std::size_t next = 0; next < reached.size(); ++next) {
        for (const Step& step : stepsOfPlace[reached[next]]) {
            forEachPlaceAfter(step, reach);
        }
    }
    return reached;
}

PlaceIndex WrittenPlaces::placeReachedFrom(PlaceIndex place) const
{
    constexpr int mostPlacesLeftOut = 100;
    for (int leftOut = 0; leftOut < mostPlacesLeftOut && stepsOfPlace[place].size() == 1; ++leftOut) {
        const GoOn* goOn = std::get_if<GoOn>(&stepsOfPlace[place].front());
        if (goOn == nullptr) {
            break;
        }
        place = goOn->next;
    }
    return place;
}

bool WrittenPlaces::onlyEndsTheCall(PlaceIndex place) const
{
    const std::vector<Step>& steps = stepsOfPlace[placeReachedFrom(place)];
    return steps.size() == 1 && std::holds_alternative<EndCall>(steps.front());
}

}
