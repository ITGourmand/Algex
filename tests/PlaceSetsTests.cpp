#include "Algex/PlaceSets.hpp"
#include "Algex/ReadingSteps.hpp"
#include "tools/PatternTesting.hpp"

#include <cstddef>
#include <format>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

// What a character does to the readings of one call, once and for all.

using namespace Algex;
using PatternTesting::kernelOf;
using PatternTesting::TestedRules;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

ReadingSteps stepsOf(const TestedRules& rules)
{
    const KernelPattern kernel = kernelOf(rules);
    return readingStepsOf(kernel, kernel.startRule);
}

// What each character of the word does to a call of the start rule, as long as it only leads to other places: "places",
// then "calls 1", "end", "none" or "several" for the last one. "$" stands for the end of the word.
std::string waysOn(const TestedRules& rules, std::string_view word, AfterTheCall afterTheCall = AfterTheCall::WhatFollowsTheRule)
{
    const ReadingSteps steps = stepsOf(rules);
    PlaceSets sets(steps);
    PlaceSetIndex places = sets.ofThePlace(steps.calledRules.front().firstPlace);
    std::string ways;
    for (const char character : word) {
        const PlaceSets::OnlyWay way = sets.onlyWayFrom(places, steps.characterClasses.classOf(character == '$' ? endOfTheWord : static_cast<char32_t>(character)), afterTheCall);
        ways += ways.empty() ? "" : ", ";
        switch (way.kind) {
        case PlaceSets::WayOn::Several: return ways + "several";
        case PlaceSets::WayOn::None: return ways + "none";
        case PlaceSets::WayOn::ToTheEndOfTheCall: return ways + "end";
        case PlaceSets::WayOn::ToPlacesOfANewCall: return ways + std::format("calls {}", sets.callsOf(way).size());
        case PlaceSets::WayOn::ToOtherPlaces: break;
        }
        ways += "places";
        places = way.to;
    }
    return ways;
}

}

TEST_CASE(placeSetsHaveOneNumberForTheSamePlaces)
{
    const ReadingSteps steps = stepsOf("[ab]*a[ab]{5}");
    PlaceSets sets(steps);
    const std::vector<PlaceIndex> places{1, 2, 4};
    const PlaceSetIndex set = sets.ofThePlaces(places);
    expectTrue(set == sets.ofThePlaces(places) && set != sets.ofThePlaces({}) && sets.ofThePlaces({}) == PlaceSets::empty, "the same places, and no place");
    expectTrue(sets.placesOf(set).size() == 3 && sets.placesOf(set)[1] == 2 && sets.placesOf(sets.ofThePlace(3))[0] == 3, "a number leads back to the places");
    const std::vector<PlaceIndex> two{1, 4};
    expectTrue(sets.ofEither(sets.ofThePlace(2), sets.ofThePlaces(two)) == set && sets.ofEither(set, set) == set && sets.ofEither(set, sets.ofThePlace(4)) == set, "the places of either");
    expectTrue(sets.ofEither(sets.ofThePlace(2), sets.ofThePlaces(two)) == set, "a union that is asked for again");
}

TEST_CASE(placeSetsTellTheOnlyWayOn)
{
    expectEqual(waysOn("ab*", "abbb$"), "places, places, places, places, end");
    expectEqual(waysOn("ab*", "aba"), "places, places, none");
    expectEqual(waysOn("ab", "a$"), "places, none");
    const TestedRules parentheses{{"S", R"((\(<S>\))*)"}};
    expectEqual(waysOn(parentheses, "(("), "places, calls 1");
    expectEqual(waysOn(parentheses, "())"), "places, places, end");
    expectEqual(waysOn(parentheses, "()($"), "places, places, places, none");
    expectEqual(waysOn(parentheses, "$"), "end");
    const TestedRules twoRules{{"A", R"(\[<B>\]|x)"}, {"B", R"(\{<B>\}|<A>;)"}};
    expectEqual(waysOn(twoRules, "[{"), "places, calls 1");
    expectEqual(waysOn(twoRules, "[x"), "places, calls 2");
    expectEqual(waysOn(twoRules, "[]"), "places, none");
}

TEST_CASE(placeSetsDoNotChooseBetweenSeveralWays)
{
    expectEqual(waysOn({{"S", "a<S>b|a<S>c|x"}}, "ax"), "places, several");
    expectEqual(waysOn({{"S", "a(<S>|a)b|x"}}, "aa"), "places, several");
    expectEqual(waysOn({{"A", "<B>a|x"}, {"B", "<A>b|<B>c<B>|y"}}, "x"), "several");
    expectEqual(waysOn("a{n}b{n}", "a"), "several");
    expectEqual(waysOn({"(ab){n}c{m}", "n < m"}, "a"), "several");
}

// A rule that calls itself last begins again, and a condition that is settled on the way asks for nothing.
TEST_CASE(placeSetsNeedNoCallToBeginAgain)
{
    expectEqual(waysOn({{"List", "[a-z]+,<List>|[a-z]+"}}, "ab,c,d$"), "places, places, places, places, places, places, end");
    expectEqual(waysOn({{"List", "a{n}(,<List>)?", "n % 2 == 1"}}, "a,aaa$"), "places, places, places, places, places, end");
    expectEqual(waysOn({{"List", "a{n}(,<List>)?", "n % 2 == 1"}}, "a,aa$"), "places, places, places, places, none");
}

// A closing parenthesis ends a call of the rule or goes on in it, and only goes on in the one that reads the whole word.
TEST_CASE(placeSetsKnowWhatComesAfterTheCall)
{
    const TestedRules rules{{"S", R"(\(<S>\)|[a)]*)"}};
    expectEqual(waysOn(rules, "a)"), "places, several");
    expectEqual(waysOn(rules, "a)$", AfterTheCall::TheEndOfTheWord), "places, places, end");
    expectEqual(waysOn(rules, "a$"), "places, end");
}

TEST_CASE(placeSetsKeepWhatTheyLearnedUntilTheyForgetAll)
{
    const ReadingSteps steps = stepsOf("[ab]*a[ab]{9}");
    PlaceSets sets(steps);
    const auto placesAfter = [&](std::string_view word) {
        PlaceSetIndex places = sets.ofThePlace(steps.calledRules.front().firstPlace);
        for (const char character : word) {
            places = sets.onlyWayFrom(places, steps.characterClasses.classOf(static_cast<char32_t>(character)), AfterTheCall::TheEndOfTheWord).to;
        }
        const std::span<const PlaceIndex> found = sets.placesOf(places);
        return std::vector<PlaceIndex>(found.begin(), found.end());
    };
    // Every word of ten letters: more passages than the first slots hold.
    std::vector<std::vector<PlaceIndex>> afterEach;
    const auto eachWord = [&](const auto& action) {
        for (std::size_t bits = 0; bits < 1024; ++bits) {
            std::string word;
            for (std::size_t letter = 0; letter < 10; ++letter) {
                word.push_back((bits >> letter & 1) != 0 ? 'a' : 'b');
            }
            action(bits, placesAfter(word));
        }
    };
    eachWord([&](std::size_t, const std::vector<PlaceIndex>& places) { afterEach.push_back(places); });
    eachWord([&](std::size_t bits, const std::vector<PlaceIndex>& places) { expectTrue(places == afterEach[bits], "what was learned is found again"); });
    sets.forgetAll();
    expectTrue(sets.ofThePlaces({}) == PlaceSets::empty, "the set of no place comes first again");
    eachWord([&](std::size_t bits, const std::vector<PlaceIndex>& places) { expectTrue(places == afterEach[bits], "and what was forgotten is learned again"); });
}

// Beyond some number of sets, nothing more is learned: the reader begins again with others.
TEST_CASE(placeSetsAreNeverMoreThanTheyMayBe)
{
    const ReadingSteps steps = stepsOf("[ab]*a[ab]{30}");
    PlaceSets sets(steps);
    PatternTesting::RepeatableRandom random(28122026);
    PlaceSetIndex places = sets.ofThePlace(steps.calledRules.front().firstPlace);
    std::size_t characterCount = 0;
    while (!sets.areTooMany()) {
        const PlaceSets::OnlyWay way = sets.onlyWayFrom(places, steps.characterClasses.classOf(random.oneTimeIn(2) ? U'a' : U'b'), AfterTheCall::TheEndOfTheWord);
        expectTrue(way.kind == PlaceSets::WayOn::ToOtherPlaces && ++characterCount < 1'000'000, "there is one way on as long as the sets are not too many");
        places = way.to;
    }
    const CharacterClass other = steps.characterClasses.classOf(U'c');
    expectTrue(sets.onlyWayFrom(places, other, AfterTheCall::TheEndOfTheWord).kind == PlaceSets::WayOn::Several, "what is not known yet is left to the reader");
    sets.forgetAll();
    expectTrue(!sets.areTooMany() && sets.onlyWayFrom(sets.ofThePlace(steps.calledRules.front().firstPlace), other, AfterTheCall::TheEndOfTheWord).kind == PlaceSets::WayOn::None, "and learned once the sets are forgotten");
}
