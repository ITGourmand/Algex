#pragma once

#include "Algex/Integer.hpp"

#include <limits>

namespace Algex {

// The first number from `start` on that gets a yes, given that every greater number then gets one too. The greatest
// integer is taken to get one. The distance to the start is doubled until a yes comes, then halved: a number that lies
// far is found in few questions.
template <typename Question>
Integer firstNumberWithAYes(Integer start, const Question& isAnsweredByYes)
{
    constexpr Integer greatestInteger = std::numeric_limits<Integer>::max();
    const auto numberAtDistance = [&](Integer distance) { return sumWithoutOverflow(start, distance).value_or(greatestInteger); };
    Integer distance = 0;
    Integer distanceOfTheLastNo = -1;
    while (numberAtDistance(distance) != greatestInteger && !isAnsweredByYes(numberAtDistance(distance))) {
        distanceOfTheLastNo = distance;
        distance = 2 * distance + 1;
    }
    while (distance - distanceOfTheLastNo > 1) {
        const Integer middle = distanceOfTheLastNo + (distance - distanceOfTheLastNo) / 2;
        (isAnsweredByYes(numberAtDistance(middle)) ? distance : distanceOfTheLastNo) = middle;
    }
    return numberAtDistance(distance);
}

}
