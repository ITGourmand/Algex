#include "Algex/ReadingPlan.hpp"

#include "Algex/ConditionParts.hpp"
#include "Algex/EmptinessAnalysis.hpp"
#include "Algex/FirstNumber.hpp"
#include "Algex/KnownRemainders.hpp"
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
    return std::min(static_cast<std::uint64_t>(turns.lastWithAPlace()) + 1, tooManySteps);
}

}

Integer TurnsOfRepetition::lastWithAPlace() const
{
    return goRound() ? sumWithoutOverflow(worth->from, worth->period - 1).value_or(most) : most;
}

AllowedValues TurnsOfRepetition::worthOfThePlaceOf(Integer turns) const
{
    const bool standsForAllThatFollow = goRound() && worth->period == 1 && turns == worth->from;
    return standsForAllThatFollow ? AllowedValues::atLeast(turns) : AllowedValues::exactly(turns);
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
    , settledTurnsOf(kernelPattern.expressions.size())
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
    const std::vector<std::optional<WorthOfTurns>> worthOf = turnsWorthCounting(pattern);
    for (std::size_t place = 0; place < rules.size(); ++place) {
        if (isReadAsWritten(rules[place])) {
            continue;
        }
        for (const ExpressionIndex expression : expressionsOf[place]) {
            const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
            if (repetition != nullptr && !isTheEmptyWord(pattern, repetition->body)) {
                turnsOf[expression].worth = worthOf[expression];
                turnsOf[expression].most = mostTurnsOf(expression, rules[place]);
            }
        }
    }
}

Integer ReadingPlan::mostTurnsOf(ExpressionIndex repetition, RuleIndex rule)
{
    constexpr Integer moreThanAnyWordTakes = Integer{1} << 40;
    const auto mayTake = [&](Integer turns) { return conditions.mayHoldWith(AllowedValues::atLeast(turns), countVariableOf(repetition), rule); };
    const std::optional<WorthOfTurns>& worth = turnsOf[repetition].worth;
    const Integer beyond = worth ? worth->from : moreThanAnyWordTakes;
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
            TurnsOfRepetition& turns = turnsOf[expression];
            turns.way = wayToReadTurnsOf(*repetition, turns);
            const bool areTooManyToGoRound = turns.way != WayToReadTurns::TurnByTurn && turns.worth && turns.worth->period > 1;
            if (areTooManyToGoRound) {
                turns.worth.reset();
            }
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
    const std::uint64_t places = turns.worth ? placesForTheTurnsOf(turns) : tooManySteps;
    if (places == 1 || places * (stepCountOf[repetition.body] + 1) <= mostStepsOfTheCopiesOfOne) {
        return WayToReadTurns::TurnByTurn;
    }
    const bool areCountedToTheEnd = !turns.worth || turns.worth->period > 1;
    return areCountedToTheEnd && purpose == ReadingPurpose::Answer && onlyCharacterOf(repetition.body) ? WayToReadTurns::AsABlock : WayToReadTurns::Counted;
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
    CountsOfRule& counts = countsOf[rule];
    counts.partsToCheck = partsThatNoRepetitionSettles(rule, expressions);
    counts.conditionIsKnownToHoldForSomeValues = someValuesSatisfyTheConditionOf(rule) == true;

    // Turns of the empty word may be any number: there is nothing to count.
    const auto isCounted = [&](ExpressionIndex expression) {
        const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
        return repetition != nullptr && !isTheEmptyWord(pattern, repetition->body) && !turnsOf[expression].areNotWorthCounting() && !settledTurnsOf[expression];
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

// What the condition says of one variable alone is settled when the repetition of this variable ends: nothing has to be
// remembered for it.
std::vector<ConditionIndex> ReadingPlan::partsThatNoRepetitionSettles(RuleIndex rule, const std::vector<ExpressionIndex>& expressions)
{
    ConditionParts parts = partsOfTheConditionOf(pattern.rules[rule], pattern);
    for (const ExpressionIndex expression : expressions) {
        const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
        if (repetition == nullptr || isTheEmptyWord(pattern, repetition->body) || turnsOf[expression].way != WayToReadTurns::TurnByTurn || parts.isAmongSeveral[repetition->countVariable]) {
            continue;
        }
        std::vector<ConditionIndex>& aboutTheTurns = parts.aboutOneVariable[repetition->countVariable];
        settledTurnsOf[expression] = turnsAllowedBy(aboutTheTurns, expression, rule);
        if (settledTurnsOf[expression] && std::ranges::contains(*settledTurnsOf[expression], true)) {
            aboutTheTurns.clear();
        }
    }
    std::vector<ConditionIndex> left = std::move(parts.aboutSeveral);
    for (const std::vector<ConditionIndex>& aboutOne : parts.aboutOneVariable) {
        std::ranges::copy(aboutOne, std::back_inserter(left));
    }
    std::ranges::copy_if(parts.aboutNone, std::back_inserter(left), [&](ConditionIndex part) { return truthByTheExtremeValues(pattern, part, {}).holdsSomewhere != true; });
    return withTheirDefinitions(std::move(left), parts, pattern.rules[rule], pattern);
}

// For each number of turns that has a place of its own. Nothing when an answer is beyond a calculation.
std::optional<std::vector<bool>> ReadingPlan::turnsAllowedBy(const std::vector<ConditionIndex>& parts, ExpressionIndex repetition, RuleIndex rule) const
{
    const TurnsOfRepetition& turns = turnsOf[repetition];
    const Integer last = turns.lastWithAPlace();
    std::vector<bool> areAllowed;
    for (Integer number = 0; number <= last; ++number) {
        ValuationBox valuations(pattern.rules[rule].variableNames.size());
        valuations[countVariableOf(repetition)] = turns.worthOfThePlaceOf(number);
        valuations = withTheKnownRemainders(std::move(valuations), pattern.rules[rule]);
        bool isAllowed = true;
        for (const ConditionIndex part : parts) {
            const TruthOfACondition truth = truthByTheExtremeValues(pattern, part, valuations);
            const bool alwaysHolds = truth.failsSomewhere == false;
            if (!alwaysHolds && truth.holdsSomewhere != false) {
                return std::nullopt;
            }
            isAllowed = isAllowed && alwaysHolds;
        }
        areAllowed.push_back(isAllowed);
    }
    return areAllowed;
}

std::optional<bool> ReadingPlan::someValuesSatisfyTheConditionOf(RuleIndex rule)
{
    return conditions.answerWithinReach(ValuationBox(pattern.rules[rule].variableNames.size()), rule);
}

}
