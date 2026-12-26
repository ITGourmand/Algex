#include "Algex/JoinedBlocks.hpp"

#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/Overloaded.hpp"
#include "Algex/TurnsWorthCounting.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <iterator>
#include <map>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

namespace {

// Parts of a concatenation that follow each other, each one a block of the same characters.
struct NeighbouringBlocks {
    std::size_t firstPart = 0;
    std::size_t endPart = 0;
    // What counts the turns of all of them once they are joined.
    VariableIndex countVariable = 0;
};

using NeighboursOfConcatenation = std::map<ExpressionIndex, std::vector<NeighbouringBlocks>>;

class BlockJoiner {
public:
    BlockJoiner(KernelPattern kernelPattern, BlocksToJoin whichBlocks)
        : pattern(std::move(kernelPattern))
        , blocksToJoin(whichBlocks)
        , worthOf(turnsWorthCounting(pattern))
        , placesOfExpression(pattern.expressions.size(), 0)
    {
    }

    KernelPattern join()
    {
        std::vector<RuleIndex> everyRule(pattern.rules.size());
        std::iota(everyRule.begin(), everyRule.end(), RuleIndex{0});
        const std::vector<std::vector<ExpressionIndex>> expressionsOf = expressionsOfEachRule(pattern, everyRule);
        for (const RuleIndex rule : everyRule) {
            chooseWhatToJoinIn(rule, expressionsOf[rule]);
        }
        if (!toJoin.empty()) {
            writeEachExpressionAgain();
        }
        return std::move(pattern);
    }

private:
    // ─── What to join ────────────────────────────────────────────────────────

    void chooseWhatToJoinIn(RuleIndex rule, std::span<const ExpressionIndex> expressions)
    {
        findTheVariablesOfOnePlace(rule, expressions);
        NeighboursOfConcatenation found;
        for (const ExpressionIndex expression : expressions) {
            if (std::vector<NeighbouringBlocks> neighbours = neighbouringBlocksIn(expression); !neighbours.empty()) {
                found.emplace(expression, std::move(neighbours));
            }
        }
        if (found.empty()) {
            return;
        }
        KernelRule changedRule = withACountForEach(found, pattern.rules[rule]);
        if (theSolverSharesThemQuickly(found, changedRule)) {
            pattern.rules[rule] = std::move(changedRule);
            toJoin.merge(found);
        }
    }

    // A part may be held by several expressions, or several times by one: it stands in as many places as they do together.
    void findTheVariablesOfOnePlace(RuleIndex rule, std::span<const ExpressionIndex> expressions)
    {
        constexpr std::size_t severalPlaces = 2;
        std::vector<std::size_t> placesOfVariable(pattern.rules[rule].variableNames.size(), 0);
        placesOfExpression[pattern.rules[rule].body] = 1;
        for (const ExpressionIndex expression : expressions | std::views::reverse) {
            const std::size_t places = placesOfExpression[expression];
            for (const ExpressionIndex part : partsOf(pattern.expressions[expression])) {
                placesOfExpression[part] = std::min(placesOfExpression[part] + places, severalPlaces);
            }
            if (const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression])) {
                placesOfVariable[repetition->countVariable] += places;
            }
        }
        countsOnePlace.assign(placesOfVariable.size(), false);
        std::ranges::transform(placesOfVariable, countsOnePlace.begin(), [](std::size_t places) { return places == 1; });
    }

    [[nodiscard]] std::vector<NeighbouringBlocks> neighbouringBlocksIn(ExpressionIndex expression) const
    {
        std::vector<NeighbouringBlocks> found;
        const Concatenation* concatenation = std::get_if<Concatenation>(&pattern.expressions[expression]);
        const std::span<const ExpressionIndex> parts = concatenation == nullptr ? std::span<const ExpressionIndex>() : concatenation->parts;
        for (std::size_t first = 0; first < parts.size();) {
            std::size_t end = first + 1;
            while (end < parts.size() && areBlocksOfTheSameCharacters(parts[first], parts[end])) {
                ++end;
            }
            if (end - first > 1) {
                found.push_back({first, end});
            }
            first = end;
        }
        return found;
    }

    [[nodiscard]] bool areBlocksOfTheSameCharacters(ExpressionIndex first, ExpressionIndex second) const
    {
        const CharacterSet* characters = charactersOfTheBlock(first);
        const CharacterSet* otherCharacters = charactersOfTheBlock(second);
        return characters != nullptr && otherCharacters != nullptr && *characters == *otherCharacters;
    }

    // Nothing when the expression is not a repetition of one character whose turns are counted to the end, or not one to join.
    [[nodiscard]] const CharacterSet* charactersOfTheBlock(ExpressionIndex expression) const
    {
        const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
        if (repetition == nullptr || !isCountedToTheEnd(expression) || (blocksToJoin == BlocksToJoin::CountedApart && !countsOnePlace[repetition->countVariable])) {
            return nullptr;
        }
        const OneCharacter* oneCharacter = std::get_if<OneCharacter>(&pattern.expressions[repetition->body]);
        return oneCharacter == nullptr ? nullptr : &oneCharacter->allowedCharacters;
    }

    // An explanation counts every turn. For an answer, turns that come back to the same few numbers are not counted.
    [[nodiscard]] bool isCountedToTheEnd(ExpressionIndex repetition) const
    {
        const Integer mostPeriod = blocksToJoin == BlocksToJoin::EveryOne ? 100 : 1;
        return !worthOf[repetition] || worthOf[repetition]->period > mostPeriod;
    }

    // ─── Their count ─────────────────────────────────────────────────────────

    // The rule with one variable more for each group of neighbours, which is the sum of the variables that count them.
    KernelRule withACountForEach(NeighboursOfConcatenation& found, KernelRule rule)
    {
        Conjunction condition{{rule.condition}};
        for (auto& [concatenation, neighbours] : found) {
            for (NeighbouringBlocks& blocks : neighbours) {
                blocks.countVariable = static_cast<VariableIndex>(rule.variableNames.size());
                rule.variableNames.push_back(std::format("#joined{}", blocks.countVariable));
                const LinearExpression count = LinearExpression::ofVariable(blocks.countVariable);
                const LinearExpression sum = sumOfTheCounts(concatenation, blocks);
                condition.operands.push_back(pattern.add(AtMostZero{differenceOf(count, sum).value()}));
                condition.operands.push_back(pattern.add(AtMostZero{differenceOf(sum, count).value()}));
            }
        }
        rule.condition = pattern.add(std::move(condition));
        return rule;
    }

    [[nodiscard]] LinearExpression sumOfTheCounts(ExpressionIndex concatenation, const NeighbouringBlocks& blocks) const
    {
        const std::vector<ExpressionIndex>& parts = std::get<Concatenation>(pattern.expressions[concatenation]).parts;
        LinearExpression sum;
        for (std::size_t part = blocks.firstPart; part < blocks.endPart; ++part) {
            const VariableIndex count = std::get<BoundRepetition>(pattern.expressions[parts[part]]).countVariable;
            sum = sumOf(sum, LinearExpression::ofVariable(count)).value();
        }
        return sum;
    }

    // Asked about some lengths, small and large. A condition with several remainders may take millions of steps, where each
    // way to share the word is a small calculation.
    [[nodiscard]] bool theSolverSharesThemQuickly(const NeighboursOfConcatenation& found, const KernelRule& rule) const
    {
        constexpr Integer fewSteps = 1000;
        constexpr Integer someLengths[] = {0, 1, 2, 3, 5, 8, 13, 21, 34, 55, 89, 1000, 10'000};
        ValuationBox valuations(rule.variableNames.size());
        try {
            for (const Integer length : someLengths) {
                for (const auto& [concatenation, neighbours] : found) {
                    for (const NeighbouringBlocks& blocks : neighbours) {
                        valuations[blocks.countVariable] = AllowedValues::exactly(length);
                    }
                }
                static_cast<void>(answerOfTheSolver(pattern, rule.condition, valuations, fewSteps));
            }
        } catch (const SolverLimitExceeded&) {
            return false;
        } catch (const std::overflow_error&) {
            return false;
        }
        return true;
    }

    // ─── The rules once they are joined ──────────────────────────────────────

    // An expression comes after its parts, so all of them are written again, in the same order.
    void writeEachExpressionAgain()
    {
        std::vector<KernelExpression> expressions = std::exchange(pattern.expressions, {});
        std::vector<ExpressionIndex> newPlaceOf;
        const auto newPlaces = [&](std::vector<ExpressionIndex>& parts) { std::ranges::transform(parts, parts.begin(), [&](ExpressionIndex part) { return newPlaceOf[part]; }); };
        for (ExpressionIndex expression = 0; expression < expressions.size(); ++expression) {
            std::visit(
                Overloaded{
                    [](const OneCharacter&) {},
                    [](const RuleCall&) {},
                    [&](Concatenation& concatenation) {
                        newPlaces(concatenation.parts);
                        if (const auto neighbours = toJoin.find(expression); neighbours != toJoin.end()) {
                            concatenation.parts = partsOnceJoined(concatenation.parts, neighbours->second);
                        }
                    },
                    [&](Alternative& alternative) { newPlaces(alternative.branches); },
                    [&](BoundRepetition& repetition) { repetition.body = newPlaceOf[repetition.body]; },
                },
                expressions[expression]);
            newPlaceOf.push_back(pattern.add(std::move(expressions[expression])));
        }
        for (KernelRule& rule : pattern.rules) {
            rule.body = newPlaceOf[rule.body];
        }
    }

    std::vector<ExpressionIndex> partsOnceJoined(std::span<const ExpressionIndex> parts, std::span<const NeighbouringBlocks> neighbours)
    {
        std::vector<ExpressionIndex> joined;
        std::size_t next = 0;
        for (const NeighbouringBlocks& blocks : neighbours) {
            std::ranges::copy(parts.subspan(next, blocks.firstPart - next), std::back_inserter(joined));
            const ExpressionIndex oneCharacter = std::get<BoundRepetition>(pattern.expressions[parts[blocks.firstPart]]).body;
            joined.push_back(pattern.add(BoundRepetition{oneCharacter, blocks.countVariable}));
            next = blocks.endPart;
        }
        std::ranges::copy(parts.subspan(next), std::back_inserter(joined));
        return joined;
    }

    KernelPattern pattern;
    BlocksToJoin blocksToJoin;
    std::vector<std::optional<WorthOfTurns>> worthOf;
    NeighboursOfConcatenation toJoin;
    // In the rule that holds it.
    std::vector<std::size_t> placesOfExpression;
    // Of the variables of the rule that is looked at: whether each one counts the turns of one place and no other.
    std::vector<bool> countsOnePlace;
};

}

KernelPattern withNeighbouringBlocksJoined(KernelPattern pattern, BlocksToJoin blocksToJoin)
{
    return BlockJoiner(std::move(pattern), blocksToJoin).join();
}

}
