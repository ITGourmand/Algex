#include "Algex/PlaceComparison.hpp"

#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <variant>

namespace Algex {

PlaceComparison::PlaceComparison(const WrittenPlaces& placesToCompare, const RuleThatCallsItself& ruleOfThePlaces, const std::set<StepAt>& stepsOfNoUse, std::size_t mostStepsToCompare)
    : places(placesToCompare)
    , rule(ruleOfThePlaces)
    , ofNoUse(stepsOfNoUse)
    , stepsLeftToCompare(mostStepsToCompare)
{
}

bool PlaceComparison::canDoAllThat(PlaceIndex place, const Standing& other)
{
    if (!other.afterTheCall && place == other.place) {
        return true;
    }
    const Question question{place, other};
    if (const auto known = answers.find(question); known != answers.end()) {
        return known->second;
    }
    if (nestedQuestions == mostNestedQuestions) {
        return false;
    }
    const std::size_t answeredBefore = answeredByYes.size();
    answers.emplace(question, true);
    answeredByYes.push_back(question);
    ++nestedQuestions;
    const bool answer = hasACounterpartForEachStepOf(other, place);
    --nestedQuestions;
    if (!answer) {
        forgetTheAnswersSince(answeredBefore);
        answers.emplace(question, false);
    }
    return answer;
}

bool PlaceComparison::hasACounterpartForEachStepOf(const Standing& other, PlaceIndex place)
{
    if (!other.afterTheCall && std::ranges::contains(places.placesReachedByGoingOn(place), other.place)) {
        return true;
    }
    for (std::size_t rank = 0; rank < places.stepsAt(other.place).size(); ++rank) {
        const Step& otherStep = places.step({other.place, rank});
        const bool hasACounterpart = ofNoUse.contains({other.place, rank}) || canFollow(place, otherStep, other.afterTheCall)
            || (other.afterTheCall && canCallFor(place, otherStep, *other.afterTheCall));
        if (!hasACounterpart) {
            return false;
        }
    }
    return true;
}

bool PlaceComparison::canFollow(PlaceIndex place, const Step& otherStep, std::optional<PlaceIndex> afterTheCall)
{
    if (const GoOn* goOn = std::get_if<GoOn>(&otherStep)) {
        return canDoAllThat(place, {goOn->next, afterTheCall});
    }
    if (afterTheCall && std::holds_alternative<EndCall>(otherStep)) {
        return canDoAllThat(place, {*afterTheCall});
    }
    return findsAStep(place, [&](const Step& step) { return areCounterparts(step, otherStep, afterTheCall); });
}

bool PlaceComparison::canCallFor(PlaceIndex place, const Step& otherStep, PlaceIndex afterTheCall)
{
    const auto isWorthTheCall = [&](const Step& step) { return rule.isCalledBy(step) && canDoAllThat(std::get<CallRule>(step).next, {afterTheCall}); };
    return findsAStep(place, isWorthTheCall) && canFollow(rule.firstPlace, otherStep, std::nullopt);
}

template <typename Condition>
bool PlaceComparison::findsAStep(PlaceIndex place, const Condition& condition) const
{
    return std::ranges::any_of(places.placesReachedByGoingOn(place), [&](PlaceIndex reached) { return std::ranges::any_of(places.stepsAt(reached), condition); });
}

// Where a rule counts, the readings of two places do not carry the same counts, and a call does not carry those of its
// caller. Two steps then go together only when they have the condition of the rule checked. A place is worth itself all the
// same: it is asked about where nothing is counted yet or nothing is counted any more.
bool PlaceComparison::areCounterparts(const Step& step, const Step& otherStep, std::optional<PlaceIndex> afterTheCall)
{
    if (stepsLeftToCompare == 0) {
        return false;
    }
    --stepsLeftToCompare;
    if (rule.counts) {
        return !afterTheCall && step == otherStep && haveTheConditionChecked(step);
    }
    if (step.index() != otherStep.index()) {
        return false;
    }
    if (!afterTheCall && step == otherStep) {
        return true;
    }
    return std::visit(
        Overloaded{
            [&](const ReadCharacter& read) {
                const ReadCharacter& otherRead = std::get<ReadCharacter>(otherStep);
                return read.test == otherRead.test && canDoAllThat(read.next, {otherRead.next, afterTheCall});
            },
            [&](const CallRule& call) {
                const CallRule& otherCall = std::get<CallRule>(otherStep);
                return call.calledRule == otherCall.calledRule && canDoAllThat(call.next, {otherCall.next, afterTheCall})
                    && canDoAllThat(call.nextAfterTheEmptyWord, {otherCall.nextAfterTheEmptyWord, afterTheCall});
            },
            [&](const CheckCondition& check) {
                const CheckCondition& otherCheck = std::get<CheckCondition>(otherStep);
                return check.rule == otherCheck.rule && check.firstCount == otherCheck.firstCount && canDoAllThat(check.next, {otherCheck.next, afterTheCall});
            },
            [](const auto&) { return false; },
        },
        step);
}

bool PlaceComparison::haveTheConditionChecked(const Step& step) const
{
    const CheckCondition* check = std::get_if<CheckCondition>(&step);
    return std::holds_alternative<EndCall>(step) || (check != nullptr && check->rule == rule.rule);
}

// They may rest on a question whose answer is no in the end.
void PlaceComparison::forgetTheAnswersSince(std::size_t answeredBefore)
{
    for (std::size_t index = answeredBefore; index < answeredByYes.size(); ++index) {
        answers.erase(answeredByYes[index]);
    }
    answeredByYes.resize(answeredBefore);
}

}
