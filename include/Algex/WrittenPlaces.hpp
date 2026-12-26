#pragma once

#include "Algex/ReadingSteps.hpp"

#include <compare>
#include <cstddef>
#include <map>
#include <optional>
#include <type_traits>
#include <variant>
#include <vector>

namespace Algex {

// Gives the action every place that the step leads to. It may change them.
template <typename AnyStep, typename Action>
void forEachPlaceAfter(AnyStep& step, const Action& action)
{
    std::visit(
        [&](auto& anyStep) {
            using KindOfStep = std::remove_cvref_t<decltype(anyStep)>;
            if constexpr (!std::is_same_v<KindOfStep, EndCall>) {
                action(anyStep.next);
            }
            if constexpr (std::is_same_v<KindOfStep, CallRule>) {
                action(anyStep.nextAfterTheEmptyWord);
            }
        },
        step);
}

// A step, found by its place and its rank there.
struct StepAt {
    PlaceIndex place = 0;
    std::size_t rank = 0;

    auto operator<=>(const StepAt&) const = default;
};

// The places of the steps while they are written, before they are laid out. A place is added first and gets its steps
// afterwards, since those of a loop lead back to a place that is not complete.
class WrittenPlaces {
public:
    [[nodiscard]] PlaceIndex add();
    [[nodiscard]] PlaceIndex addWith(Step step);
    void addStep(Step step, PlaceIndex place) { stepsOfPlace[place].push_back(step); }
    void replaceStep(const StepAt& step, Step newStep) { stepsOfPlace[step.place][step.rank] = newStep; }
    // Whoever stands at the place may do what is done at the other one. A few steps are copied, which spares going there.
    void addStepsOf(PlaceIndex other, PlaceIndex place);
    // The steps of a place are not copied as long as others may come.
    void setStillWritten(PlaceIndex place, bool isStill) { isStillWritten[place] = isStill; }
    // The place gets the steps of those where a reading comes when it only goes on, and leads there no more.
    void gatherTheStepsFrom(PlaceIndex place);
    // Writes once more every place that a reading may come to from this one. The change gives what each step becomes, told
    // with the places that are copied, or nothing for a step that is left out.
    template <typename Change>
    [[nodiscard]] PlaceIndex addCopyOf(PlaceIndex firstPlace, const Change& change);

    // Tells how many there were.
    template <typename Condition>
    std::size_t removeStepsAt(PlaceIndex place, const Condition& condition)
    {
        return std::erase_if(stepsOfPlace[place], condition);
    }

    [[nodiscard]] std::size_t count() const { return stepsOfPlace.size(); }
    [[nodiscard]] const std::vector<Step>& stepsAt(PlaceIndex place) const { return stepsOfPlace[place]; }
    [[nodiscard]] const Step& step(const StepAt& step) const { return stepsOfPlace[step.place][step.rank]; }
    // Those that a reading comes to when it only goes on, the place itself first: it may do what is done at each of them.
    [[nodiscard]] std::vector<PlaceIndex> placesReachedByGoingOn(PlaceIndex place) const;
    // Those that a reading may come to from the first place of a rule, this one included. The others were added after it.
    [[nodiscard]] std::vector<PlaceIndex> placesReachedFrom(PlaceIndex firstPlace) const;
    // A place where there is nothing to do but to go on is left out of the way.
    [[nodiscard]] PlaceIndex placeReachedFrom(PlaceIndex place) const;
    [[nodiscard]] bool onlyEndsTheCall(PlaceIndex place) const;

private:
    std::vector<std::vector<Step>> stepsOfPlace;
    std::vector<bool> isStillWritten;
};

template <typename Change>
PlaceIndex WrittenPlaces::addCopyOf(PlaceIndex firstPlace, const Change& change)
{
    std::map<PlaceIndex, PlaceIndex> copyOf;
    std::vector<PlaceIndex> toCopy;
    const auto placeOfTheCopyOf = [&](PlaceIndex place) {
        const auto [copy, isNew] = copyOf.try_emplace(place, static_cast<PlaceIndex>(count()));
        if (isNew) {
            static_cast<void>(add());
            toCopy.push_back(place);
        }
        return copy->second;
    };
    const PlaceIndex firstCopy = placeOfTheCopyOf(firstPlace);
    for (std::size_t next = 0; next < toCopy.size(); ++next) {
        const PlaceIndex place = toCopy[next];
        for (std::size_t rank = 0; rank < stepsAt(place).size(); ++rank) {
            if (std::optional<Step> step = change(StepAt{place, rank})) {
                forEachPlaceAfter(*step, [&](PlaceIndex& after) { after = placeOfTheCopyOf(after); });
                addStep(*step, copyOf.at(place));
            }
        }
    }
    return firstCopy;
}

}
