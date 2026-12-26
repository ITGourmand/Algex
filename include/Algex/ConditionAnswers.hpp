#pragma once

#include "Algex/LinearConstraintSolver.hpp"

#include <cstddef>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace Algex {

// The questions that one computation asks about the conditions of a pattern. The same boxes come back for many words and
// for many parts of a word, so the last answers of the solver are remembered. An answer that a calculation gives is quicker
// to compute than to find, and it is not remembered.
class ConditionAnswers {
public:
    explicit ConditionAnswers(const KernelPattern& kernelPattern, Integer maximumStepsOfOneQuestion = maximumStepsOfTheSolver,
        Integer maximumStepsOfEveryQuestion = std::numeric_limits<Integer>::max());

    // Whether some valuation of the box satisfies the condition of the rule. Throws what conditionHasSolution throws.
    [[nodiscard]] bool conditionHoldsSomewhereIn(const ValuationBox& box, RuleIndex rule);

    // The same, or nothing when the question is beyond the solver, or when the other questions took all the steps.
    [[nodiscard]] std::optional<bool> answerWithinReach(const ValuationBox& box, RuleIndex rule);

    // Whether the condition may hold when this variable of the rule takes one of these values, the others being free. The
    // answer is yes when the condition says nothing of the variable, and when it is not known: the question is beyond the
    // solver, or the condition bears on too many variables to be asked about each one.
    [[nodiscard]] bool mayHoldWith(AllowedValues values, VariableIndex variable, RuleIndex rule);

    // The ones that the condition of the rule bears on, in increasing order.
    [[nodiscard]] const std::vector<VariableIndex>& variablesInTheConditionOf(RuleIndex rule);

    // Of the questions that are remembered.
    [[nodiscard]] std::size_t byteCount() const { return questionsRemembered() * sizeof(Question) + valuesRemembered * sizeof(AllowedValues); }

    // What every question took so far. One that is beyond the solver counts for all the steps it was allowed.
    [[nodiscard]] Integer stepsOfTheSolver() const { return stepCount; }

private:
    // A rule, and the values that the box allows to the variables its condition bears on.
    using Question = std::pair<RuleIndex, std::vector<AllowedValues>>;

    [[nodiscard]] std::size_t questionsRemembered() const { return answers.size() + questionsBeyondTheSolver.size(); }

    // Nothing when the values that the box allows are too many for that.
    [[nodiscard]] std::optional<bool> answerByCalculation(const ValuationBox& box, RuleIndex rule) const;
    bool askTheSolver(const ValuationBox& box, RuleIndex rule);
    void makeRoomFor(const Question& question);
    [[nodiscard]] Question questionAbout(const ValuationBox& box, RuleIndex rule);

    const KernelPattern& pattern;
    Integer maximumStepsOfOne;
    Integer maximumStepsOfAll;
    Integer stepCount = 0;
    std::map<RuleIndex, std::vector<VariableIndex>> variablesInCondition;
    std::map<Question, bool> answers;
    std::set<Question> questionsBeyondTheSolver;
    // In all these questions.
    std::size_t valuesRemembered = 0;
};

}
