#include "Algex/WordBeginnings.hpp"

#include "Algex/ConditionAnswers.hpp"
#include "Algex/EmptinessAnalysis.hpp"
#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/Overloaded.hpp"

#include <cstddef>
#include <utility>
#include <variant>

namespace Algex {

namespace {

// The least solution of the equations "a concatenation begins as its first part does, and as the second one when the
// first may be empty", "a call begins as its rule does" and so on: they are applied until nothing changes.
class SearchOfBeginnings {
public:
    explicit SearchOfBeginnings(const KernelPattern& kernelPattern)
        : pattern(kernelPattern)
        , conditions(kernelPattern, maximumStepsOfOneEmptinessQuestion)
        , found{std::vector<WordBeginning>(kernelPattern.rules.size()), std::vector<WordBeginning>(kernelPattern.expressions.size())}
    {
    }

    WordBeginnings beginningsIn(const std::vector<RuleIndex>& rules)
    {
        const std::vector<std::vector<ExpressionIndex>> expressionsOf = expressionsOfEachRule(pattern, rules);
        findTheRepetitionsThatMayTakeNoTurn(rules, expressionsOf);
        for (int round = 0; round < mostRounds; ++round) {
            if (!someRuleGainsABeginning(rules, expressionsOf)) {
                return std::move(found);
            }
        }
        // Rules that call each other in a long circle: what they begin with is given up.
        found.ofRule.assign(pattern.rules.size(), WordBeginning{CharacterSet::everyCharacter(), true});
        someRuleGainsABeginning(rules, expressionsOf);
        return std::move(found);
    }

private:
    void findTheRepetitionsThatMayTakeNoTurn(const std::vector<RuleIndex>& rules, const std::vector<std::vector<ExpressionIndex>>& expressionsOf)
    {
        mayTakeNoTurn.assign(pattern.expressions.size(), false);
        for (std::size_t place = 0; place < rules.size(); ++place) {
            for (const ExpressionIndex expression : expressionsOf[place]) {
                const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
                if (repetition != nullptr && !isTheEmptyWord(pattern, repetition->body)) {
                    mayTakeNoTurn[expression] = conditions.mayHoldWith(AllowedValues::exactly(0), repetition->countVariable, rules[place]);
                }
            }
        }
    }

    // One round of the equations. The rules that were reached last come first: the others call them.
    bool someRuleGainsABeginning(const std::vector<RuleIndex>& rules, const std::vector<std::vector<ExpressionIndex>>& expressionsOf)
    {
        bool someBeginningChanged = false;
        for (std::size_t place = rules.size(); place-- > 0;) {
            for (const ExpressionIndex expression : expressionsOf[place]) {
                found.ofExpression[expression] = beginningOf(expression);
            }
            const WordBeginning& ofTheBody = found.ofExpression[pattern.rules[rules[place]].body];
            if (ofTheBody != found.ofRule[rules[place]]) {
                found.ofRule[rules[place]] = ofTheBody;
                someBeginningChanged = true;
            }
        }
        return someBeginningChanged;
    }

    [[nodiscard]] WordBeginning beginningOf(ExpressionIndex expression) const
    {
        return std::visit(
            Overloaded{
                [](const OneCharacter& oneCharacter) { return WordBeginning{oneCharacter.allowedCharacters, false}; },
                [&](const RuleCall& call) { return found.ofRule[call.rule]; },
                [&](const Concatenation& concatenation) { return beginningOfConcatenation(concatenation); },
                [&](const Alternative& alternative) { return beginningOfAlternative(alternative); },
                [&](const BoundRepetition& repetition) {
                    WordBeginning beginning = found.ofExpression[repetition.body];
                    beginning.mayBeTheEmptyWord = beginning.mayBeTheEmptyWord || mayTakeNoTurn[expression];
                    return beginning;
                },
            },
            pattern.expressions[expression]);
    }

    [[nodiscard]] WordBeginning beginningOfConcatenation(const Concatenation& concatenation) const
    {
        WordBeginning beginning{CharacterSet::none(), true};
        for (auto part = concatenation.parts.begin(); part != concatenation.parts.end() && beginning.mayBeTheEmptyWord; ++part) {
            const WordBeginning& ofThePart = found.ofExpression[*part];
            beginning.characters = unionOrEveryCharacter(beginning.characters, ofThePart.characters);
            beginning.mayBeTheEmptyWord = ofThePart.mayBeTheEmptyWord;
        }
        return beginning;
    }

    [[nodiscard]] WordBeginning beginningOfAlternative(const Alternative& alternative) const
    {
        WordBeginning beginning;
        for (const ExpressionIndex branch : alternative.branches) {
            const WordBeginning& ofTheBranch = found.ofExpression[branch];
            beginning.characters = unionOrEveryCharacter(beginning.characters, ofTheBranch.characters);
            beginning.mayBeTheEmptyWord = beginning.mayBeTheEmptyWord || ofTheBranch.mayBeTheEmptyWord;
        }
        return beginning;
    }

    static constexpr int mostRounds = 20;

    const KernelPattern& pattern;
    ConditionAnswers conditions;
    std::vector<bool> mayTakeNoTurn;
    WordBeginnings found;
};

}

CharacterSet unionOrEveryCharacter(const CharacterSet& first, const CharacterSet& second)
{
    constexpr std::size_t mostPieces = 64;
    CharacterSet together = first.joinedWith(second);
    return together.ranges().size() <= mostPieces ? together : CharacterSet::everyCharacter();
}

WordBeginnings wordBeginningsOf(const KernelPattern& pattern, RuleIndex startRule)
{
    return SearchOfBeginnings(pattern).beginningsIn(rulesReachableFrom(pattern, startRule));
}

}
