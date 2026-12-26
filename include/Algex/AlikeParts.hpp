#pragma once

#include "Algex/Integer.hpp"
#include "Algex/Kernel.hpp"
#include "Algex/ReadingPlan.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace Algex {

// Gives the same number to the parts of a pattern that are worth reading once when several branches begin with them: they
// read the same words, and nothing tells afterwards which one was read. The spaces of ` *a| *b` are such parts.
class AlikeParts {
public:
    AlikeParts(const KernelPattern& kernelPattern, const ReadingPlan& planOfTheReading);

    [[nodiscard]] std::uint32_t numberOf(ExpressionIndex part);

private:
    // The kind of the part, then what it is made of. Two parts are alike when they have the same content.
    using Content = std::vector<Integer>;

    [[nodiscard]] std::uint32_t numberOfThoseWith(Content content);
    [[nodiscard]] Content contentOf(ExpressionIndex part);
    [[nodiscard]] Content contentOfCall(ExpressionIndex part, RuleIndex rule);
    [[nodiscard]] std::optional<Content> contentOfLoop(const KernelRule& loop);

    const KernelPattern& pattern;
    const ReadingPlan& plan;
    std::vector<std::optional<std::uint32_t>> numberOfPart;
    std::map<Content, std::uint32_t> numberOfContent;
};

}
