#include "Algex/Algex.hpp"
#include "Algex/Readings.hpp"
#include "tools/PatternTesting.hpp"

#include <cstddef>
#include <set>
#include <tuple>
#include <vector>

using namespace Algex;
using PatternTesting::RepeatableRandom;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

constexpr auto exactly = AllowedValues::exactly;
constexpr auto atLeast = AllowedValues::atLeast;

using Counts = std::vector<AllowedValues>;

Counts countsOf(const Readings& readings, std::size_t index)
{
    return {readings.countsOf(index).begin(), readings.countsOf(index).end()};
}

}

TEST_CASE(readingsAreKeptOnce)
{
    Readings readings;
    for (int time = 0; time < 2; ++time) {
        readings.add(0, 7, Counts{exactly(1), atLeast(2)});
        readings.add(0, 7, Counts{exactly(2), atLeast(2)});
        readings.add(0, 7, Counts{exactly(1), exactly(2)});
        readings.add(1, 7, Counts{});
        readings.add(1, 8, Counts{});
    }
    expectEqual(readings.size(), std::size_t{5});
    expectTrue(readings[1].call == 0 && readings[1].place == 7 && countsOf(readings, 1) == Counts{exactly(2), atLeast(2)}, "a reading and its counts");
    expectTrue(countsOf(readings, 2) == Counts{exactly(1), exactly(2)} && countsOf(readings, 3).empty() && countsOf(readings, 4).empty(), "each one with its own number of counts");
    readings.clear();
    expectTrue(readings.isEmpty(), "none is left");
    readings.add(0, 7, Counts{exactly(1), atLeast(2)});
    expectEqual(readings.size(), std::size_t{1});
}

TEST_CASE(readingsThatFollowEachOtherAreOne)
{
    Readings readings;
    for (const Integer value : {4, 5, 3, 6, 4}) {
        readings.addToTheLastOneOfItsPlace(0, 7, Counts{exactly(value), exactly(1)});
    }
    expectEqual(readings.size(), std::size_t{1});
    expectTrue(countsOf(readings, 0) == Counts{{3, 6}, exactly(1)}, "every value from the least one to the greatest one");
    readings.addToTheLastOneOfItsPlace(0, 7, Counts{atLeast(7), exactly(1)});
    expectTrue(readings.size() == 1 && countsOf(readings, 0) == Counts{atLeast(3), exactly(1)}, "and a range without end");
}

TEST_CASE(readingThatHoldsAnotherStandsForBoth)
{
    Readings readings;
    readings.addToTheLastOneOfItsPlace(0, 7, Counts{atLeast(1), {0, 16}});
    readings.addToTheLastOneOfItsPlace(0, 7, Counts{atLeast(2), {3, 9}});
    expectTrue(readings.size() == 1 && countsOf(readings, 0) == Counts{atLeast(1), {0, 16}}, "one that is held adds nothing");
    readings.addToTheLastOneOfItsPlace(0, 7, Counts{atLeast(0), {0, 17}});
    expectTrue(readings.size() == 1 && countsOf(readings, 0) == Counts{atLeast(0), {0, 17}}, "one that holds the other takes its place");
    readings.addToTheLastOneOfItsPlace(0, 7, Counts{atLeast(1), {0, 18}});
    expectEqual(readings.size(), std::size_t{2});
    readings.addToTheLastOneOfItsPlace(0, 7, Counts{atLeast(5), {0, 5}});
    readings.joinThoseOfEachPlace();
    expectEqual(readings.size(), std::size_t{2});
}

TEST_CASE(readingsStayApartWhenPuttingThemTogetherWouldAddAValue)
{
    Readings readings;
    readings.addToTheLastOneOfItsPlace(0, 7, Counts{exactly(1), exactly(1)});
    readings.addToTheLastOneOfItsPlace(0, 7, Counts{exactly(3), exactly(1)});
    readings.addToTheLastOneOfItsPlace(0, 7, Counts{exactly(4), exactly(2)});
    readings.addToTheLastOneOfItsPlace(0, 8, Counts{exactly(5), exactly(2)});
    readings.addToTheLastOneOfItsPlace(1, 8, Counts{exactly(6), exactly(2)});
    expectEqual(readings.size(), std::size_t{5});
    readings.addToTheLastOneOfItsPlace(0, 7, Counts{exactly(4), exactly(3)});
    expectTrue(readings.size() == 5 && countsOf(readings, 2) == Counts{exactly(4), {2, 3}}, "the last one of the place takes the value that follows its own");
}

TEST_CASE(readingsThatFollowEachOtherAreJoinedWhateverTheirOrder)
{
    Readings readings;
    for (const Integer value : {0, 50, 1, 51, 3, 53, 2, 52}) {
        readings.addToTheLastOneOfItsPlace(0, 7, Counts{exactly(1), exactly(value)});
        readings.addToTheLastOneOfItsPlace(0, 8, Counts{exactly(value), exactly(value % 2)});
        readings.addToTheLastOneOfItsPlace(1, 7, Counts{exactly(value)});
    }
    readings.addToTheLastOneOfItsPlace(2, 7, Counts{});
    readings.joinThoseOfEachPlace();
    std::set<std::tuple<CallIndex, PlaceIndex, Counts>> found;
    for (std::size_t index = 0; index < readings.size(); ++index) {
        found.insert({readings[index].call, readings[index].place, countsOf(readings, index)});
    }
    const std::set<std::tuple<CallIndex, PlaceIndex, Counts>> expected{
        {0, 7, {exactly(1), {0, 3}}}, {0, 7, {exactly(1), {50, 53}}},
        {0, 8, {exactly(0), exactly(0)}}, {0, 8, {exactly(1), exactly(1)}}, {0, 8, {exactly(2), exactly(0)}}, {0, 8, {exactly(3), exactly(1)}},
        {0, 8, {exactly(50), exactly(0)}}, {0, 8, {exactly(51), exactly(1)}}, {0, 8, {exactly(52), exactly(0)}}, {0, 8, {exactly(53), exactly(1)}},
        {1, 7, {{0, 3}}}, {1, 7, {{50, 53}}},
        {2, 7, {}},
    };
    expectTrue(found == expected && readings.size() == expected.size(), "two ranges for one count, and none where the other count changes too");
    readings.add(1, 7, Counts{{0, 3}});
    expectEqual(readings.size(), expected.size());
}

// Whatever is put together, and however many times the slots are taken again, the readings stand for the valuations that
// were added and for no other.
TEST_CASE(readingsStandForWhatWasAdded)
{
    using Valuation = std::tuple<CallIndex, PlaceIndex, Integer, Integer>;
    RepeatableRandom random(27122026);
    Readings readings;
    for (int round = 0; round < 200; ++round) {
        readings.clear();
        std::set<Valuation> added;
        for (int count = random.between(0, 300); count > 0; --count) {
            const CallIndex call = random.below(3);
            const PlaceIndex place = random.below(4);
            const Integer first = random.between(0, 9);
            const Integer second = random.between(0, 3);
            added.insert({call, place, first, second});
            if (random.oneTimeIn(3)) {
                readings.add(call, place, Counts{exactly(first), exactly(second)});
            } else {
                readings.addToTheLastOneOfItsPlace(call, place, Counts{exactly(first), exactly(second)});
            }
            if (random.oneTimeIn(50)) {
                readings.joinThoseOfEachPlace();
            }
        }
        std::set<Valuation> found;
        for (std::size_t index = 0; index < readings.size(); ++index) {
            const Counts counts = countsOf(readings, index);
            for (Integer first = counts[0].least; first <= counts[0].most; ++first) {
                for (Integer second = counts[1].least; second <= counts[1].most; ++second) {
                    found.insert({readings[index].call, readings[index].place, first, second});
                }
            }
        }
        expectTrue(found == added, "the same valuations");
    }
}
