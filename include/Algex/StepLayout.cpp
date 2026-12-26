#include "Algex/StepLayout.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

namespace {

class StepLayout {
public:
    StepLayout(ReadingSteps writtenRules, const WrittenPlaces& placesOfTheSteps)
        : steps(std::move(writtenRules))
        , everyRule(std::exchange(steps.calledRules, {}))
        , places(placesOfTheSteps)
        , newNumberOfRule(everyRule.size())
        , newNumberOfPlace(placesOfTheSteps.count())
    {
    }

    ReadingSteps layOut()
    {
        std::uint32_t startRule = 0;
        reachRule(startRule);
        for (std::size_t next = 0; next < placesReached.size(); ++next) {
            steps.firstStepOfPlace.push_back(static_cast<std::uint32_t>(steps.steps.size()));
            for (const Step& step : places.stepsAt(placesReached[next])) {
                steps.steps.push_back(withTheNewNumbers(step, steps.ruleOfPlace[next]));
            }
        }
        steps.firstStepOfPlace.push_back(static_cast<std::uint32_t>(steps.steps.size()));
        return std::move(steps);
    }

private:
    [[nodiscard]] Step withTheNewNumbers(Step step, std::uint32_t rule)
    {
        if (CallRule* call = std::get_if<CallRule>(&step)) {
            call->isTheLastStep = places.onlyEndsTheCall(call->next);
            reachRule(call->calledRule);
        }
        forEachPlaceAfter(step, [&](PlaceIndex& place) { reachPlace(place, rule); });
        return step;
    }

    void reachRule(std::uint32_t& rule)
    {
        if (!newNumberOfRule[rule]) {
            newNumberOfRule[rule] = static_cast<std::uint32_t>(steps.calledRules.size());
            steps.calledRules.push_back(everyRule[rule]);
            reachPlace(steps.calledRules.back().firstPlace, *newNumberOfRule[rule]);
        }
        rule = *newNumberOfRule[rule];
    }

    void reachPlace(PlaceIndex& place, std::uint32_t rule)
    {
        const PlaceIndex reached = places.placeReachedFrom(place);
        if (!newNumberOfPlace[reached]) {
            newNumberOfPlace[reached] = static_cast<PlaceIndex>(placesReached.size());
            placesReached.push_back(reached);
            steps.ruleOfPlace.push_back(rule);
        }
        place = *newNumberOfPlace[reached];
    }

    ReadingSteps steps;
    std::vector<CalledRule> everyRule;
    const WrittenPlaces& places;
    std::vector<std::optional<std::uint32_t>> newNumberOfRule;
    std::vector<std::optional<PlaceIndex>> newNumberOfPlace;
    std::vector<PlaceIndex> placesReached;
};

}

ReadingSteps withTheStepsLaidOut(ReadingSteps written, const WrittenPlaces& places)
{
    return StepLayout(std::move(written), places).layOut();
}

}
