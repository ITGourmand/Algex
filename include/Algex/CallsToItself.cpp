#include "Algex/CallsToItself.hpp"

#include "Algex/CharacterSet.hpp"
#include "Algex/PlaceComparison.hpp"
#include "Algex/RuleForms.hpp"
#include "Algex/WordBeginnings.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

namespace {

// First comes what lets a reading do without the calls. What each call leaves out is decided once all of it is there.
class CallsToItself {
public:
    CallsToItself(const RuleThatCallsItself& ruleOfTheCalls, WrittenPlaces& placesOfTheSteps, ReadingSteps& stepsToLayOut)
        : rule(ruleOfTheCalls)
        , places(placesOfTheSteps)
        , written(stepsToLayOut)
    {
    }

    // What a call at the beginning of the rule would read can be read from there without it. What comes after the call then
    // comes after each end of the rule.
    void goOnAfterEachEnd()
    {
        places.gatherTheStepsFrom(rule.firstPlace);
        const std::vector<StepAt> calls = callsOfUseAmong({rule.firstPlace});
        if (calls.empty()) {
            return;
        }
        const std::vector<PlaceIndex> placesOfTheRule = places.placesReachedFrom(rule.firstPlace);
        const WhatMayCome whatMayComeNext = whatMayComeAfter(calls);
        const PlaceIndex afterTheCalls = placeAfterEach(calls, whatMayComeNext);
        for (const PlaceIndex end : endsAmong(placesOfTheRule)) {
            places.addStepsOf(afterTheCalls, end);
        }
        letComeAfterTheRule(whatMayComeNext.characters.characterSet(), placesOfTheRule);
        callsOfNoUse.insert(calls.begin(), calls.end());
    }

    // When each end of the rule can do all that is done after a call, the call needs no return. If the rule may also end there,
    // the call can read all that is left: the reading may as well start the rule again.
    void startAgainBeforeAnEnd()
    {
        const std::vector<StepAt> calls = callsThatNeedNoReturn();
        std::set<PlaceIndex> placesThatStartAgain;
        for (const StepAt& call : calls) {
            if (mayEndAt(placeAfter(call)) && placesThatStartAgain.insert(call.place).second && call.place != rule.firstPlace) {
                places.addStep(GoOn{rule.firstPlace}, call.place);
            }
        }
        std::ranges::copy_if(calls, std::inserter(callsOfNoUse, callsOfNoUse.end()), [&](const StepAt& call) { return placesThatStartAgain.contains(call.place); });
    }

    [[nodiscard]] WhatCallsLeaveOut whatEachCallLeavesOut() const
    {
        const std::vector<PlaceIndex> placesOfTheRule = places.placesReachedFrom(rule.firstPlace);
        const std::vector<StepAt> firstSteps = stepsOfUseAt(rule.firstPlace);
        const std::vector<StepAt> stepsAfterAnEnd = stepsAfterTheEndsAmong(placesOfTheRule);
        PlaceComparison comparison = comparisonOf(placesOfTheRule);
        WhatCallsLeaveOut leftOutBy;
        for (const StepAt& call : callsOfNoUse) {
            leftOutBy.emplace(call, std::nullopt);
        }
        for (const StepAt& call : callsOfUseAmong(placesOfTheRule)) {
            leftOutBy.emplace(call, whatIsLeftOutBy(call, firstSteps, stepsAfterAnEnd, comparison));
        }
        return leftOutBy;
    }

private:
    // ─── What there is ───────────────────────────────────────────────────────

    [[nodiscard]] static bool endsTheCall(const Step& step) { return std::holds_alternative<EndCall>(step); }

    [[nodiscard]] PlaceIndex placeAfter(const StepAt& call) const { return std::get<CallRule>(places.step(call)).next; }

    [[nodiscard]] std::vector<StepAt> stepsOfUseAt(PlaceIndex place) const
    {
        std::vector<StepAt> steps;
        for (std::size_t rank = 0; rank < places.stepsAt(place).size(); ++rank) {
            if (!callsOfNoUse.contains({place, rank})) {
                steps.push_back({place, rank});
            }
        }
        return steps;
    }

    [[nodiscard]] std::vector<StepAt> callsOfUseAmong(const std::vector<PlaceIndex>& somePlaces) const
    {
        std::vector<StepAt> calls;
        for (const PlaceIndex place : somePlaces) {
            std::ranges::copy_if(stepsOfUseAt(place), std::back_inserter(calls), [&](const StepAt& step) { return rule.isCalledBy(places.step(step)); });
        }
        return calls;
    }

    [[nodiscard]] std::vector<PlaceIndex> endsAmong(const std::vector<PlaceIndex>& somePlaces) const
    {
        std::vector<PlaceIndex> ends;
        std::ranges::copy_if(somePlaces, std::back_inserter(ends), [&](PlaceIndex place) { return std::ranges::any_of(places.stepsAt(place), endsTheCall); });
        return ends;
    }

    [[nodiscard]] bool mayEndAt(PlaceIndex place) const { return !endsAmong(places.placesReachedByGoingOn(place)).empty(); }

    // At the first place, the rule may end before anything is read: what comes then is the beginning of the rule.
    [[nodiscard]] std::vector<StepAt> stepsAfterTheEndsAmong(const std::vector<PlaceIndex>& placesOfTheRule) const
    {
        std::vector<StepAt> steps;
        for (const PlaceIndex end : endsAmong(placesOfTheRule)) {
            if (end != rule.firstPlace) {
                std::ranges::remove_copy_if(stepsOfUseAt(end), std::back_inserter(steps), [&](const StepAt& step) { return endsTheCall(places.step(step)); });
            }
        }
        return steps;
    }

    // The time that it may take follows the size of the rule.
    [[nodiscard]] PlaceComparison comparisonOf(const std::vector<PlaceIndex>& placesOfTheRule) const
    {
        std::size_t stepCount = 0;
        for (const PlaceIndex place : placesOfTheRule) {
            stepCount += places.stepsAt(place).size();
        }
        constexpr std::size_t comparisonsOfASmallRule = 20'000;
        constexpr std::size_t comparisonsForOneStep = 20;
        return {places, rule, callsOfNoUse, comparisonsOfASmallRule + comparisonsForOneStep * stepCount};
    }

    // ─── What comes after the calls at the beginning ─────────────────────────

    // Where the rule counts, its condition is checked before what comes after the calls, and its counts are forgotten.
    [[nodiscard]] PlaceIndex placeAfterEach(const std::vector<StepAt>& calls, const WhatMayCome& whatMayComeNext)
    {
        const PlaceIndex afterTheCalls = places.add();
        for (const StepAt& call : calls) {
            places.addStepsOf(placeAfter(call), afterTheCalls);
        }
        places.gatherTheStepsFrom(afterTheCalls);
        places.removeStepsAt(afterTheCalls, endsTheCall);
        if (!rule.counts) {
            return afterTheCalls;
        }
        written.whatMayCome.push_back(whatMayComeNext);
        return places.addWith(CheckCondition{rule.rule, 0, afterTheCalls, static_cast<std::uint32_t>(written.whatMayCome.size() - 1)});
    }

    [[nodiscard]] WhatMayCome whatMayComeAfter(const std::vector<StepAt>& calls) const
    {
        CharacterSet characters;
        bool mayBeTheEndOfTheCall = false;
        for (const StepAt& call : calls) {
            const WhatMayCome& next = written.whatMayCome[std::get<CallRule>(places.step(call)).whatMayComeNext];
            characters = unionOrEveryCharacter(characters, next.characters.characterSet());
            mayBeTheEndOfTheCall = mayBeTheEndOfTheCall || next.mayBeTheEndOfTheCall;
        }
        return {CharacterTest(std::move(characters)), mayBeTheEndOfTheCall};
    }

    void letComeAfterTheRule(const CharacterSet& characters, const std::vector<PlaceIndex>& placesOfTheRule)
    {
        for (const std::uint32_t index : everyWhatMayComeIn(placesOfTheRule)) {
            WhatMayCome& whatMayCome = written.whatMayCome[index];
            if (whatMayCome.mayBeTheEndOfTheCall) {
                whatMayCome.characters = CharacterTest(unionOrEveryCharacter(whatMayCome.characters.characterSet(), characters));
            }
        }
    }

    [[nodiscard]] std::set<std::uint32_t> everyWhatMayComeIn(const std::vector<PlaceIndex>& placesOfTheRule) const
    {
        std::set<std::uint32_t> found;
        const auto addTheOneOf = [&](const auto& step) {
            using KindOfStep = std::remove_cvref_t<decltype(step)>;
            constexpr bool looksAhead = requires { step.whatMayComeNext; };
            if constexpr (looksAhead && !std::is_same_v<KindOfStep, CallRule>) {
                found.insert(step.whatMayComeNext);
            }
        };
        for (const PlaceIndex place : placesOfTheRule) {
            for (const Step& step : places.stepsAt(place)) {
                std::visit(addTheOneOf, step);
            }
        }
        return found;
    }

    // ─── What the caller can read by itself ──────────────────────────────────

    // Many calls may lead to the same place, which is looked at once.
    [[nodiscard]] std::vector<StepAt> callsThatNeedNoReturn() const
    {
        const std::vector<PlaceIndex> placesOfTheRule = places.placesReachedFrom(rule.firstPlace);
        const std::vector<PlaceIndex> ends = endsAmong(placesOfTheRule);
        PlaceComparison comparison = comparisonOf(placesOfTheRule);
        std::map<PlaceIndex, bool> isWorthAReturn;
        std::vector<StepAt> calls = callsOfUseAmong(placesOfTheRule);
        std::erase_if(calls, [&](const StepAt& call) {
            const auto [answer, isNew] = isWorthAReturn.try_emplace(placeAfter(call), false);
            if (isNew) {
                answer->second = !std::ranges::all_of(ends, [&](PlaceIndex end) { return comparison.canDoAllThat(end, {placeAfter(call)}); });
            }
            return answer->second;
        });
        return calls;
    }

    // Nothing when the caller can do without the call.
    [[nodiscard]] std::optional<StepsLeftOut> whatIsLeftOutBy(const StepAt& call, const std::vector<StepAt>& firstSteps, const std::vector<StepAt>& stepsAfterAnEnd, PlaceComparison& comparison) const
    {
        StepsLeftOut leftOut;
        if (!comparison.hasTimeLeft()) {
            return leftOut;
        }
        const PlaceIndex next = placeAfter(call);
        // The caller has to take the first step itself: to call the rule from the same position would be to make the same call.
        std::ranges::copy_if(firstSteps, std::inserter(leftOut, leftOut.end()), [&](const StepAt& stepAt) {
            const Step& step = places.step(stepAt);
            return !std::holds_alternative<GoOn>(step) && comparison.canFollow(call.place, step, next);
        });
        if (leftOut.size() == firstSteps.size()) {
            return std::nullopt;
        }
        // Once the call may end, it ends when its caller can do the rest.
        std::ranges::copy_if(stepsAfterAnEnd, std::inserter(leftOut, leftOut.end()), [&](const StepAt& stepAt) {
            const Step& step = places.step(stepAt);
            return comparison.canFollow(next, step, next) || comparison.canCallFor(next, step, next);
        });
        return leftOut;
    }

    const RuleThatCallsItself& rule;
    WrittenPlaces& places;
    ReadingSteps& written;
    // The readings that do without them read the same words.
    std::set<StepAt> callsOfNoUse;
};

}

void shortenTheCallsToItselfOf(std::uint32_t calledRule, WrittenPlaces& places, ReadingSteps& written)
{
    const CalledRule& called = written.calledRules[calledRule];
    const RuleThatCallsItself rule{.number = calledRule, .rule = called.rule, .firstPlace = called.firstPlace, .counts = written.countsOfRule[called.rule].somethingIsToBeDoneAtTheEnd()};
    CallsToItself calls(rule, places, written);
    calls.goOnAfterEachEnd();
    calls.startAgainBeforeAnEnd();
    writeTheFormsOf(rule, calls.whatEachCallLeavesOut(), places, written);
}

}
