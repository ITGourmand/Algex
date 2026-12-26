#include "Algex/ConditionAnswers.hpp"

#include "Algex/KnownRemainders.hpp"

#include <algorithm>
#include <cstddef>
#include <stdexcept>

namespace Algex {

ConditionAnswers::ConditionAnswers(const KernelPattern& kernelPattern, Integer maximumStepsOfOneQuestion, Integer maximumStepsOfEveryQuestion)
    : pattern(kernelPattern)
    , maximumStepsOfOne(maximumStepsOfOneQuestion)
    , maximumStepsOfAll(maximumStepsOfEveryQuestion)
{
}

bool ConditionAnswers::conditionHoldsSomewhereIn(const ValuationBox& box, RuleIndex rule)
{
    if (const std::optional<bool> answer = answerByCalculation(box, rule)) {
        return *answer;
    }
    const Question question = questionAbout(box, rule);
    const auto known = answers.find(question);
    if (known != answers.end()) {
        return known->second;
    }
    const bool answer = askTheSolver(box, rule);
    makeRoomFor(question);
    answers.insert({question, answer});
    return answer;
}

std::optional<bool> ConditionAnswers::answerWithinReach(const ValuationBox& box, RuleIndex rule)
{
    if (stepCount >= maximumStepsOfAll || (!questionsBeyondTheSolver.empty() && questionsBeyondTheSolver.contains(questionAbout(box, rule)))) {
        return std::nullopt;
    }
    try {
        return conditionHoldsSomewhereIn(box, rule);
    } catch (const SolverLimitExceeded&) {
    } catch (const std::overflow_error&) {
    }
    stepCount += maximumStepsOfOne;
    const Question question = questionAbout(box, rule);
    makeRoomFor(question);
    questionsBeyondTheSolver.insert(question);
    return std::nullopt;
}

bool ConditionAnswers::mayHoldWith(AllowedValues values, VariableIndex variable, RuleIndex rule)
{
    constexpr std::size_t manyVariables = 20;
    const std::vector<VariableIndex>& variables = variablesInTheConditionOf(rule);
    if (variables.size() > manyVariables || !std::ranges::binary_search(variables, variable)) {
        return true;
    }
    ValuationBox box(pattern.rules[rule].variableNames.size());
    box[variable] = values;
    return answerWithinReach(box, rule).value_or(true);
}

std::optional<bool> ConditionAnswers::answerByCalculation(const ValuationBox& box, RuleIndex rule) const
{
    const KernelRule& asked = pattern.rules[rule];
    if (asked.remainders.empty()) {
        return truthByTheExtremeValues(pattern, asked.condition, box).holdsSomewhere;
    }
    return truthByTheExtremeValues(pattern, asked.condition, withTheKnownRemainders(box, asked)).holdsSomewhere;
}

bool ConditionAnswers::askTheSolver(const ValuationBox& box, RuleIndex rule)
{
    const AnswerOfTheSolver answer = answerOfTheSolver(pattern, pattern.rules[rule].condition, box, maximumStepsOfOne);
    stepCount += answer.stepCount;
    return answer.hasSolution;
}

// A long word asks new questions all along: when there are too many of them, everything is forgotten.
void ConditionAnswers::makeRoomFor(const Question& question)
{
    constexpr std::size_t mostQuestions = 100'000;
    constexpr std::size_t mostValues = 1'000'000;
    if (questionsRemembered() >= mostQuestions || valuesRemembered >= mostValues) {
        answers.clear();
        questionsBeyondTheSolver.clear();
        valuesRemembered = 0;
    }
    valuesRemembered += question.second.size();
}

ConditionAnswers::Question ConditionAnswers::questionAbout(const ValuationBox& box, RuleIndex rule)
{
    Question question{rule, {}};
    for (const VariableIndex variable : variablesInTheConditionOf(rule)) {
        question.second.push_back(box[variable]);
    }
    return question;
}

const std::vector<VariableIndex>& ConditionAnswers::variablesInTheConditionOf(RuleIndex rule)
{
    const auto known = variablesInCondition.find(rule);
    if (known != variablesInCondition.end()) {
        return known->second;
    }
    std::set<VariableIndex> found;
    forEachComparisonIn(pattern, pattern.rules[rule].condition, [&](const LinearExpression& comparison) {
        for (const ScaledVariable& scaled : comparison.scaledVariables) {
            found.insert(scaled.variable);
        }
    });
    return variablesInCondition[rule] = std::vector<VariableIndex>(found.begin(), found.end());
}

}
