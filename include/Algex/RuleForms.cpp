#include "Algex/RuleForms.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

namespace {

class RuleForms {
public:
    RuleForms(const RuleThatCallsItself& ruleToWrite, const WhatCallsLeaveOut& whatCallsLeaveOut, WrittenPlaces& placesOfTheSteps, ReadingSteps& stepsToLayOut)
        : rule(ruleToWrite)
        , leftOutBy(whatCallsLeaveOut)
        , places(placesOfTheSteps)
        , written(stepsToLayOut)
    {
    }

    // The first form is the whole rule. More of them are found while they are written.
    void writeOneForEachKindOfCall()
    {
        numberOfForm.emplace(StepsLeftOut(), rule.number);
        formsToWrite.emplace_back();
        for (std::size_t next = 0; next < formsToWrite.size(); ++next) {
            const StepsLeftOut leftOut = formsToWrite[next];
            const PlaceIndex firstPlace = placeOfTheRuleWithout(leftOut);
            written.calledRules[numberOfForm.at(leftOut)].firstPlace = firstPlace;
        }
    }

private:
    [[nodiscard]] PlaceIndex placeOfTheRuleWithout(const StepsLeftOut& leftOut)
    {
        std::optional<Step> lastCall;
        return places.addCopyOf(rule.firstPlace, [&](const StepAt& step) {
            if (leftOut.contains(step)) {
                return std::optional<Step>();
            }
            if (places.step(step) != Step(GoOn{rule.firstPlace})) {
                return whatIsLeftOf(step);
            }
            if (!lastCall) {
                lastCall = callThatStartsAgainWithout(leftOut);
            }
            return lastCall;
        });
    }

    [[nodiscard]] std::optional<Step> whatIsLeftOf(const StepAt& step)
    {
        const auto call = leftOutBy.find(step);
        if (call == leftOutBy.end()) {
            return places.step(step);
        }
        if (!call->second) {
            return std::nullopt;
        }
        CallRule callOfAForm = std::get<CallRule>(places.step(step));
        callOfAForm.calledRule = numberOfTheRuleWithout(*call->second);
        return callOfAForm;
    }

    // The beginning of the rule is read in whole.
    [[nodiscard]] Step callThatStartsAgainWithout(StepsLeftOut leftOut)
    {
        std::erase_if(leftOut, [&](const StepAt& step) { return step.place == rule.firstPlace; });
        const PlaceIndex end = places.addWith(EndCall{rule.rule});
        return CallRule{.calledRule = numberOfTheRuleWithout(leftOut), .next = end, .nextAfterTheEmptyWord = end};
    }

    // When the places are too many, the whole rule is called: it reads all that its other forms do.
    [[nodiscard]] std::uint32_t numberOfTheRuleWithout(const StepsLeftOut& leftOut)
    {
        constexpr std::size_t mostPlaces = 200'000;
        if (const auto known = numberOfForm.find(leftOut); known != numberOfForm.end()) {
            return known->second;
        }
        if (places.count() > mostPlaces) {
            return rule.number;
        }
        const std::uint32_t newNumber = static_cast<std::uint32_t>(written.calledRules.size());
        written.calledRules.push_back(written.calledRules[rule.number]);
        formsToWrite.push_back(leftOut);
        return numberOfForm.emplace(leftOut, newNumber).first->second;
    }

    const RuleThatCallsItself& rule;
    const WhatCallsLeaveOut& leftOutBy;
    WrittenPlaces& places;
    ReadingSteps& written;

    // As CallRule::calledRule.
    std::map<StepsLeftOut, std::uint32_t> numberOfForm;
    std::vector<StepsLeftOut> formsToWrite;
};

}

void writeTheFormsOf(const RuleThatCallsItself& rule, const WhatCallsLeaveOut& leftOutBy, WrittenPlaces& places, ReadingSteps& written)
{
    RuleForms(rule, leftOutBy, places, written).writeOneForEachKindOfCall();
}

}
