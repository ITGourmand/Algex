#include "Algex/ReadingSteps.hpp"

#include "Algex/JoinedBlocks.hpp"
#include "Algex/Overloaded.hpp"
#include "Algex/WordBeginnings.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <ranges>
#include <type_traits>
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
        , numberOfCalledRule(kernelPattern.rules.size())
    {
        for (RuleIndex rule = 0; rule < pattern.rules.size(); ++rule) {
            written.countsOfRule.push_back(plan.countsOfRule(rule));
        }
        numberOfTheCalled(startRule);
        for (std::size_t number = 0; number < rulesToWrite.size(); ++number) {
            writeCalledRule(number);
        }
    }

    // Only the places that a reading may reach are kept, in the order in which they are found. The steps of the others were
    // copied where they are of use.
    ReadingSteps layOut()
    {
        std::vector<std::optional<PlaceIndex>> newNumberOf(stepsOfPlace.size());
        std::vector<PlaceIndex> reached;
        const auto reach = [&](PlaceIndex& place) {
            const PlaceIndex target = placeReachedFrom(place);
            if (!newNumberOf[target]) {
                newNumberOf[target] = static_cast<PlaceIndex>(reached.size());
                reached.push_back(target);
            }
            place = *newNumberOf[target];
        };
        for (CalledRule& called : written.calledRules) {
            reach(called.firstPlace);
        }
        for (std::size_t next = 0; next < reached.size(); ++next) {
            written.firstStepOfPlace.push_back(static_cast<std::uint32_t>(written.steps.size()));
            for (Step step : stepsOfPlace[reached[next]]) {
                if (CallRule* call = std::get_if<CallRule>(&step)) {
                    call->isTheLastStep = onlyEndsTheCall(call->next);
                }
                forEachPlaceAfter(step, reach);
                written.steps.push_back(step);
            }
        }
        written.firstStepOfPlace.push_back(static_cast<std::uint32_t>(written.steps.size()));
        return std::move(written);
    }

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
            numberOfCalledRule[rule] = static_cast<std::uint32_t>(rulesToWrite.size());
            rulesToWrite.push_back(rule);
            const WordBeginning& beginning = beginnings.ofRule[rule];
            written.calledRules.push_back({.rule = rule, .beginning = {CharacterTest(beginning.characters), beginning.mayBeTheEmptyWord}});
        }
        return *numberOfCalledRule[rule];
    }

    // A rule that ends with a call to itself starts again: nothing would be left to do once that call is over. When it also
    // calls itself elsewhere, as if <E> then <S>|if <E> then <S> else <S>, both calls may come at once. They have to be one
    // call then, and the rule is written another time.
    void writeCalledRule(std::size_t number)
    {
        mayStartAgain = purpose == ReadingPurpose::Answer;
        startsAgain = false;
        waitsForItself = false;
        writeTheStepsOf(number);
        if (startsAgain && waitsForItself) {
            mayStartAgain = false;
            writeTheStepsOf(number);
        }
    }

    void writeTheStepsOf(std::size_t number)
    {
        const RuleIndex rule = rulesToWrite[number];
        mostCountsAtOnce = 0;
        countsInUse = 0;
        blockCount = 0;
        calledRule = rule;
        firstPlaceOfTheCall = newPlace();
        isStillWritten[firstPlaceOfTheCall] = true;
        endOfTheCall = placeWith(EndCall{rule});
        ruleBeingWritten = {rule, takeCountsFor(rule)};
        addStepsOf(write(pattern.rules[rule].body, {.place = endOfTheCall}), firstPlaceOfTheCall);
        isStillWritten[firstPlaceOfTheCall] = false;

        written.calledRules[number].firstPlace = firstPlaceOfTheCall;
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
        const bool isTheLastThingTheCalledRuleReads = continuation.place == endOfTheCall;
        if (rule == calledRule && isTheLastThingTheCalledRuleReads && mayStartAgain) {
            startsAgain = true;
            return writeNewStart();
        }
        waitsForItself = waitsForItself || rule == calledRule;
        if (plan.isCalled(rule) || nestedExpressions > mostNestedExpressions) {
            return placeWithCall(rule, continuation.place, continuation);
        }
        return writeInPlace(rule, continuation);
    }

    PlaceIndex placeWithCall(RuleIndex rule, PlaceIndex nextAfterTheEmptyWord, const Continuation& continuation)
    {
        CallRule call{.calledRule = numberOfTheCalled(rule), .next = continuation.place, .nextAfterTheEmptyWord = nextAfterTheEmptyWord};
        if (purpose == ReadingPurpose::Explanation) {
            call.whatMayComeNext = whatMayComeAt(continuation);
        }
        return placeWith(call);
    }

    PlaceIndex writeNewStart()
    {
        if (!somethingIsToBeDoneAtTheEndOf(calledRule)) {
            return firstPlaceOfTheCall;
        }
        const Continuation newStart{.place = firstPlaceOfTheCall, .beginning = &beginnings.ofRule[calledRule]};
        return placeWith(CheckCondition{calledRule, 0, firstPlaceOfTheCall, whatMayComeAt(newStart)});
    }

    PlaceIndex writeInPlace(RuleIndex rule, const Continuation& continuation)
    {
        const RuleBeingWritten ruleAround = std::exchange(ruleBeingWritten, {rule, takeCountsFor(rule)});
        PlaceIndex place = 0;
        if (somethingIsToBeDoneAtTheEndOf(rule)) {
            const PlaceIndex endOfTheRule = placeWith(CheckCondition{rule, ruleBeingWritten.firstCount, continuation.place, whatMayComeAt(continuation)});
            place = write(pattern.rules[rule].body, {.place = endOfTheRule, .after = &continuation});
        } else {
            place = write(pattern.rules[rule].body, continuation);
        }
        countsInUse = ruleBeingWritten.firstCount;
        ruleBeingWritten = ruleAround;
        return place;
    }

    [[nodiscard]] bool somethingIsToBeDoneAtTheEndOf(RuleIndex rule) const
    {
        const CountsOfRule& counts = plan.countsOfRule(rule);
        return counts.conditionIsToBeChecked || counts.countCount > 0;
    }

    // ─── Expressions ─────────────────────────────────────────────────────────

    // The place where the expression is read, and the continuation after it.
    PlaceIndex write(ExpressionIndex expression, const Continuation& continuation)
    {
        ++nestedExpressions;
        const PlaceIndex place = std::visit(
            Overloaded{
                [&](const OneCharacter& oneCharacter) { return placeWith(ReadCharacter{testOf(oneCharacter.allowedCharacters), continuation.place}); },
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
        for (const ExpressionIndex& branch : alternative.branches) {
            const Concatenation* concatenation = std::get_if<Concatenation>(&pattern.expressions[branch]);
            branches.push_back(concatenation == nullptr ? Parts(&branch, 1) : Parts(concatenation->parts));
        }
        return writeBranches(branches, continuation);
    }

    // The branches that begin with the same character read it once, so a dictionary is read letter by letter and not word by
    // word.
    PlaceIndex writeBranches(std::span<const Parts> branches, const Continuation& continuation)
    {
        ++nestedExpressions;
        const PlaceIndex choice = newPlace();
        std::map<std::uint32_t, std::vector<Parts>> restsAfterCharacter;
        for (const Parts branch : branches) {
            const OneCharacter* firstCharacter = branch.empty() ? nullptr : std::get_if<OneCharacter>(&pattern.expressions[branch.front()]);
            if (firstCharacter == nullptr || nestedExpressions > mostNestedExpressions) {
                addStepsOf(writeConcatenation(branch, continuation), choice);
            } else {
                restsAfterCharacter[testOf(firstCharacter->allowedCharacters)].push_back(branch.subspan(1));
            }
        }
        for (const auto& [test, rests] : restsAfterCharacter) {
            addStep(ReadCharacter{test, rests.size() == 1 ? writeConcatenation(rests.front(), continuation) : writeBranches(rests, continuation)}, choice);
        }
        --nestedExpressions;
        return choice;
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
        return placeWith(CheckCondition{ruleBeingWritten.rule, ruleBeingWritten.firstCount, continuation.place, whatMayComeAt(continuation)});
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

    // One place for each number of turns, from the greatest one down. When the turns are not told apart from the greatest
    // one on, its place is a loop.
    PlaceIndex writeTurnByTurn(ExpressionIndex expression, const BoundRepetition& repetition, const Continuation& continuation)
    {
        const TurnsOfRepetition& turns = plan.turnsOfRepetition(expression);
        const Integer greatest = std::min(turns.worthCounting.value_or(0), turns.most);
        const bool endsWithALoop = greatest == turns.worthCounting;
        PlaceIndex place = placeAfterTurns(endsWithALoop ? AllowedValues::atLeast(greatest) : AllowedValues::exactly(greatest), expression, repetition, continuation);
        if (endsWithALoop) {
            addOneTurn(place, place, repetition, continuation);
        }
        for (Integer turn = greatest; turn-- > 0;) {
            const PlaceIndex placeAfterOneTurnMore = place;
            place = placeAfterTurns(AllowedValues::exactly(turn), expression, repetition, continuation);
            addOneTurn(place, placeAfterOneTurnMore, repetition, continuation);
        }
        return place;
    }

    // With what may be done when these turns are the last ones, which is to go on and, if something asks for it, to keep
    // their number.
    PlaceIndex placeAfterTurns(AllowedValues turns, ExpressionIndex expression, const BoundRepetition& repetition, const Continuation& continuation)
    {
        const PlaceIndex place = newPlace();
        if (!plan.mayStopAfter(turns, expression, ruleBeingWritten.rule)) {
            return place;
        }
        if (const std::optional<CountIndex> count = plan.countOf(repetition.countVariable, ruleBeingWritten.rule)) {
            addStep(SetCount{ruleBeingWritten.firstCount + *count, turns, placeOnceCounted(continuation)}, place);
        } else {
            addStepsOf(continuation.place, place);
        }
        return place;
    }

    void addOneTurn(PlaceIndex place, PlaceIndex placeAfterTheTurn, const BoundRepetition& repetition, const Continuation& continuation)
    {
        isStillWritten[place] = true;
        addStepsOf(write(repetition.body, turnsAgainAt(placeAfterTheTurn, repetition, continuation)), place);
        isStillWritten[place] = false;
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
        return placeWith(ReadBlock{blockCount++, testOf(plan.onlyCharacterOf(repetition.body).value()), countOf(repetition), plan.turnsOfRepetition(expression).most, placeOnceCounted(continuation),
            whatMayComeAt(continuation)});
    }

    PlaceIndex writeCountedTurns(ExpressionIndex expression, const BoundRepetition& repetition, const Continuation& continuation)
    {
        const CountIndex turns = ruleBeingWritten.firstCount;
        const PlaceIndex betweenTurns = newPlace();
        const PlaceIndex endOfTheTurn = placeWith(EndTurn{turns, plan.turnsOfRepetition(expression).worthCounting, betweenTurns});
        // When it is known from the start that a turn may take no character, such a turn teaches nothing and leads nowhere.
        const bool aTurnSurelyMayTakeNoCharacter = plan.surelyMatchesTheEmptyWord(repetition.body);
        const PlaceIndex endOfATurnWithoutCharacter = aTurnSurelyMayTakeNoCharacter ? newPlace() : placeWith(EndTurnWithoutCharacter{turns, betweenTurns});
        const Continuation again = turnsAgainAt(endOfTheTurn, repetition, continuation);
        const bool aTurnMayTakeNoCharacter = beginnings.ofExpression[repetition.body].mayBeTheEmptyWord;
        const PlaceIndex oneTurn = aTurnMayTakeNoCharacter ? writeUntouched(repetition.body, endOfATurnWithoutCharacter, again) : write(repetition.body, again);

        addStep(TakeOneTurnMore{turns, countOf(repetition), plan.turnsOfRepetition(expression).most, oneTurn}, betweenTurns);
        addStep(LeaveTurns{turns, countOf(repetition), placeOnceCounted(continuation)}, betweenTurns);
        return placeWith(BeginTurns{turns, aTurnSurelyMayTakeNoCharacter ? AllowedValues::atLeast(0) : AllowedValues::exactly(0), betweenTurns});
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
                    const PlaceIndex choice = newPlace();
                    for (const ExpressionIndex branch : alternative.branches) {
                        addStepsOf(writeUntouched(branch, nextUntouched, continuation), choice);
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

    // ─── Places ──────────────────────────────────────────────────────────────

    PlaceIndex newPlace()
    {
        stepsOfPlace.emplace_back();
        isStillWritten.push_back(false);
        return static_cast<PlaceIndex>(stepsOfPlace.size() - 1);
    }

    void addStep(Step step, PlaceIndex place) { stepsOfPlace[place].push_back(step); }

    PlaceIndex placeWith(Step step)
    {
        const PlaceIndex place = newPlace();
        addStep(step, place);
        return place;
    }

    // Whoever stands at the place may do what is done at the other one. A few steps are copied, which spares going there.
    void addStepsOf(PlaceIndex other, PlaceIndex place)
    {
        constexpr std::size_t fewSteps = 16;
        if (other == place) {
            return;
        }
        if (isStillWritten[other] || stepsOfPlace[other].size() > fewSteps) {
            addStep(GoOn{other}, place);
            return;
        }
        const std::vector<Step> steps = stepsOfPlace[other];
        stepsOfPlace[place].insert(stepsOfPlace[place].end(), steps.begin(), steps.end());
    }

    [[nodiscard]] bool onlyEndsTheCall(PlaceIndex place) const
    {
        const std::vector<Step>& steps = stepsOfPlace[placeReachedFrom(place)];
        return steps.size() == 1 && std::holds_alternative<EndCall>(steps.front());
    }

    // A place from which there is nothing to do but to go on is left out of the way.
    [[nodiscard]] PlaceIndex placeReachedFrom(PlaceIndex place) const
    {
        constexpr int mostPlacesLeftOut = 100;
        for (int leftOut = 0; leftOut < mostPlacesLeftOut && stepsOfPlace[place].size() == 1; ++leftOut) {
            const GoOn* goOn = std::get_if<GoOn>(&stepsOfPlace[place].front());
            if (goOn == nullptr) {
                break;
            }
            place = goOn->next;
        }
        return place;
    }

    template <typename Action>
    static void forEachPlaceAfter(Step& step, const Action& action)
    {
        std::visit(
            [&](auto& anyStep) {
                using KindOfStep = std::remove_reference_t<decltype(anyStep)>;
                if constexpr (!std::is_same_v<KindOfStep, EndCall>) {
                    action(anyStep.next);
                }
                if constexpr (std::is_same_v<KindOfStep, CallRule>) {
                    action(anyStep.nextAfterTheEmptyWord);
                }
            },
            step);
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

    const KernelPattern& pattern;
    ReadingPurpose purpose;
    ReadingPlan plan;
    WordBeginnings beginnings;
    ReadingSteps written;

    std::vector<RuleIndex> rulesToWrite;
    std::vector<std::optional<std::uint32_t>> numberOfCalledRule;
    std::vector<std::vector<Step>> stepsOfPlace;
    std::vector<bool> isStillWritten;
    std::map<std::vector<CharacterRange>, std::uint32_t> testOfCharacters;

    // The rule that is called, and in it the one whose expressions are being written.
    RuleIndex calledRule = 0;
    RuleBeingWritten ruleBeingWritten;
    PlaceIndex firstPlaceOfTheCall = 0;
    PlaceIndex endOfTheCall = 0;
    bool mayStartAgain = true;
    bool startsAgain = false;
    bool waitsForItself = false;
    CountIndex countsInUse = 0;
    CountIndex mostCountsAtOnce = 0;
    std::uint32_t blockCount = 0;
    int nestedExpressions = 0;
};

}

ReadingSteps readingStepsOf(const KernelPattern& pattern, RuleIndex startRule, ReadingPurpose purpose)
{
    KernelPattern patternToRead = withNeighbouringBlocksJoined(pattern, purpose == ReadingPurpose::Answer ? BlocksToJoin::EveryOne : BlocksToJoin::CountedApart);
    ReadingSteps steps = StepWriter(patternToRead, startRule, purpose).layOut();
    steps.pattern = std::move(patternToRead);
    return steps;
}

}
