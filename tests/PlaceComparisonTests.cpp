#include "Algex/PlaceComparison.hpp"
#include "Algex/WrittenPlaces.hpp"
#include "tools/Testing.hpp"

#include <cstddef>
#include <cstdint>
#include <set>

// Places written by hand. The number of a test of characters stands for the letter that it would let through.

using namespace Algex;
using Testing::expectTrue;

namespace {

constexpr std::uint32_t a = 0;
constexpr std::uint32_t b = 1;
constexpr std::uint32_t c = 2;
constexpr RuleIndex rule = 0;
constexpr RuleThatCallsItself ruleThatDoesNotCount{.rule = rule};
constexpr RuleThatCallsItself ruleThatCounts{.rule = rule, .counts = true};
constexpr std::size_t manySteps = 1000;
const std::set<StepAt> nothing;

bool canDoAllThat(const WrittenPlaces& places, PlaceIndex place, PlaceIndex other)
{
    return PlaceComparison(places, ruleThatDoesNotCount, nothing, manySteps).canDoAllThat(place, {other});
}

// (ab)*, then the steps of the end.
PlaceIndex addLoop(WrittenPlaces& places, PlaceIndex end)
{
    const PlaceIndex loop = places.add();
    places.addStep(ReadCharacter{a, places.addWith(ReadCharacter{b, loop})}, loop);
    places.addStep(GoOn{end}, loop);
    return loop;
}

}

TEST_CASE(placesThatReadTheSameWordsAreWorthEachOther)
{
    WrittenPlaces places;
    const PlaceIndex end = places.addWith(EndCall{rule});
    const PlaceIndex once = addLoop(places, end);
    const PlaceIndex twice = addLoop(places, end);
    expectTrue(canDoAllThat(places, once, twice) && canDoAllThat(places, twice, once), "a loop that is written twice");
    expectTrue(canDoAllThat(places, once, end) && !canDoAllThat(places, end, once), "the end can be reached from the loop, and not the loop from the end");
}

TEST_CASE(placeWithOneStepMoreCanDoAllThatTheOtherOneCan)
{
    WrittenPlaces places;
    const PlaceIndex end = places.addWith(EndCall{rule});
    const PlaceIndex few = addLoop(places, end);
    const PlaceIndex more = addLoop(places, end);
    places.addStep(ReadCharacter{c, end}, more);
    expectTrue(canDoAllThat(places, more, few) && !canDoAllThat(places, few, more), "one of them reads a c");
}

TEST_CASE(placeCallsOnlyTheRuleThatTheOtherOneCalls)
{
    WrittenPlaces places;
    const PlaceIndex end = places.addWith(EndCall{rule});
    const auto addCall = [&](std::uint32_t calledRule) { return places.addWith(CallRule{.calledRule = calledRule, .next = addLoop(places, end), .nextAfterTheEmptyWord = end}); };
    const PlaceIndex call = addCall(1);
    expectTrue(canDoAllThat(places, call, addCall(1)) && !canDoAllThat(places, call, addCall(2)), "what comes after the two calls is the same");
}

// While place and other are compared, they are taken to be worth each other, and so are the places after them that lead
// back there. The b of the other one shows that they are not.
TEST_CASE(placeIsNotWorthAnotherOneOnTheStrengthOfWhatWasRefused)
{
    WrittenPlaces places;
    const PlaceIndex end = places.addWith(EndCall{rule});
    const PlaceIndex place = places.add();
    const PlaceIndex other = places.add();
    const PlaceIndex afterThePlace = places.addWith(ReadCharacter{c, place});
    const PlaceIndex afterTheOther = places.addWith(ReadCharacter{c, other});
    places.addStep(ReadCharacter{a, afterThePlace}, place);
    places.addStep(ReadCharacter{a, afterTheOther}, other);
    places.addStep(ReadCharacter{b, end}, other);
    PlaceComparison comparison(places, ruleThatDoesNotCount, nothing, manySteps);
    expectTrue(!comparison.canDoAllThat(place, {other}), "only one of them reads a b");
    expectTrue(!comparison.canDoAllThat(afterThePlace, {afterTheOther}), "nor do the places before them read the same");
    expectTrue(comparison.canDoAllThat(other, {place}) && comparison.canDoAllThat(afterTheOther, {afterThePlace}), "the other way round, there is nothing that the first one lacks");
}

// ─── A reading inside a call, and its caller ─────────────────────────────────

// S = a(b<S>)*, where the first place of the rule is written again as the place after a call.
TEST_CASE(callerCanFollowAReadingInACallThatItCouldReadItself)
{
    WrittenPlaces places;
    const PlaceIndex end = places.addWith(EndCall{rule});
    const PlaceIndex call = places.addWith(CallRule{.calledRule = 0, .next = end, .nextAfterTheEmptyWord = end});
    places.addStep(ReadCharacter{b, call}, end);
    const PlaceIndex other = places.addWith(ReadCharacter{c, end});
    const PlaceIndex firstPlace = places.addWith(ReadCharacter{a, end});
    const RuleThatCallsItself called{.rule = rule, .firstPlace = firstPlace};
    PlaceComparison comparison(places, called, nothing, manySteps);
    expectTrue(comparison.canFollow(end, ReadCharacter{b, call}, end), "once the call may end, its caller can read the b and call the rule in its turn");
    expectTrue(!comparison.canFollow(call, ReadCharacter{a, end}, end), "before the call, it cannot read the a");
    expectTrue(!comparison.canFollow(end, ReadCharacter{b, call}, other), "nor can it go on when something else has to come after the call");
    expectTrue(comparison.canDoAllThat(end, {.place = end, .afterTheCall = end}) && !comparison.canDoAllThat(other, {.place = end, .afterTheCall = end}), "the same questions about places");
}

// S = b*<S>c|a: the b may be read before the call, which then begins one character later.
TEST_CASE(callerMayCallLater)
{
    WrittenPlaces places;
    const PlaceIndex end = places.addWith(EndCall{rule});
    const PlaceIndex afterTheCall = places.addWith(ReadCharacter{c, end});
    const CallRule call{.calledRule = 0, .next = afterTheCall, .nextAfterTheEmptyWord = afterTheCall};
    const PlaceIndex beforeTheCall = places.add();
    places.addStep(ReadCharacter{b, beforeTheCall}, beforeTheCall);
    places.addStep(call, beforeTheCall);
    const PlaceIndex firstPlace = places.addWith(ReadCharacter{b, beforeTheCall});
    places.addStep(call, firstPlace);
    places.addStep(ReadCharacter{a, end}, firstPlace);
    const RuleThatCallsItself called{.rule = rule, .firstPlace = firstPlace};
    PlaceComparison comparison(places, called, nothing, manySteps);
    expectTrue(comparison.canFollow(beforeTheCall, ReadCharacter{b, beforeTheCall}, afterTheCall), "the caller reads the b, then makes the call");
    expectTrue(!comparison.canFollow(beforeTheCall, ReadCharacter{a, end}, afterTheCall), "the a is for the call");
    expectTrue(comparison.canCallFor(beforeTheCall, ReadCharacter{a, end}, afterTheCall) && !comparison.canCallFor(beforeTheCall, ReadCharacter{a, end}, end), "which can begin with it, when it leads where the other one did");
    expectTrue(!comparison.canCallFor(beforeTheCall, ReadCharacter{c, end}, afterTheCall), "but not with a c");
}

TEST_CASE(stepsOfNoUseAreNotAskedAbout)
{
    WrittenPlaces places;
    const PlaceIndex end = places.addWith(EndCall{rule});
    const PlaceIndex few = places.addWith(ReadCharacter{a, end});
    const PlaceIndex more = places.addWith(ReadCharacter{a, end});
    places.addStep(ReadCharacter{b, end}, more);
    const std::set<StepAt> theSecondOne{{more, 1}};
    expectTrue(!canDoAllThat(places, few, more), "one of them reads a b");
    expectTrue(PlaceComparison(places, ruleThatDoesNotCount, theSecondOne, manySteps).canDoAllThat(few, {more}), "which no reading has to do");
}

// ─── Limits ──────────────────────────────────────────────────────────────────

TEST_CASE(placeOfARuleThatCountsIsWorthAnotherOneOnlyBeforeItsCondition)
{
    WrittenPlaces places;
    const PlaceIndex end = places.addWith(EndCall{rule});
    const auto isWorth = [&](const Step& step, const Step& otherStep) {
        return PlaceComparison(places, ruleThatCounts, nothing, manySteps).canDoAllThat(places.addWith(step), {places.addWith(otherStep)});
    };
    expectTrue(isWorth(EndCall{rule}, EndCall{rule}), "the condition is checked at the end");
    expectTrue(isWorth(CheckCondition{rule, 0, end, 0}, CheckCondition{rule, 0, end, 0}), "or before it");
    expectTrue(!isWorth(CheckCondition{rule + 1, 0, end, 0}, CheckCondition{rule + 1, 0, end, 0}), "the condition of another rule changes nothing");
    expectTrue(!isWorth(ReadCharacter{a, end}, ReadCharacter{a, end}), "the counts are still those of two readings");
    PlaceComparison comparison(places, ruleThatCounts, nothing, manySteps);
    expectTrue(comparison.canDoAllThat(end, {end}) && !comparison.canDoAllThat(end, {.place = places.addWith(CheckCondition{rule, 0, end, 0}), .afterTheCall = end}), "a call does not carry the counts of its caller");
}

TEST_CASE(comparisonOfPlacesThatTakesTooLongIsGivenUp)
{
    WrittenPlaces places;
    const PlaceIndex end = places.addWith(EndCall{rule});
    const auto addWordOf = [&](int letters) {
        PlaceIndex place = end;
        for (int letter = 0; letter < letters; ++letter) {
            place = places.addWith(ReadCharacter{a, place});
        }
        return place;
    };
    const PlaceIndex shortWord = addWordOf(100);
    const PlaceIndex sameShortWord = addWordOf(100);
    expectTrue(canDoAllThat(places, shortWord, sameShortWord), "a hundred letters");
    expectTrue(!PlaceComparison(places, ruleThatDoesNotCount, nothing, 50).canDoAllThat(shortWord, {sameShortWord}), "with too few steps allowed");
    expectTrue(!canDoAllThat(places, addWordOf(900), addWordOf(900)), "and a word so long that the stack might not hold it");
}
