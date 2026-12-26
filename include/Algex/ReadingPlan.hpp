#pragma once

#include "Algex/CharacterSet.hpp"
#include "Algex/ConditionAnswers.hpp"
#include "Algex/Integer.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/TurnsWorthCounting.hpp"

#include <cstdint>
#include <optional>
#include <variant>
#include <vector>

// What is decided about the rules of a pattern before their steps are written (ReadingSteps).

namespace Algex {

// What a word will be read for.
enum class ReadingPurpose : unsigned char {
    // Whether it belongs to the language, as fast as possible.
    Answer,
    // Why it does or does not, in the terms of the rules as they are written: each of them is called, so that it has a
    // beginning and an end, and what each of its variables counts is known to the last turn. The one exception is the
    // variables of neighbouring blocks, which the solver is asked for.
    Explanation,
};

// How the turns of a bound repetition are read.
enum class WayToReadTurns : unsigned char {
    // Each number of turns worth telling from the others has a place of its own: x*, x+, x{2,5}.
    TurnByTurn,
    // One character whose turns are counted to the end: a{n}.
    AsABlock,
    // The others: (ab){n}, or x{5000} whose turns would take too many places.
    Counted,
};

struct TurnsOfRepetition {
    // Which numbers of turns the rule tells apart. Nothing when it tells all of them.
    std::optional<WorthOfTurns> worth;
    // No condition holds with more.
    Integer most = AllowedValues::withoutLimit;
    WayToReadTurns way = WayToReadTurns::Counted;

    [[nodiscard]] bool areNotWorthCounting() const { return worth == WorthOfTurns(); }
    // When they are read turn by turn: the greatest number of turns that has a place of its own, and whether one turn more
    // leads from there to the place of a number that it is worth.
    [[nodiscard]] Integer lastWithAPlace() const;
    [[nodiscard]] bool goRound() const { return worth && most >= worth->from; }
    // What a reading at the place of this number of turns knows of the turns.
    [[nodiscard]] AllowedValues worthOfThePlaceOf(Integer turns) const;
};

using CountIndex = std::uint32_t;

// Which count holds the value of a variable, counted from the first count of its rule.
struct CountedVariable {
    VariableIndex variable = 0;
    CountIndex count = 0;
};

struct CountsOfRule {
    std::vector<CountedVariable> variables;
    // With the first one, which counts the turns, when a repetition is read in that way.
    CountIndex countCount = 0;
    // Of the condition. The steps themselves ensure some others: n < 8 where the eighth turn is a place without a way out.
    std::vector<ConditionIndex> partsToCheck;
    // The condition then says nothing of a reading that counted nothing, or that had it checked already.
    bool conditionIsKnownToHoldForSomeValues = false;

    [[nodiscard]] bool conditionIsToBeChecked() const { return !partsToCheck.empty(); }
    // Before going on, a reading has the condition checked or forgets its counts.
    [[nodiscard]] bool somethingIsToBeDoneAtTheEnd() const { return conditionIsToBeChecked() || countCount > 0; }
};

// Which rules are called and which ones are written in the place of each call, how each repetition is read, and what
// has to be counted. A rule that is written in place costs no waiting and no position to remember: a pattern whose rules
// never call themselves, and that counts nothing, is then read in a time proportional to the length of the word, like
// the regular expression that it is.
class ReadingPlan {
public:
    // The pattern must be well-formed. The plan is made for the rules that the start rule reaches.
    ReadingPlan(const KernelPattern& kernelPattern, RuleIndex startRule, ReadingPurpose purposeOfTheReading);

    [[nodiscard]] bool isCalled(RuleIndex rule) const { return ruleIsCalled[rule]; }
    // Of a rule that is written in the place of a call.
    [[nodiscard]] std::uint64_t mostStepsOfACopy() const { return mostStepsOfTheCopiesOfOne; }
    [[nodiscard]] const TurnsOfRepetition& turnsOfRepetition(ExpressionIndex repetition) const { return turnsOf[repetition]; }
    [[nodiscard]] const CountsOfRule& countsOfRule(RuleIndex rule) const { return countsOf[rule]; }
    // Nothing when no count is needed for the variable.
    [[nodiscard]] std::optional<CountIndex> countOf(VariableIndex variable, RuleIndex rule) const;
    // Whether the expression holds a repetition whose turns are kept in a count, in the rule that it belongs to.
    [[nodiscard]] bool countsSomething(ExpressionIndex expression) const { return expressionCounts[expression]; }

    // Not when the solver finds that the condition of the rule never holds.
    [[nodiscard]] bool mayMatch(RuleIndex rule) { return someValuesSatisfyTheConditionOf(rule).value_or(true); }

    // Whether the repetition, which is read turn by turn, may end after the turns of one of its places. When the condition
    // speaks of them alone, that is settled there, and they are not counted.
    [[nodiscard]] bool mayStopAfter(Integer turns, ExpressionIndex repetition) const { return !settledTurnsOf[repetition] || (*settledTurnsOf[repetition])[static_cast<std::size_t>(turns)]; }

    // The set of an expression that matches one character and nothing else, however it is written.
    [[nodiscard]] std::optional<CharacterSet> onlyCharacterOf(ExpressionIndex expression) const;

    // It may match it without being known for that: when a rule calls itself, or when a condition is beyond the solver.
    [[nodiscard]] bool surelyMatchesTheEmptyWord(ExpressionIndex expression) const;

private:
    [[nodiscard]] bool isReadAsWritten(RuleIndex rule) const { return purpose == ReadingPurpose::Explanation && !pattern.rules[rule].isGenerated; }

    // Nothing when it is beyond the solver.
    [[nodiscard]] std::optional<bool> someValuesSatisfyTheConditionOf(RuleIndex rule);

    void limitTheStepsWrittenTwice();

    void findTheTurnsOfEachRepetition();
    [[nodiscard]] Integer mostTurnsOf(ExpressionIndex repetition, RuleIndex rule);
    [[nodiscard]] VariableIndex countVariableOf(ExpressionIndex repetition) const { return std::get<BoundRepetition>(pattern.expressions[repetition]).countVariable; }

    void decideWhichRulesAreCalled(RuleIndex startRule);
    void closeRule(RuleIndex rule, const std::vector<ExpressionIndex>& expressions);
    [[nodiscard]] WayToReadTurns wayToReadTurnsOf(const BoundRepetition& repetition, const TurnsOfRepetition& turns) const;
    [[nodiscard]] std::uint64_t stepCountOfExpression(ExpressionIndex expression) const;
    [[nodiscard]] std::optional<CharacterSet> onlyCharacterOfEach(const std::vector<ExpressionIndex>& branches) const;
    [[nodiscard]] bool conditionHoldsForTheEmptyWord(RuleIndex rule, const std::vector<ExpressionIndex>& expressions);

    void decideWhatIsCountedIn(RuleIndex rule, const std::vector<ExpressionIndex>& expressions);
    [[nodiscard]] std::vector<ConditionIndex> partsThatNoRepetitionSettles(RuleIndex rule, const std::vector<ExpressionIndex>& expressions);
    [[nodiscard]] std::optional<std::vector<bool>> turnsAllowedBy(const std::vector<ConditionIndex>& parts, ExpressionIndex repetition, RuleIndex rule) const;

    const KernelPattern& pattern;
    ReadingPurpose purpose;
    ConditionAnswers conditions;
    std::vector<RuleIndex> rules;
    // Of each of these rules.
    std::vector<std::vector<ExpressionIndex>> expressionsOf;

    std::uint64_t mostStepsOfTheCopiesOfOne = 0;
    std::vector<TurnsOfRepetition> turnsOf;
    std::vector<std::uint64_t> stepCountOf;
    std::vector<std::uint64_t> stepCountOfRule;
    std::vector<bool> ruleIsCalled;
    // Of the rules that match one character and nothing else.
    std::vector<std::optional<CharacterSet>> onlyCharacterOfRule;
    std::vector<bool> ruleSurelyMatchesTheEmptyWord;
    std::vector<CountsOfRule> countsOf;
    std::vector<bool> expressionCounts;
    // For a repetition that is read turn by turn: which numbers of turns the condition allows, when it speaks of them alone.
    std::vector<std::optional<std::vector<bool>>> settledTurnsOf;
};

}
