#include "Algex/Algex.hpp"
#include "tools/Testing.hpp"

#include <string>
#include <string_view>
#include <variant>
#include <vector>

using namespace Algex;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

// AB = 'a'{n} 'b'{m} where n - m <= 0
KernelPattern twoBlocksWhereTheSecondIsAtLeastAsLong()
{
    KernelPattern pattern;
    const ExpressionIndex letterA = pattern.add(OneCharacter{CharacterSet::ofCharacter(U'a')});
    const ExpressionIndex letterB = pattern.add(OneCharacter{CharacterSet::ofCharacter(U'b')});
    const ExpressionIndex blockOfA = pattern.add(BoundRepetition{letterA, 0});
    const ExpressionIndex blockOfB = pattern.add(BoundRepetition{letterB, 1});
    const ExpressionIndex body = pattern.add(Concatenation{{blockOfA, blockOfB}});
    const ConditionIndex condition = pattern.add(AtMostZero{LinearExpression{0, {{0, 1}, {1, -1}}}});
    pattern.rules.push_back(KernelRule{"AB", false, body, condition, {"n", "m"}});
    return pattern;
}

bool someViolationHolds(const KernelPattern& pattern, std::string_view partOfTheMessage)
{
    for (const std::string& violation : wellFormednessViolations(pattern)) {
        if (violation.contains(partOfTheMessage)) {
            return true;
        }
    }
    return false;
}

}

TEST_CASE(kernelBuiltByHandIsWellFormedAndRecognizesItsWords)
{
    const KernelPattern pattern = twoBlocksWhereTheSecondIsAtLeastAsLong();
    expectTrue(wellFormednessViolations(pattern).empty(), "no violation");
    expectEqual(describeKernelPattern(pattern), "AB = 'a'{n} 'b'{m} where n - m <= 0\n");
    expectTrue(wordBelongsToRule(pattern, 0, U"abb") && wordBelongsToRule(pattern, 0, U"") && wordBelongsToRule(pattern, 0, U"b"), "words with at least as many b");
    expectTrue(!wordBelongsToRule(pattern, 0, U"aab") && !wordBelongsToRule(pattern, 0, U"ba"), "the other words");
}

TEST_CASE(kernelCheckRefusesReferencesThatDoNotPointBackwards)
{
    KernelPattern selfReference = twoBlocksWhereTheSecondIsAtLeastAsLong();
    std::get<Concatenation>(selfReference.expressions[4]).parts.push_back(4);
    expectTrue(someViolationHolds(selfReference, "expression 4 refers to expression 4"), "an expression that holds itself");

    KernelPattern missingRule = twoBlocksWhereTheSecondIsAtLeastAsLong();
    missingRule.add(RuleCall{7});
    expectTrue(someViolationHolds(missingRule, "calls rule 7"), "a call to a rule that does not exist");

    KernelPattern missingCondition = twoBlocksWhereTheSecondIsAtLeastAsLong();
    missingCondition.add(Negation{9});
    expectTrue(someViolationHolds(missingCondition, "condition 1 refers to condition 9"), "a condition that refers forward");

    KernelPattern missingBody = twoBlocksWhereTheSecondIsAtLeastAsLong();
    missingBody.rules[0].body = 99;
    expectTrue(someViolationHolds(missingBody, "the body of rule AB does not exist"), "a rule without body");

    KernelPattern missingStart = twoBlocksWhereTheSecondIsAtLeastAsLong();
    missingStart.startRule = 3;
    expectTrue(someViolationHolds(missingStart, "the start rule does not exist"), "a start rule that does not exist");

    expectTrue(someViolationHolds(KernelPattern{}, "the pattern has no rule"), "a pattern without rule");
}

TEST_CASE(kernelCheckRefusesVariablesTheRuleDoesNotHave)
{
    KernelPattern unknownCount = twoBlocksWhereTheSecondIsAtLeastAsLong();
    std::get<BoundRepetition>(unknownCount.expressions[3]).countVariable = 5;
    expectTrue(someViolationHolds(unknownCount, "with variable 5"), "a repetition counted by a variable that does not exist");

    KernelPattern unknownInCondition = twoBlocksWhereTheSecondIsAtLeastAsLong();
    std::get<AtMostZero>(unknownInCondition.conditions[0]).expression.scaledVariables.push_back({4, 1});
    expectTrue(someViolationHolds(unknownInCondition, "uses variable 4"), "a condition on a variable that does not exist");
}

TEST_CASE(kernelCheckRefusesABoundRepetitionInsideAnother)
{
    KernelPattern nested = twoBlocksWhereTheSecondIsAtLeastAsLong();
    const ExpressionIndex blockOfBlocks = nested.add(BoundRepetition{2, 1});
    nested.rules[0].body = blockOfBlocks;
    expectTrue(someViolationHolds(nested, "the repetition bound to n lies inside the body of another bound repetition"), "('a'{n}){m}");
}

TEST_CASE(kernelCheckRefusesABoundRepetitionThatTwoRulesHold)
{
    KernelPattern shared = twoBlocksWhereTheSecondIsAtLeastAsLong();
    const ConditionIndex always = shared.add(Conjunction{});
    shared.rules.push_back(KernelRule{"OnlyA", false, 2, always, {"k"}});
    expectTrue(someViolationHolds(shared, "rule AB and rule OnlyA hold the same bound repetition, expression 2"), "'a'{n} of AB used as the body of OnlyA");

    KernelPattern sharedInsideOneRule = twoBlocksWhereTheSecondIsAtLeastAsLong();
    sharedInsideOneRule.rules[0].body = sharedInsideOneRule.add(Concatenation{{2, 4, 2}});
    expectTrue(wellFormednessViolations(sharedInsideOneRule).empty(), "one rule may use the same repetition several times");

    KernelPattern closedPartShared = twoBlocksWhereTheSecondIsAtLeastAsLong();
    closedPartShared.rules.push_back(KernelRule{"LetterA", false, 0, closedPartShared.add(Conjunction{}), {}});
    expectTrue(wellFormednessViolations(closedPartShared).empty(), "an expression without bound repetition may serve two rules");
}

TEST_CASE(kernelCheckRefusesALinearExpressionThatIsNotInNormalForm)
{
    constexpr std::string_view violation = "a linear expression that is not in normal form";
    KernelPattern unsorted = twoBlocksWhereTheSecondIsAtLeastAsLong();
    std::get<AtMostZero>(unsorted.conditions[0]).expression.scaledVariables = {{1, -1}, {0, 1}};
    expectTrue(someViolationHolds(unsorted, violation), "variables out of order");

    KernelPattern writtenTwice = twoBlocksWhereTheSecondIsAtLeastAsLong();
    std::get<AtMostZero>(writtenTwice.conditions[0]).expression.scaledVariables = {{0, 1}, {0, 1}};
    expectTrue(someViolationHolds(writtenTwice, violation), "a variable written twice");

    KernelPattern zeroCoefficient = twoBlocksWhereTheSecondIsAtLeastAsLong();
    std::get<AtMostZero>(zeroCoefficient.conditions[0]).expression.scaledVariables = {{0, 1}, {1, 0}};
    expectTrue(someViolationHolds(zeroCoefficient, violation), "a coefficient that is zero");
}

TEST_CASE(kernelCheckRefusesTwoRulesOfTheSameName)
{
    KernelPattern twice = twoBlocksWhereTheSecondIsAtLeastAsLong();
    twice.rules.push_back(twice.rules[0]);
    expectTrue(someViolationHolds(twice, "rule AB is defined twice"), "two rules named AB");
}

TEST_CASE(kernelKnowsWhichVariablesEveryPathBinds)
{
    KernelPattern pattern = twoBlocksWhereTheSecondIsAtLeastAsLong();
    const KernelRule& rule = pattern.rules[0];
    expectTrue(variablesBoundOnEveryPath(pattern, rule, 4) == std::vector{true, true}, "a concatenation binds what its parts bind");
    const ExpressionIndex either = pattern.add(Alternative{{2, 3}});
    expectTrue(variablesBoundOnEveryPath(pattern, rule, either) == std::vector{false, false}, "an alternative binds what every branch binds");
    const ExpressionIndex sameInBoth = pattern.add(Alternative{{2, 4}});
    expectTrue(variablesBoundOnEveryPath(pattern, rule, sameInBoth) == std::vector{true, false}, "n is bound by both branches");
    const ExpressionIndex call = pattern.add(RuleCall{0});
    expectTrue(variablesBoundOnEveryPath(pattern, rule, call) == std::vector{false, false}, "a call binds nothing in the caller");
    expectTrue(containsBoundRepetition(pattern, 4) && !containsBoundRepetition(pattern, 0) && !containsBoundRepetition(pattern, call), "which expressions are open");
}

TEST_CASE(kernelDescriptionCoversEveryConstruction)
{
    KernelPattern pattern;
    const ExpressionIndex letter = pattern.add(OneCharacter{CharacterSet::ofCharacter(U'a')});
    const ExpressionIndex digit = pattern.add(OneCharacter{CharacterSet::ofRange(U'0', U'9')});
    const ExpressionIndex emptyWord = pattern.add(Concatenation{});
    const ExpressionIndex nothing = pattern.add(Alternative{});
    const ExpressionIndex call = pattern.add(RuleCall{0});
    const ExpressionIndex text = pattern.add(Concatenation{{letter, letter}});
    const ExpressionIndex choice = pattern.add(Alternative{{text, digit, emptyWord}});
    const ExpressionIndex repeatedChoice = pattern.add(BoundRepetition{choice, 0});
    const ExpressionIndex repeatedText = pattern.add(BoundRepetition{text, 1});
    const ExpressionIndex repeatedCall = pattern.add(BoundRepetition{call, 1});
    const ExpressionIndex mixed = pattern.add(Concatenation{{letter, call, digit}});
    const ExpressionIndex repeatedMixed = pattern.add(BoundRepetition{mixed, 0});
    const ExpressionIndex body = pattern.add(Concatenation{{repeatedChoice, repeatedText, repeatedCall, repeatedMixed, nothing, choice}});

    const ConditionIndex atMost = pattern.add(AtMostZero{LinearExpression{-3, {{0, 2}, {1, -1}}}});
    const ConditionIndex constant = pattern.add(AtMostZero{LinearExpression{5, {}}});
    const ConditionIndex either = pattern.add(Disjunction{{atMost, constant}});
    const ConditionIndex neither = pattern.add(Negation{either});
    const ConditionIndex always = pattern.add(Conjunction{});
    const ConditionIndex never = pattern.add(Disjunction{});
    const ConditionIndex condition = pattern.add(Conjunction{{either, neither, always, never}});
    pattern.rules.push_back(KernelRule{"R", false, body, condition, {"n", "m"}});

    expectTrue(wellFormednessViolations(pattern).empty(), "no violation");
    expectEqual(describeKernelPattern(pattern),
        "R = ('aa' | [0-9] | ''){n} 'aa'{m} R{m} ('a' R [0-9]){n} [] ('aa' | [0-9] | '') "
        "where (2*n - m - 3 <= 0 or 5 <= 0) and not (2*n - m - 3 <= 0 or 5 <= 0) and true and false\n");
}
