#include "Algex/RegularRules.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <variant>
#include <vector>

namespace Algex {

namespace {

class RegularRules {
public:
    RegularRules(const ReadingSteps& writtenSteps, std::size_t mostStepsOfOneCopy, WrittenPlaces& placesOfTheSteps)
        : written(writtenSteps)
        , mostStepsOfACopy(mostStepsOfOneCopy)
        , places(placesOfTheSteps)
        , knownOfRule(writtenSteps.calledRules.size())
    {
        for (std::uint32_t rule = 0; rule < knownOfRule.size(); ++rule) {
            lookInto(rule);
        }
    }

    void writeThemInThePlaceOfTheirCalls()
    {
        while (!regularRules.empty()) {
            const std::uint32_t rule = regularRules.back();
            regularRules.pop_back();
            if (knownOfRule[rule].stepCount <= mostStepsOfACopy) {
                writeInThePlaceOfItsCalls(rule);
            }
        }
    }

private:
    struct CallOfARule {
        StepAt step;
        std::uint32_t caller = 0;
    };

    struct KnownOfARule {
        std::size_t stepCount = 0;
        // Those that do more than read characters. A rule without any is regular.
        std::size_t otherSteps = 0;
        // From the other rules.
        std::vector<CallOfARule> calls;
    };

    void lookInto(std::uint32_t rule)
    {
        KnownOfARule& known = knownOfRule[rule];
        for (const PlaceIndex place : places.placesReachedFrom(written.calledRules[rule].firstPlace)) {
            for (std::size_t rank = 0; rank < places.stepsAt(place).size(); ++rank) {
                const Step& step = places.step({place, rank});
                ++known.stepCount;
                if (!onlyReadsCharacters(step, rule)) {
                    ++known.otherSteps;
                }
                if (const CallRule* call = std::get_if<CallRule>(&step); call != nullptr && call->calledRule != rule && call->next == call->nextAfterTheEmptyWord) {
                    knownOfRule[call->calledRule].calls.push_back({{place, rank}, rule});
                }
            }
        }
        if (known.otherSteps == 0) {
            regularRules.push_back(rule);
        }
    }

    [[nodiscard]] bool onlyReadsCharacters(const Step& step, std::uint32_t rule) const
    {
        const bool endsTheRule = std::holds_alternative<EndCall>(step) || startsAgain(step, rule);
        return std::holds_alternative<ReadCharacter>(step) || std::holds_alternative<GoOn>(step) || (endsTheRule && !hasAConditionToCheck(rule));
    }

    [[nodiscard]] bool hasAConditionToCheck(std::uint32_t rule) const { return written.countsOfRule[written.calledRules[rule].rule].conditionIsToBeChecked(); }

    // A rule that calls itself last goes back to its beginning.
    [[nodiscard]] bool startsAgain(const Step& step, std::uint32_t rule) const
    {
        const CallRule* call = std::get_if<CallRule>(&step);
        return call != nullptr && call->calledRule == rule && places.onlyEndsTheCall(call->next) && places.onlyEndsTheCall(call->nextAfterTheEmptyWord);
    }

    void writeInThePlaceOfItsCalls(std::uint32_t rule)
    {
        std::map<PlaceIndex, PlaceIndex> copyBefore;
        for (const CallOfARule& call : knownOfRule[rule].calls) {
            const PlaceIndex next = std::get<CallRule>(places.step(call.step)).next;
            KnownOfARule& caller = knownOfRule[call.caller];
            if (!copyBefore.contains(next)) {
                copyBefore.emplace(next, placeOfACopyBefore(next, rule));
                caller.stepCount += knownOfRule[rule].stepCount;
            }
            places.replaceStep(call.step, GoOn{copyBefore.at(next)});
            if (--caller.otherSteps == 0) {
                regularRules.push_back(call.caller);
            }
        }
    }

    [[nodiscard]] PlaceIndex placeOfACopyBefore(PlaceIndex next, std::uint32_t rule)
    {
        const PlaceIndex firstPlaceOfTheRule = written.calledRules[rule].firstPlace;
        const PlaceIndex firstPlace = places.addCopyOf(firstPlaceOfTheRule, [&](const StepAt& stepAt) -> std::optional<Step> {
            const Step& step = places.step(stepAt);
            if (startsAgain(step, rule)) {
                return GoOn{firstPlaceOfTheRule};
            }
            return step;
        });
        for (PlaceIndex place = firstPlace; place < places.count(); ++place) {
            if (places.removeStepsAt(place, [](const Step& step) { return std::holds_alternative<EndCall>(step); }) > 0) {
                places.addStep(GoOn{next}, place);
            }
        }
        return firstPlace;
    }

    const ReadingSteps& written;
    std::size_t mostStepsOfACopy = 0;
    WrittenPlaces& places;
    std::vector<KnownOfARule> knownOfRule;
    std::vector<std::uint32_t> regularRules;
};

}

void writeTheRegularRulesInThePlaceOfTheirCalls(const ReadingSteps& written, std::size_t mostStepsOfACopy, WrittenPlaces& places)
{
    RegularRules(written, mostStepsOfACopy, places).writeThemInThePlaceOfTheirCalls();
}

}
