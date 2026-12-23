#include "Algex/ReadingPlan.hpp"

#include "Algex/EmptinessAnalysis.hpp"
#include "Algex/FirstNumber.hpp"
#include "Algex/Overloaded.hpp"
#include "Algex/TurnsWorthCounting.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <ranges>
#include <set>
#include <variant>

namespace Algex {

namespace {

// More than any pattern may take. The product of two of them does not overflow.
constexpr std::uint64_t tooManySteps = 1'000'000'000;

std::uint64_t placesForTheTurnsOf(const TurnsOfRepetition& turns)
{
    const Integer last = std::min(turns.worthCounting.value_or(AllowedValues::withoutLimit), turns.most);
    return std::min(static_cast<std::uint64_t>(last) + 1, tooManySteps);
}

}

ReadingPlan::ReadingPlan(const KernelPattern& kernelPattern, RuleIndex startRule, ReadingPurpose purposeOfTheReading)
    : pattern(kernelPattern)
    , purpose(purposeOfTheReading)
    , conditions(kernelPattern, maximumStepsOfOneEmptinessQuestion)
    , rules(rulesReachableFrom(kernelPattern, startRule))
    , expressionsOf(expressionsOfEachRule(kernelPattern, rules))
    , turnsOf(kernelPattern.expressions.size())
    , stepCountOf(kernelPattern.expressions.size(), 0)
    , stepCountOfRule(kernelPattern.rules.size(), 0)
    , ruleIsCalled(kernelPattern.rules.size(), false)
    , onlyCharacterOfRule(kernelPattern.rules.size())
    , ruleSurelyMatchesTheEmptyWord(kernelPattern.rules.size(), false)
    , countsOf(kernelPattern.rules.size())
    , expressionCounts(kernelPattern.expressions.size(), false)
    , repetitionThatDecides(kernelPattern.rules.size())
{
    limitTheStepsWrittenTwice();
    findTheTurnsOfEachRepetition();
    decideWhichRulesAreCalled(startRule);
    for (std::size_t place = 0; place < rules.size(); ++place) {
        decideWhatIsCountedIn(rules[place], expressionsOf[place]);
    }
}

// A rule that is written in place, and the body of a repetition that is read turn by turn, are written several times.
// However large the pattern, the whole stays below a few million steps.
void ReadingPlan::limitTheStepsWrittenTwice()
{
    std::uint64_t expressionCount = 0;
    for (const std::vector<ExpressionIndex>& expressions : expressionsOf) {
        expressionCount += expressions.size();
    }
    constexpr std::uint64_t mostStepsWrittenTwice = 2'000'000;
    mostStepsOfTheCopiesOfOne = std::clamp<std::uint64_t>(mostStepsWrittenTwice / expressionCount, 10, 1000);
}

// ─── The turns that the conditions allow ─────────────────────────────────────

void ReadingPlan::findTheTurnsOfEachRepetition()
{
    const std::vector<std::optional<Integer>> worthCounting = turnsWorthCounting(pattern);
    for (std::size_t place = 0; place < rules.size(); ++place) {
        if (isReadAsWritten(rules[place])) {
            continue;
        }
        for (const ExpressionIndex expression : expressionsOf[place]) {
            const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
            if (repetition != nullptr && !isTheEmptyWord(pattern, repetition->body)) {
                turnsOf[expression].worthCounting = worthCounting[expression];
                turnsOf[expression].most = mostTurnsOf(expression, rules[place]);
            }
        }
    }
}

Integer ReadingPlan::mostTurnsOf(ExpressionIndex repetition, RuleIndex rule)
{
    constexpr Integer moreThanAnyWordTakes = Integer{1} << 40;
    const auto mayTake = [&](Integer turns) { return conditions.mayHoldWith(AllowedValues::atLeast(turns), countVariableOf(repetition), rule); };
    const Integer beyond = turnsOf[repetition].worthCounting.value_or(moreThanAnyWordTakes);
    return mayTake(beyond) ? AllowedValues::withoutLimit : firstNumberWithAYes(0, [&](Integer turns) { return !mayTake(turns + 1); });
}

// ─── Called, or written in place ─────────────────────────────────────────────

// Goes down the calls from the start rule. A rule that is called while it is still open calls itself, sooner or later:
// it cannot be written in place.
void ReadingPlan::decideWhichRulesAreCalled(RuleIndex startRule)
{
    enum class Progress : unsigned char { NotSeen, Open, Closed };
    struct OpenRule {
        RuleIndex rule = 0;
        std::size_t nextExpression = 0;
    };
    std::vector<Progress> progressOf(pattern.rules.size(), Progress::NotSeen);
    std::vector<std::size_t> placeOfRule(pattern.rules.size(), 0);
    for (std::size_t place = 0; place < rules.size(); ++place) {
        placeOfRule[rules[place]] = place;
    }
    std::vector<OpenRule> openRules{{startRule, 0}};
    progressOf[startRule] = Progress::Open;
    ruleIsCalled[startRule] = true;
    while (!openRules.empty()) {
        OpenRule& open = openRules.back();
        const std::vector<ExpressionIndex>& expressions = expressionsOf[placeOfRule[open.rule]];
        if (open.nextExpression == expressions.size()) {
            closeRule(open.rule, expressions);
            progressOf[open.rule] = Progress::Closed;
            openRules.pop_back();
            continue;
        }
        const RuleCall* call = std::get_if<RuleCall>(&pattern.expressions[expressions[open.nextExpression++]]);
        if (call == nullptr) {
            continue;
        }
        if (progressOf[call->rule] == Progress::Open) {
            ruleIsCalled[call->rule] = true;
        } else if (progressOf[call->rule] == Progress::NotSeen) {
            progressOf[call->rule] = Progress::Open;
            openRules.push_back({call->rule, 0});
        }
    }
}

// What can be said of a rule once it is said of those it calls. An expression comes after its parts.
void ReadingPlan::closeRule(RuleIndex rule, const std::vector<ExpressionIndex>& expressions)
{
    for (const ExpressionIndex expression : expressions) {
        if (const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression])) {
            turnsOf[expression].way = wayToReadTurnsOf(*repetition, turnsOf[expression]);
        }
        stepCountOf[expression] = std::min(stepCountOfExpression(expression), tooManySteps);
    }
    const KernelRule& closed = pattern.rules[rule];
    stepCountOfRule[rule] = stepCountOf[closed.body] + 1;
    ruleIsCalled[rule] = ruleIsCalled[rule] || stepCountOfRule[rule] > mostStepsOfTheCopiesOfOne || isReadAsWritten(rule);
    onlyCharacterOfRule[rule] = isConditionWithoutRequirement(pattern, closed.condition) ? onlyCharacterOf(closed.body) : std::nullopt;
    ruleSurelyMatchesTheEmptyWord[rule] = surelyMatchesTheEmptyWord(closed.body) && conditionHoldsForTheEmptyWord(rule, expressions);
}

WayToReadTurns ReadingPlan::wayToReadTurnsOf(const BoundRepetition& repetition, const TurnsOfRepetition& turns) const
{
    if (!turns.worthCounting) {
        return purpose == ReadingPurpose::Answer && onlyCharacterOf(repetition.body) ? WayToReadTurns::AsABlock : WayToReadTurns::Counted;
    }
    const std::uint64_t places = placesForTheTurnsOf(turns);
    const bool isWorthThePlaces = places == 1 || places * (stepCountOf[repetition.body] + 1) <= mostStepsOfTheCopiesOfOne;
    return isWorthThePlaces ? WayToReadTurns::TurnByTurn : WayToReadTurns::Counted;
}

std::uint64_t ReadingPlan::stepCountOfExpression(ExpressionIndex expression) const
{
    const auto stepCountOfEach = [&](const std::vector<ExpressionIndex>& parts) {
        std::uint64_t stepCount = 1;
        for (const ExpressionIndex part : parts) {
            stepCount = std::min(stepCount + stepCountOf[part], tooManySteps);
        }
        return stepCount;
    };
    return std::visit(
        Overloaded{
            [](const OneCharacter&) { return std::uint64_t{1}; },
            [&](const Concatenation& concatenation) { return stepCountOfEach(concatenation.parts); },
            [&](const Alternative& alternative) { return stepCountOfEach(alternative.branches); },
            [&](const RuleCall& call) { return ruleIsCalled[call.rule] ? std::uint64_t{1} : stepCountOfRule[call.rule]; },
            [&](const BoundRepetition& repetition) {
                const std::uint64_t copies = turnsOf[expression].way == WayToReadTurns::TurnByTurn ? placesForTheTurnsOf(turnsOf[expression]) : 2;
                return copies * (stepCountOf[repetition.body] + 2);
            },
        },
        pattern.expressions[expression]);
}

std::optional<CharacterSet> ReadingPlan::onlyCharacterOf(ExpressionIndex expression) const
{
    return std::visit(
        Overloaded{
            [](const OneCharacter& oneCharacter) { return std::optional(oneCharacter.allowedCharacters); },
            [&](const Concatenation& concatenation) { return concatenation.parts.size() == 1 ? onlyCharacterOf(concatenation.parts.front()) : std::nullopt; },
            [&](const Alternative& alternative) { return onlyCharacterOfEach(alternative.branches); },
            [&](const RuleCall& call) { return onlyCharacterOfRule[call.rule]; },
            [](const BoundRepetition&) { return std::optional<CharacterSet>(); },
        },
        pattern.expressions[expression]);
}

std::optional<CharacterSet> ReadingPlan::onlyCharacterOfEach(const std::vector<ExpressionIndex>& branches) const
{
    std::vector<CharacterRange> characters;
    for (const ExpressionIndex branch : branches) {
        const std::optional<CharacterSet> ofTheBranch = onlyCharacterOf(branch);
        if (!ofTheBranch) {
            return std::nullopt;
        }
        characters.insert(characters.end(), ofTheBranch->ranges().begin(), ofTheBranch->ranges().end());
    }
    return CharacterSet::ofRanges(characters);
}

bool ReadingPlan::surelyMatchesTheEmptyWord(ExpressionIndex expression) const
{
    const auto surelyMatchesIt = [&](ExpressionIndex part) { return surelyMatchesTheEmptyWord(part); };
    return std::visit(
        Overloaded{
            [](const OneCharacter&) { return false; },
            [&](const Concatenation& concatenation) { return std::ranges::all_of(concatenation.parts, surelyMatchesIt); },
            [&](const Alternative& alternative) { return std::ranges::any_of(alternative.branches, surelyMatchesIt); },
            [&](const RuleCall& call) { return static_cast<bool>(ruleSurelyMatchesTheEmptyWord[call.rule]); },
            [](const BoundRepetition&) { return true; },
        },
        pattern.expressions[expression]);
}

// With no turn in any repetition, or with any number of turns where the body takes no character either.
bool ReadingPlan::conditionHoldsForTheEmptyWord(RuleIndex rule, const std::vector<ExpressionIndex>& expressions)
{
    ValuationBox valuations(pattern.rules[rule].variableNames.size());
    for (const ExpressionIndex expression : expressions) {
        const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
        if (repetition != nullptr && !surelyMatchesTheEmptyWord(repetition->body)) {
            valuations[repetition->countVariable] = AllowedValues::exactly(0);
        }
    }
    return conditions.answerWithinReach(valuations, rule).value_or(false);
}

// ─── What is counted ─────────────────────────────────────────────────────────

void ReadingPlan::decideWhatIsCountedIn(RuleIndex rule, const std::vector<ExpressionIndex>& expressions)
{
    repetitionThatDecides[rule] = repetitionThatDecidesTheConditionOf(rule, expressions);
    CountsOfRule& counts = countsOf[rule];
    counts.conditionIsToBeChecked = !repetitionThatDecides[rule] && !isConditionWithoutRequirement(pattern, pattern.rules[rule].condition);

    // Turns of the empty word may be any number: there is nothing to count.
    const auto isCounted = [&](ExpressionIndex expression) {
        const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
        return repetition != nullptr && !isTheEmptyWord(pattern, repetition->body) && turnsOf[expression].worthCounting != 0 && repetitionThatDecides[rule] != expression;
    };
    const auto countsItsTurnsOneByOne = [&](ExpressionIndex expression) { return isCounted(expression) && turnsOf[expression].way == WayToReadTurns::Counted; };
    counts.countCount = std::ranges::any_of(expressions, countsItsTurnsOneByOne) ? 1 : 0;
    std::set<VariableIndex> countedVariables;
    for (const ExpressionIndex expression : expressions | std::views::filter(isCounted)) {
        const VariableIndex variable = countVariableOf(expression);
        if (countedVariables.insert(variable).second) {
            counts.variables.push_back({variable, counts.countCount++});
        }
    }
    std::ranges::sort(counts.variables, {}, &CountedVariable::variable);

    for (const ExpressionIndex expression : expressions) {
        expressionCounts[expression] = isCounted(expression) || std::ranges::any_of(partsOf(pattern.expressions[expression]), [&](ExpressionIndex part) { return expressionCounts[part]; });
    }
}

std::optional<CountIndex> ReadingPlan::countOf(VariableIndex variable, RuleIndex rule) const
{
    const std::vector<CountedVariable>& variables = countsOf[rule].variables;
    const auto counted = std::ranges::lower_bound(variables, variable, {}, &CountedVariable::variable);
    return counted == variables.end() || counted->variable != variable ? std::nullopt : std::optional(counted->count);
}

// A condition on one variable, which one repetition counts and every way through the rule goes through, is settled when
// that repetition ends: nothing has to be remembered for it.
std::optional<ExpressionIndex> ReadingPlan::repetitionThatDecidesTheConditionOf(RuleIndex rule, const std::vector<ExpressionIndex>& expressions)
{
    std::set<VariableIndex> variables;
    forEachComparisonIn(pattern, pattern.rules[rule].condition, [&](const LinearExpression& comparison) {
        std::ranges::transform(comparison.scaledVariables, std::inserter(variables, variables.end()), &ScaledVariable::variable);
    });
    if (variables.size() != 1 || !variablesBoundOnEveryPath(pattern, pattern.rules[rule], pattern.rules[rule].body)[*variables.begin()]) {
        return std::nullopt;
    }
    const auto decides = [&](ExpressionIndex expression) {
        const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
        return repetition != nullptr && repetition->countVariable == *variables.begin() && turnsOf[expression].way == WayToReadTurns::TurnByTurn
            && !isTheEmptyWord(pattern, repetition->body) && everyAnswerIsWithinReach(expression, rule);
    };
    const auto found = std::ranges::find_if(expressions, decides);
    return found == expressions.end() ? std::nullopt : std::optional(*found);
}

bool ReadingPlan::everyAnswerIsWithinReach(ExpressionIndex repetition, RuleIndex rule)
{
    const Integer worthCounting = turnsOf[repetition].worthCounting.value_or(0);
    ValuationBox valuations(pattern.rules[rule].variableNames.size());
    for (Integer turns = 0; turns <= std::min(worthCounting, turnsOf[repetition].most); ++turns) {
        valuations[countVariableOf(repetition)] = turns == worthCounting ? AllowedValues::atLeast(turns) : AllowedValues::exactly(turns);
        if (!conditions.answerWithinReach(valuations, rule)) {
            return false;
        }
    }
    return true;
}

bool ReadingPlan::mayStopAfter(AllowedValues turns, ExpressionIndex repetition, RuleIndex rule)
{
    return repetitionThatDecides[rule] != repetition || conditions.mayHoldWith(turns, countVariableOf(repetition), rule);
}

}
