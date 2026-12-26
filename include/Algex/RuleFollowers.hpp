#pragma once

#include "Algex/ReadingSteps.hpp"

#include <vector>

namespace Algex {

// What may come once a call of each rule is over, whoever made it. The steps must be laid out.
[[nodiscard]] std::vector<WhatFollows> whatFollowsEachRule(const ReadingSteps& steps);

}
