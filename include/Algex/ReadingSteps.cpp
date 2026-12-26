#include "Algex/ReadingSteps.hpp"

#include "Algex/AlikeParts.hpp"
#include "Algex/CallsToItself.hpp"
#include "Algex/JoinedBlocks.hpp"
#include "Algex/Overloaded.hpp"
#include "Algex/RegularRules.hpp"
#include "Algex/RuleFollowers.hpp"
#include "Algex/StepLayout.hpp"
#include "Algex/WordBeginnings.hpp"
#include "Algex/WrittenPlaces.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <utility>

namespace Algex {

CharacterTest::CharacterTest(CharacterSet characterSet)
    : characters(std::move(characterSet))
{
    for (const CharacterRange& range : characters.ranges()) {
        for (char32_t character = range.first; character < 128 && character <= range.last; ++character) {
            asciiCharacters[character / 64] |= std::uint64_t{1} << (character % 64);
        }
    }
}

namespace {

// An explanation goes on in spite of the conditions that do not hold, to see what they prevented. A rule may then be the
// empty word although its condition forbids it.
KernelPattern asIfEveryConditionHeld(KernelPattern pattern)
{
    const ConditionIndex noRequirement = pattern.add(Conjunction{});
    for (KernelRule& rule : pattern.rules) {
        rule.condition = noRequirement;
    }
    return pattern;
}

// Writes an expression from its end to its beginning: the place where what follows it is read is known first, and each
// expression gives the place where it is read itself.
class StepWriter {
public:
    StepWriter(const KernelPattern& kernelPattern, RuleIndex startRule, ReadingPurpose purposeOfTheReading)
        : pattern(kernelPattern)
        , purpose(purposeOfTheReading)
        , plan(kernelPattern, startRule, purposeOfTheReading)
        , beginnings(wordBeginningsOf(purposeOfTheReading == ReadingPurpose::Answer ? kernelPattern : asIfEveryConditionHeld(kernelPattern), startRule))
        , alikeParts(kernelPattern, plan)
        , numberOfCalledRule(kernelPattern.rules.size())
    {
        for (RuleIndex rule = 0; rule < pattern.rules.size(); ++rule) {
            written.countsOfRule.push_back(plan.countsOfRule(rule));
        }
        numberOfTheCalled(startRule);
        for (std::size_t next = 0; next < rulesToWrite.size(); ++next) {
            writeCalledRule(rulesToWrite[next]);
        }
        if (purpose == ReadingPurpose::Answer) {
            writeTheRegularRulesInThePlaceOfTheirCalls(written, plan.mostStepsOfACopy(), places);
        }
    }

    ReadingSteps layOut() { return withTheStepsLaidOut(std::move(written), places); }

private:
    // What is read once the expression that is being written is.
    struct Continuation {
        PlaceIndex place = 0;
        // It begins as this does and, when it may be the empty word, as what comes after it does too. Nothing after it is
        // the end of the rule that is called.
        const WordBeginning* beginning = nullptr;
        bool mayBeTheEmptyWord = true;
        const Continuation* after = nullptr;
        // Whether something is still counted there, in the rule that is being written.
        bool countsSomething = false;
    };

    struct RuleBeingWritten {
        RuleIndex rule = 0;
        CountIndex firstCount = 0;
    };

    // ─── Rules ───────────────────────────────────────────────────────────────

    std::uint32_t numberOfTheCalled(RuleIndex rule)
    {
        if (!numberOfCalledRule[rule]) {
            numberOfCalledRule[rule] = static_cast<std::uint32_t>(written.calledRules.size());
            rulesToWrite.push_back(*numberOfCalledRule[rule]);
            const WordBeginning& beginning = beginnings.ofRule[rule];
            written.calledRules.push_back({.rule = rule, .beginning = {CharacterTest(beginning.characters), beginning.mayBeTheEmptyWord}, .follows = {}});
        }
        return *numberOfCalledRule[rule];
    }

    void writeCalledRule(std::uint32_t number)
    {
        callsItself = false;
        writeTheStepsOf(number);
        if (callsItself && purpose == ReadingPurpose::Answer) {
            shortenTheCallsToItselfOf(number, places, written);
        }
    }

    void writeTheStepsOf(std::uint32_t number)
    {
        const RuleIndex rule = written.calledRules[number].rule;
        mostCountsAtOnce = 0;
        countsInUse = 0;
        blockCount = 0;
        calledRule = rule;
        const PlaceIndex firstPlace = places.add();
        ruleBeingWritten = {rule, takeCountsFor(rule)};
        places.addStepsOf(writeBodyOf(rule, {.place = places.addWith(EndCall{rule})}), firstPlace);

        written.calledRules[number].firstPlace = firstPlace;
        written.calledRules[number].countCount = mostCountsAtOnce;
        written.calledRules[number].blockCount = blockCount;
    }

    // Two rules that are written one after the other, or in two branches, use the same counts.
    CountIndex takeCountsFor(RuleIndex rule)
    {
        const CountIndex firstCount = countsInUse;
        countsInUse += plan.countsOfRule(rule).countCount;
        mostCountsAtOnce = std::max(mostCountsAtOnce, countsInUse);
        return firstCount;
    }

    PlaceIndex writeCall(RuleIndex rule, const Continuation& continuation)
    {
        callsItself = callsItself || rule == calledRule;
        if (plan.isCalled(rule) || nestedExpressions > mostNestedExpressions) {
            return placeWithCall(rule, continuation.place, continuation);
        }
        return writeInPlace(rule, continuation);
    }

    PlaceIndex placeWithCall(RuleIndex rule, PlaceIndex nextAfterTheEmptyWord, const Continuation& continuation)
    {
        CallRule call{.calledRule = numberOfTheCalled(rule), .next = continuation.place, .nextAfterTheEmptyWord = nextAfterTheEmptyWord};
        if (purpose == ReadingPurpose::Explanation || rule == calledRule) {
            call.whatMayComeNext = whatMayComeAt(continuation);
        }
        return places.addWith(call);
    }

    PlaceIndex writeInPlace(RuleIndex rule, const Continuation& continuation)
    {
        const RuleBeingWritten ruleAround = std::exchange(ruleBeingWritten, {rule, takeCountsFor(rule)});
        PlaceIndex place = 0;
        if (plan.countsOfRule(rule).somethingIsToBeDoneAtTheEnd()) {
            const PlaceIndex endOfTheRule = places.addWith(CheckCondition{rule, ruleBeingWritten.firstCount, continuation.place, whatMayComeAt(continuation)});
            place = writeBodyOf(rule, {.place = endOfTheRule, .after = &continuation});
        } else {
            place = writeBodyOf(rule, continuation);
        }
        countsInUse = ruleBeingWritten.firstCount;
        ruleBeingWritten = ruleAround;
        return place;
    }

    // A condition that never holds lets no reading through. An explanation shows how far one could go.
    PlaceIndex writeBodyOf(RuleIndex rule, const Continuation& continuation)
    {
        const bool someReadingMayGoThrough = purpose == ReadingPurpose::Explanation || plan.mayMatch(rule);
        return someReadingMayGoThrough ? write(pattern.rules[rule].body, continuation) : places.add();
    }

    // ─── Expressions ─────────────────────────────────────────────────────────

    // The place where the expression is read, and the continuation after it.
    PlaceIndex write(ExpressionIndex expression, const Continuation& continuation)
    {
        ++nestedExpressions;
        const PlaceIndex place = std::visit(
            Overloaded{
                [&](const OneCharacter& oneCharacter) { return places.addWith(ReadCharacter{testOf(oneCharacter.allowedCharacters), continuation.place}); },
                [&](const Concatenation& concatenation) { return writeConcatenation(concatenation.parts, continuation); },
                [&](const Alternative& alternative) { return writeAlternative(alternative, continuation); },
                [&](const RuleCall& call) { return writeCall(call.rule, continuation); },
                [&](const BoundRepetition& repetition) { return writeRepetition(expression, repetition, continuation); },
            },
            pattern.expressions[expression]);
        --nestedExpressions;
        return place;
    }

    using Parts = std::span<const ExpressionIndex>;

    PlaceIndex writeAlternative(const Alternative& alternative, const Continuation& continuation)
    {
        std::vector<Parts> branches;
        addBranchesOf(alternative.branches, branches);
        return writeBranches(branches, continuation);
    }

    // A choice in a branch gives as many branches, and so does a rule that is written in the place of its call, unless
    // another branch begins with the same one: it is then read once for both. Not when it ends with a call, since what comes
    // after each call is worth telling from what comes after the others (AlikeParts).
    void addBranchesOf(std::span<const ExpressionIndex> choice, std::vector<Parts>& branches)
    {
        std::map<std::uint32_t, int> branchesThatBeginWith;
        for (const ExpressionIndex& branch : choice) {
            if (const Parts parts = partsOfTheBranch(branch); !parts.empty()) {
                ++branchesThatBeginWith[alikeParts.numberOf(parts.front())];
            }
        }
        for (const ExpressionIndex& expression : choice) {
            const Parts branch = partsOfTheBranch(expression);
            const bool isReadOnceForSeveral = !branch.empty() && branchesThatBeginWith[alikeParts.numberOf(branch.front())] > 1 && !mayEndWithACall(branch.front());
            const std::span<const ExpressionIndex> choiceInTheBranch = branch.size() == 1 && !isReadOnceForSeveral ? choiceIn(branch.front()) : std::span<const ExpressionIndex>();
            if (choiceInTheBranch.empty()) {
                branches.push_back(branch);
            } else {
                addBranchesOf(choiceInTheBranch, branches);
            }
        }
    }

    [[nodiscard]] bool mayEndWithACall(ExpressionIndex expression) const
    {
        const auto mayEndWithOne = [&](ExpressionIndex part) { return mayEndWithACall(part); };
        return std::visit(
            Overloaded{
                [](const OneCharacter&) { return false; },
                [&](const Concatenation& concatenation) { return std::ranges::any_of(partsThatMayComeLast(concatenation.parts), mayEndWithOne); },
                [&](const Alternative& alternative) { return std::ranges::any_of(alternative.branches, mayEndWithOne); },
                [&](const RuleCall& call) { return plan.isCalled(call.rule) || mayEndWithACall(pattern.rules[call.rule].body); },
                [&](const BoundRepetition& repetition) { return mayEndWithACall(repetition.body); },
            },
            pattern.expressions[expression]);
    }

    // The last one, and those before it as long as what follows them may be the empty word.
    [[nodiscard]] Parts partsThatMayComeLast(Parts parts) const
    {
        std::size_t mayBeEmptyFrom = parts.size();
        while (mayBeEmptyFrom > 0 && beginnings.ofExpression[parts[mayBeEmptyFrom - 1]].mayBeTheEmptyWord) {
            --mayBeEmptyFrom;
        }
        return parts.subspan(mayBeEmptyFrom == 0 ? 0 : mayBeEmptyFrom - 1);
    }

    [[nodiscard]] Parts partsOfTheBranch(const ExpressionIndex& branch) const
    {
        const Concatenation* concatenation = std::get_if<Concatenation>(&pattern.expressions[branch]);
        if (concatenation == nullptr) {
            return Parts(&branch, 1);
        }
        return concatenation->parts.size() == 1 ? partsOfTheBranch(concatenation->parts.front()) : Parts(concatenation->parts);
    }

    [[nodiscard]] std::span<const ExpressionIndex> choiceIn(ExpressionIndex part) const
    {
        const KernelExpression& written = pattern.expressions[part];
        if (const Alternative* alternative = std::get_if<Alternative>(&written)) {
            return alternative->branches;
        }
        const RuleCall* call = std::get_if<RuleCall>(&written);
        return call != nullptr && isItsBodyAndNothingElse(call->rule) ? std::span(&pattern.rules[call->rule].body, 1) : std::span<const ExpressionIndex>();
    }

    [[nodiscard]] bool isItsBodyAndNothingElse(RuleIndex rule) const
    {
        return !plan.isCalled(rule) && pattern.rules[rule].variableNames.empty() && !plan.countsOfRule(rule).somethingIsToBeDoneAtTheEnd();
    }

    // What several branches begin with is read once: the words of a dictionary are read letter by letter, all together.
    PlaceIndex writeBranches(std::span<const Parts> branches, const Continuation& continuation)
    {
        ++nestedExpressions;
        const PlaceIndex choice = places.add();
        for (const std::vector<Parts>& alike : branchesByTheirFirstPart(branches)) {
            const bool shareNothing = alike.size() == 1 || alike.front().empty();
            places.addStepsOf(shareNothing ? writeConcatenation(alike.front(), continuation) : writeBranchesThatBeginAlike(alike, continuation), choice);
        }
        --nestedExpressions;
        return choice;
    }

    [[nodiscard]] std::vector<std::vector<Parts>> branchesByTheirFirstPart(std::span<const Parts> branches)
    {
        std::vector<std::vector<Parts>> groups;
        std::map<std::optional<std::uint32_t>, std::size_t> groupOfFirstPart;
        for (const Parts branch : branches) {
            const auto firstPart = branch.empty() ? std::nullopt : std::optional(alikeParts.numberOf(branch.front()));
            const auto [group, isNew] = groupOfFirstPart.try_emplace(firstPart, groups.size());
            if (isNew || nestedExpressions > mostNestedChoices) {
                groups.push_back({branch});
            } else {
                groups[group->second].push_back(branch);
            }
        }
        return groups;
    }

    // The rule counts nothing in what is shared (AlikeParts): its condition may wait for what comes after.
    PlaceIndex writeBranchesThatBeginAlike(std::span<const Parts> branches, const Continuation& continuation)
    {
        const std::size_t partsInCommon = partsThatEachBeginsWith(branches);
        std::vector<Parts> rests;
        WordBeginning beginning;
        for (const Parts branch : branches) {
            rests.push_back(branch.subspan(partsInCommon));
            beginning = beginningOfEither(beginning, beginnings.ofTheSequence(rests.back()));
        }
        const PlaceIndex place = writeBranches(rests, continuation);
        const Continuation anyOfTheRests{.place = place, .beginning = &beginning, .mayBeTheEmptyWord = beginning.mayBeTheEmptyWord, .after = &continuation, .countsSomething = true};
        return writeConcatenation(branches.front().first(partsInCommon), anyOfTheRests);
    }

    [[nodiscard]] std::size_t partsThatEachBeginsWith(std::span<const Parts> branches)
    {
        const Parts first = branches.front();
        const auto goesOnLikeTheFirstOne = [&](Parts branch, std::size_t part) { return part < branch.size() && alikeParts.numberOf(branch[part]) == alikeParts.numberOf(first[part]); };
        std::size_t inCommon = 1;
        while (inCommon < first.size() && std::ranges::all_of(branches, [&](Parts branch) { return goesOnLikeTheFirstOne(branch, inCommon); })) {
            ++inCommon;
        }
        return inCommon;
    }

    PlaceIndex writeConcatenation(Parts parts, const Continuation& continuation)
    {
        // Each one refers to the one before it, which does not move.
        std::vector<Continuation> continuations{continuation};
        continuations.reserve(parts.size() + 1);
        for (const ExpressionIndex part : parts | std::views::reverse) {
            const Continuation& next = continuations.back();
            const PlaceIndex place = write(part, next);
            continuations.push_back(continuationAt(place, part, next));
        }
        return continuations.back().place;
    }

    [[nodiscard]] Continuation continuationAt(PlaceIndex place, ExpressionIndex expression, const Continuation& after) const
    {
        const WordBeginning& beginning = beginnings.ofExpression[expression];
        return {place, &beginning, beginning.mayBeTheEmptyWord, &after, after.countsSomething || plan.countsSomething(expression)};
    }

    // Where to go once the turns of a repetition are kept in a count. When it was the last one of the rule to be, the
    // condition is checked without waiting for the end of the rule: the readings that it leaves are then told apart by
    // their places only. An explanation wants the whole of what a rule read, and its counts.
    PlaceIndex placeOnceCounted(const Continuation& continuation)
    {
        if (continuation.countsSomething || purpose == ReadingPurpose::Explanation) {
            return continuation.place;
        }
        return places.addWith(CheckCondition{ruleBeingWritten.rule, ruleBeingWritten.firstCount, continuation.place, whatMayComeAt(continuation)});
    }

    PlaceIndex writeRepetition(ExpressionIndex expression, const BoundRepetition& repetition, const Continuation& continuation)
    {
        if (isTheEmptyWord(pattern, repetition.body)) {
            return continuation.place;
        }
        switch (plan.turnsOfRepetition(expression).way) {
        case WayToReadTurns::TurnByTurn: return writeTurnByTurn(expression, repetition, continuation);
        case WayToReadTurns::AsABlock: return writeBlock(expression, repetition, continuation);
        case WayToReadTurns::Counted: return writeCountedTurns(expression, repetition, continuation);
        }
        std::unreachable();
    }

    // One place for each number of turns that is worth telling apart, from the greatest one down. When there may be more of
    // them, one turn more leads from its place back to the first number that is worth another one.
    PlaceIndex writeTurnByTurn(ExpressionIndex expression, const BoundRepetition& repetition, const Continuation& continuation)
    {
        const TurnsOfRepetition& turns = plan.turnsOfRepetition(expression);
        const Integer greatest = turns.lastWithAPlace();
        const PlaceIndex lastPlace = placeAfterTurns(greatest, expression, repetition, continuation);
        places.setStillWritten(lastPlace, turns.goRound());
        const auto goRoundFromThePlaceOf = [&](Integer turn, PlaceIndex place) {
            if (turns.goRound() && turn == turns.worth->from) {
                addOneTurn(lastPlace, place, repetition, continuation);
            }
        };
        PlaceIndex place = lastPlace;
        goRoundFromThePlaceOf(greatest, place);
        for (Integer turn = greatest; turn-- > 0;) {
            const PlaceIndex placeAfterOneTurnMore = place;
            place = placeAfterTurns(turn, expression, repetition, continuation);
            addOneTurn(place, placeAfterOneTurnMore, repetition, continuation);
            goRoundFromThePlaceOf(turn, place);
        }
        return place;
    }

    // With what may be done when these turns are the last ones, which is to go on and, if something asks for it, to keep
    // their number.
    PlaceIndex placeAfterTurns(Integer turns, ExpressionIndex expression, const BoundRepetition& repetition, const Continuation& continuation)
    {
        const PlaceIndex place = places.add();
        if (!plan.mayStopAfter(turns, expression)) {
            return place;
        }
        if (const std::optional<CountIndex> count = plan.countOf(repetition.countVariable, ruleBeingWritten.rule)) {
            places.addStep(SetCount{ruleBeingWritten.firstCount + *count, plan.turnsOfRepetition(expression).worthOfThePlaceOf(turns), placeOnceCounted(continuation), whatMayComeAt(continuation)}, place);
        } else {
            places.addStepsOf(continuation.place, place);
        }
        return place;
    }

    void addOneTurn(PlaceIndex place, PlaceIndex placeAfterTheTurn, const BoundRepetition& repetition, const Continuation& continuation)
    {
        places.setStillWritten(place, true);
        places.addStepsOf(write(repetition.body, turnsAgainAt(placeAfterTheTurn, repetition, continuation)), place);
        places.setStillWritten(place, false);
    }

    // After a turn there may be another one, or what comes after the repetition.
    [[nodiscard]] Continuation turnsAgainAt(PlaceIndex place, const BoundRepetition& repetition, const Continuation& continuation) const
    {
        return {place, &beginnings.ofExpression[repetition.body], true, &continuation, continuation.countsSomething};
    }

    [[nodiscard]] CountIndex countOf(const BoundRepetition& repetition) const
    {
        return ruleBeingWritten.firstCount + plan.countOf(repetition.countVariable, ruleBeingWritten.rule).value();
    }

    PlaceIndex writeBlock(ExpressionIndex expression, const BoundRepetition& repetition, const Continuation& continuation)
    {
        return places.addWith(ReadBlock{blockCount++, testOf(plan.onlyCharacterOf(repetition.body).value()), countOf(repetition), plan.turnsOfRepetition(expression).most, placeOnceCounted(continuation),
            whatMayComeAt(continuation)});
    }

    PlaceIndex writeCountedTurns(ExpressionIndex expression, const BoundRepetition& repetition, const Continuation& continuation)
    {
        const CountIndex turns = ruleBeingWritten.firstCount;
        const PlaceIndex betweenTurns = places.add();
        const std::optional<WorthOfTurns>& worth = plan.turnsOfRepetition(expression).worth;
        const PlaceIndex endOfTheTurn = places.addWith(EndTurn{turns, worth ? std::optional(worth->from) : std::nullopt, betweenTurns});
        // When it is known from the start that a turn may take no character, such a turn teaches nothing and leads nowhere.
        const bool aTurnSurelyMayTakeNoCharacter = plan.surelyMatchesTheEmptyWord(repetition.body);
        const PlaceIndex endOfATurnWithoutCharacter = aTurnSurelyMayTakeNoCharacter ? places.add() : places.addWith(EndTurnWithoutCharacter{turns, betweenTurns});
        const Continuation again = turnsAgainAt(endOfTheTurn, repetition, continuation);
        const bool aTurnMayTakeNoCharacter = beginnings.ofExpression[repetition.body].mayBeTheEmptyWord;
        const PlaceIndex oneTurn = aTurnMayTakeNoCharacter ? writeUntouched(repetition.body, endOfATurnWithoutCharacter, again) : write(repetition.body, again);

        places.addStep(TakeOneTurnMore{turns, countOf(repetition), plan.turnsOfRepetition(expression).most, oneTurn}, betweenTurns);
        places.addStep(LeaveTurns{turns, countOf(repetition), placeOnceCounted(continuation), whatMayComeAt(continuation)}, betweenTurns);
        return places.addWith(SetCount{turns, aTurnSurelyMayTakeNoCharacter ? AllowedValues::atLeast(0) : AllowedValues::exactly(0), betweenTurns, whatMayComeAt(again)});
    }

    // The body of a turn that took no character so far: there is one way on as long as it takes none, and the usual one
    // once it took some.
    PlaceIndex writeUntouched(ExpressionIndex expression, PlaceIndex nextUntouched, const Continuation& continuation)
    {
        return std::visit(
            Overloaded{
                [&](const OneCharacter&) { return write(expression, continuation); },
                [&](const Concatenation& concatenation) { return writeUntouchedConcatenation(concatenation, nextUntouched, continuation); },
                [&](const Alternative& alternative) {
                    const PlaceIndex choice = places.add();
                    for (const ExpressionIndex branch : alternative.branches) {
                        places.addStepsOf(writeUntouched(branch, nextUntouched, continuation), choice);
                    }
                    return choice;
                },
                [&](const RuleCall& call) { return placeWithCall(call.rule, nextUntouched, continuation); },
                [&](const BoundRepetition&) { return nextUntouched; },
            },
            pattern.expressions[expression]);
    }

    PlaceIndex writeUntouchedConcatenation(const Concatenation& concatenation, PlaceIndex nextUntouched, const Continuation& continuation)
    {
        std::vector<Continuation> continuations{continuation};
        continuations.reserve(concatenation.parts.size() + 1);
        for (const ExpressionIndex part : concatenation.parts | std::views::reverse) {
            const Continuation& next = continuations.back();
            nextUntouched = writeUntouched(part, nextUntouched, next);
            const PlaceIndex place = write(part, next);
            continuations.push_back(continuationAt(place, part, next));
        }
        return nextUntouched;
    }

    // ─── Characters ──────────────────────────────────────────────────────────

    std::uint32_t testOf(const CharacterSet& characters)
    {
        const std::vector<CharacterRange> ranges(characters.ranges().begin(), characters.ranges().end());
        const auto [test, isNew] = testOfCharacters.try_emplace(ranges, static_cast<std::uint32_t>(written.characterTests.size()));
        if (isNew) {
            written.characterTests.emplace_back(characters);
        }
        return test->second;
    }

    std::uint32_t whatMayComeAt(const Continuation& continuation)
    {
        constexpr int mostExpressionsLookedAt = 100;
        CharacterSet characters;
        bool mayBeTheEndOfTheCall = false;
        const Continuation* here = &continuation;
        for (int lookedAt = 0;; ++lookedAt) {
            if (here == nullptr || lookedAt == mostExpressionsLookedAt) {
                mayBeTheEndOfTheCall = true;
                characters = here == nullptr ? characters : CharacterSet::everyCharacter();
                break;
            }
            if (here->beginning != nullptr) {
                characters = unionOrEveryCharacter(characters, here->beginning->characters);
            }
            if (!here->mayBeTheEmptyWord) {
                break;
            }
            here = here->after;
        }
        written.whatMayCome.push_back({CharacterTest(std::move(characters)), mayBeTheEndOfTheCall});
        return static_cast<std::uint32_t>(written.whatMayCome.size() - 1);
    }

    // The compiler of patterns nests expressions 256 deep at most; rules written in the place of their calls would add
    // up beyond any limit.
    static constexpr int mostNestedExpressions = 300;
    // Beyond it, the branches that begin alike are written one by one.
    static constexpr int mostNestedChoices = 200;

    const KernelPattern& pattern;
    ReadingPurpose purpose;
    ReadingPlan plan;
    WordBeginnings beginnings;
    AlikeParts alikeParts;
    ReadingSteps written;

    // As CallRule::calledRule.
    std::vector<std::uint32_t> rulesToWrite;
    std::vector<std::optional<std::uint32_t>> numberOfCalledRule;
    WrittenPlaces places;
    std::map<std::vector<CharacterRange>, std::uint32_t> testOfCharacters;

    // The rule that is called, and in it the one whose expressions are being written.
    RuleIndex calledRule = 0;
    RuleBeingWritten ruleBeingWritten;
    bool callsItself = false;
    CountIndex countsInUse = 0;
    CountIndex mostCountsAtOnce = 0;
    std::uint32_t blockCount = 0;
    int nestedExpressions = 0;
};

}

namespace {

CharacterClasses characterClassesOf(const ReadingSteps& steps)
{
    std::vector<CharacterSet> sets;
    std::ranges::transform(steps.characterTests, std::back_inserter(sets), &CharacterTest::characterSet);
    return CharacterClasses(sets);
}

// The reader asks about what is left of each condition only.
void leaveOutWhatTheStepsEnsure(ReadingSteps& steps)
{
    for (RuleIndex rule = 0; rule < steps.countsOfRule.size(); ++rule) {
        const CountsOfRule& counts = steps.countsOfRule[rule];
        if (counts.conditionIsToBeChecked()) {
            steps.pattern.rules[rule].condition = steps.pattern.add(Conjunction{counts.partsToCheck});
        }
    }
}

void tellWhatFollowsEachRule(ReadingSteps& steps)
{
    std::vector<WhatFollows> follows = whatFollowsEachRule(steps);
    for (std::size_t rule = 0; rule < follows.size(); ++rule) {
        steps.calledRules[rule].follows = std::move(follows[rule]);
    }
}

}

ReadingSteps readingStepsOf(const KernelPattern& pattern, RuleIndex startRule, ReadingPurpose purpose)
{
    KernelPattern patternToRead = withNeighbouringBlocksJoined(pattern, purpose == ReadingPurpose::Answer ? BlocksToJoin::EveryOne : BlocksToJoin::CountedApart);
    ReadingSteps steps = StepWriter(patternToRead, startRule, purpose).layOut();
    steps.pattern = std::move(patternToRead);
    if (purpose == ReadingPurpose::Answer) {
        leaveOutWhatTheStepsEnsure(steps);
        steps.characterClasses = characterClassesOf(steps);
        tellWhatFollowsEachRule(steps);
    }
    return steps;
}

}
