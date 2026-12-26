#include "Algex/AlikeParts.hpp"

#include "Algex/ConditionParts.hpp"
#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <span>
#include <utility>
#include <variant>

namespace Algex {

namespace {

enum KindOfPart : Integer { Characters, Sequence, Choice, Loop, NamedRule, LikeNoOther };

}

AlikeParts::AlikeParts(const KernelPattern& kernelPattern, const ReadingPlan& planOfTheReading)
    : pattern(kernelPattern)
    , plan(planOfTheReading)
    , numberOfPart(kernelPattern.expressions.size())
{
}

std::uint32_t AlikeParts::numberOf(ExpressionIndex part)
{
    if (!numberOfPart[part]) {
        const std::span<const ExpressionIndex> parts = partsOf(pattern.expressions[part]);
        const bool isAnotherPartAndNothingElse = parts.size() == 1 && !std::holds_alternative<BoundRepetition>(pattern.expressions[part]);
        numberOfPart[part] = isAnotherPartAndNothingElse ? numberOf(parts.front()) : numberOfThoseWith(contentOf(part));
    }
    return *numberOfPart[part];
}

std::uint32_t AlikeParts::numberOfThoseWith(Content content)
{
    return numberOfContent.try_emplace(std::move(content), static_cast<std::uint32_t>(numberOfContent.size())).first->second;
}

AlikeParts::Content AlikeParts::contentOf(ExpressionIndex part)
{
    const auto contentOfEach = [&](KindOfPart kind, std::span<const ExpressionIndex> parts) {
        Content content{kind};
        for (const ExpressionIndex each : parts) {
            content.push_back(numberOf(each));
        }
        return content;
    };
    return std::visit(
        Overloaded{
            [](const OneCharacter& oneCharacter) {
                Content content{Characters};
                for (const CharacterRange& range : oneCharacter.allowedCharacters.ranges()) {
                    content.insert(content.end(), {range.first, range.last});
                }
                return content;
            },
            [&](const Concatenation& concatenation) { return contentOfEach(Sequence, concatenation.parts); },
            [&](const Alternative& alternative) { return contentOfEach(Choice, alternative.branches); },
            [&](const RuleCall& call) { return contentOfCall(part, call.rule); },
            // The rule that holds it counts its turns.
            [&](const BoundRepetition&) { return Content{LikeNoOther, part}; },
        },
        pattern.expressions[part]);
}

// The reader reads a rule that is called once, whoever calls it, and what comes after each call is worth telling from what
// comes after the others (CallsToItself).
AlikeParts::Content AlikeParts::contentOfCall(ExpressionIndex part, RuleIndex rule)
{
    if (plan.isCalled(rule)) {
        return {LikeNoOther, part};
    }
    return contentOfLoop(pattern.rules[rule]).value_or(Content{NamedRule, rule});
}

// The rule of x*, x+ or x{2,4} asks at most two things of the number of turns: the least one and the greatest one. Nothing
// for a rule that is written otherwise.
std::optional<AlikeParts::Content> AlikeParts::contentOfLoop(const KernelRule& loop)
{
    const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[loop.body]);
    if (!loop.isGenerated || repetition == nullptr) {
        return std::nullopt;
    }
    const ConditionParts parts = partsOfTheConditionOf(loop, pattern);
    const std::vector<ConditionIndex>& bounds = parts.aboutOneVariable[repetition->countVariable];
    const auto isABound = [&](ConditionIndex part) { return std::holds_alternative<AtMostZero>(pattern.conditions[part]); };
    if (loop.variableNames.size() != 1 || !parts.aboutNone.empty() || !std::ranges::all_of(bounds, isABound)) {
        return std::nullopt;
    }
    Content content{Loop, numberOf(repetition->body)};
    for (const ConditionIndex part : bounds) {
        const LinearExpression& bound = std::get<AtMostZero>(pattern.conditions[part]).expression;
        content.insert(content.end(), {bound.constant, bound.scaledVariables.front().coefficient});
    }
    return content;
}

}
