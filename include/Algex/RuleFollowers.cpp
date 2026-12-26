#include "Algex/RuleFollowers.hpp"

#include "Algex/CharacterSet.hpp"
#include "Algex/Overloaded.hpp"
#include "Algex/WordBeginnings.hpp"
#include "Algex/WrittenPlaces.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <set>
#include <variant>

namespace Algex {

namespace {

// What comes after a call is what may be read from its next place on and, when that may be nothing, what follows the rule
// that makes the call.
class SearchOfFollowers {
public:
    explicit SearchOfFollowers(const ReadingSteps& laidOutSteps)
        : steps(laidOutSteps)
        , follows(laidOutSteps.calledRules.size())
        , rulesCalledLastBy(laidOutSteps.calledRules.size())
        , isReached(laidOutSteps.placeCount(), false)
    {
    }

    std::vector<WhatFollows> find()
    {
        follows.front().mayBeTheEndOfTheWord = true;
        for (std::uint32_t rule = 0; rule < follows.size(); ++rule) {
            lookAtTheCallsMadeBy(rule);
        }
        passOnWhatFollowsTheCallers();
        std::vector<WhatFollows> found;
        for (const Followers& ofTheRule : follows) {
            found.push_back({CharacterTest(ofTheRule.characters), ofTheRule.mayBeTheEndOfTheWord});
        }
        return found;
    }

private:
    struct Followers {
        CharacterSet characters;
        bool mayBeTheEndOfTheWord = false;

        bool operator==(const Followers&) const = default;
    };

    struct Comes {
        CharacterSet characters;
        bool mayBeTheEndOfTheCall = false;
    };

    void lookAtTheCallsMadeBy(std::uint32_t rule)
    {
        const auto everyPlaceAfter = [](const Step& step, const auto& reach) { forEachPlaceAfter(step, reach); };
        for (const PlaceIndex place : placesReachedFrom(steps.calledRules[rule].firstPlace, everyPlaceAfter)) {
            for (const Step& step : steps.stepsFrom(place)) {
                if (const CallRule* call = std::get_if<CallRule>(&step)) {
                    letFollow(whatComesAt(call->next), call->calledRule, rule);
                    letFollow(whatComesAt(call->nextAfterTheEmptyWord), call->calledRule, rule);
                }
            }
        }
    }

    void letFollow(const Comes& comes, std::uint32_t calledRule, std::uint32_t caller)
    {
        follows[calledRule].characters = unionOrEveryCharacter(follows[calledRule].characters, comes.characters);
        if (comes.mayBeTheEndOfTheCall) {
            rulesCalledLastBy[caller].insert(calledRule);
        }
    }

    [[nodiscard]] const Comes& whatComesAt(PlaceIndex place)
    {
        const auto [known, isNew] = comesAt.try_emplace(place);
        if (isNew) {
            known->second = whatComesAtThoseReachedWithoutACharacterFrom(place);
        }
        return known->second;
    }

    [[nodiscard]] Comes whatComesAtThoseReachedWithoutACharacterFrom(PlaceIndex firstPlace)
    {
        std::vector<CharacterRange> ranges;
        const auto letCome = [&](const CharacterTest& test) { std::ranges::copy(test.characterSet().ranges(), std::back_inserter(ranges)); };
        bool mayBeTheEndOfTheCall = false;
        const auto lookAt = [&](const Step& step, const auto& reach) {
            std::visit(
                Overloaded{
                    [&](const ReadCharacter& readCharacter) { letCome(steps.characterTests[readCharacter.test]); },
                    [&](const EndCall&) { mayBeTheEndOfTheCall = true; },
                    [&](const CallRule& call) {
                        const WhatMayCome& beginning = steps.calledRules[call.calledRule].beginning;
                        letCome(beginning.characters);
                        if (beginning.mayBeTheEndOfTheCall) {
                            reach(call.nextAfterTheEmptyWord);
                        }
                    },
                    [&](const ReadBlock& readBlock) {
                        letCome(steps.characterTests[readBlock.test]);
                        reach(readBlock.next);
                    },
                    [&](const auto& stepWithoutACharacter) { reach(stepWithoutACharacter.next); },
                },
                step);
        };
        static_cast<void>(placesReachedFrom(firstPlace, lookAt));
        return {unionOrEveryCharacter(CharacterSet::ofRanges(ranges), {}), mayBeTheEndOfTheCall};
    }

    // Gives the action the steps of each place that is reached, and a way to reach others.
    template <typename Action>
    std::vector<PlaceIndex> placesReachedFrom(PlaceIndex firstPlace, const Action& lookAt)
    {
        std::vector<PlaceIndex> reached;
        const auto reach = [&](PlaceIndex place) {
            if (!isReached[place]) {
                isReached[place] = true;
                reached.push_back(place);
            }
        };
        reach(firstPlace);
        for (std::size_t next = 0; next < reached.size(); ++next) {
            for (const Step& step : steps.stepsFrom(reached[next])) {
                lookAt(step, reach);
            }
        }
        for (const PlaceIndex place : reached) {
            isReached[place] = false;
        }
        return reached;
    }

    void passOnWhatFollowsTheCallers()
    {
        std::set<std::uint32_t> callers;
        for (std::uint32_t rule = 0; rule < follows.size(); ++rule) {
            callers.insert(rule);
        }
        while (!callers.empty()) {
            const std::uint32_t caller = *callers.begin();
            callers.erase(callers.begin());
            for (const std::uint32_t calledRule : rulesCalledLastBy[caller]) {
                Followers followers{unionOrEveryCharacter(follows[calledRule].characters, follows[caller].characters), follows[calledRule].mayBeTheEndOfTheWord || follows[caller].mayBeTheEndOfTheWord};
                if (followers != follows[calledRule]) {
                    follows[calledRule] = std::move(followers);
                    callers.insert(calledRule);
                }
            }
        }
    }

    const ReadingSteps& steps;
    std::vector<Followers> follows;
    // What follows the caller may follow them.
    std::vector<std::set<std::uint32_t>> rulesCalledLastBy;
    std::map<PlaceIndex, Comes> comesAt;
    // While places are looked for.
    std::vector<bool> isReached;
};

}

std::vector<WhatFollows> whatFollowsEachRule(const ReadingSteps& steps)
{
    return SearchOfFollowers(steps).find();
}

}
