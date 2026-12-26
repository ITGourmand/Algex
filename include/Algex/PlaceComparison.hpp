#pragma once

#include "Algex/Kernel.hpp"
#include "Algex/ReadingSteps.hpp"
#include "Algex/WrittenPlaces.hpp"

#include <compare>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace Algex {

// A rule that calls itself, once its steps are written.
struct RuleThatCallsItself {
    // As CallRule::calledRule.
    std::uint32_t number = 0;
    RuleIndex rule = 0;
    PlaceIndex firstPlace = 0;
    // The readings of a call then do not carry the counts of its caller.
    bool counts = false;

    // The calls that tell the empty word from the others, in turns that are counted, stay as they are.
    [[nodiscard]] bool isCalledBy(const Step& step) const
    {
        const CallRule* call = std::get_if<CallRule>(&step);
        return call != nullptr && call->calledRule == number && call->next == call->nextAfterTheEmptyWord;
    }
};

// Where a reading stands in a rule. Inside a call of the rule to itself, it goes on after the call once the rule ends.
struct Standing {
    PlaceIndex place = 0;
    std::optional<PlaceIndex> afterTheCall = std::nullopt;

    auto operator<=>(const Standing&) const = default;
};

// Tells whether a reading can read by itself, from one place of a rule, all that another one could, up to the end of the
// rule. It can when each step of the other one has a counterpart. A no may also come from a lack of time, or from two
// steps that do the same and are written differently: nothing wrong comes of it.
class PlaceComparison {
public:
    // The other reading never takes the steps of no use.
    PlaceComparison(const WrittenPlaces& placesToCompare, const RuleThatCallsItself& ruleOfThePlaces, const std::set<StepAt>& stepsOfNoUse, std::size_t mostStepsToCompare);

    [[nodiscard]] bool canDoAllThat(PlaceIndex place, const Standing& other);

    // Whether it can take this step of the other one, then do all that the other one does.
    [[nodiscard]] bool canFollow(PlaceIndex place, const Step& otherStep, std::optional<PlaceIndex> afterTheCall);
    // Or whether the call in which the other one takes this step may as well begin here.
    [[nodiscard]] bool canCallFor(PlaceIndex place, const Step& otherStep, PlaceIndex afterTheCall);

    [[nodiscard]] bool hasTimeLeft() const { return stepsLeftToCompare > 0; }

private:
    using Question = std::pair<PlaceIndex, Standing>;

    [[nodiscard]] bool hasACounterpartForEachStepOf(const Standing& other, PlaceIndex place);
    [[nodiscard]] bool areCounterparts(const Step& step, const Step& otherStep, std::optional<PlaceIndex> afterTheCall);
    [[nodiscard]] bool haveTheConditionChecked(const Step& step) const;
    void forgetTheAnswersSince(std::size_t answeredBefore);

    template <typename Condition>
    [[nodiscard]] bool findsAStep(PlaceIndex place, const Condition& condition) const;

    static constexpr int mostNestedQuestions = 120;

    const WrittenPlaces& places;
    const RuleThatCallsItself& rule;
    const std::set<StepAt>& ofNoUse;
    std::size_t stepsLeftToCompare = 0;
    int nestedQuestions = 0;
    // The answer to a question is yes from the moment it is asked until a step without counterpart is found.
    std::map<Question, bool> answers;
    // The questions whose answer is yes, in the order in which they were asked.
    std::vector<Question> answeredByYes;
};

}
