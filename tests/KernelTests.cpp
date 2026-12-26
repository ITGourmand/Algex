#include "Algex/Algex.hpp"
#include "tools/Testing.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace Algex;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

// AB = a{n}b{m} where n - m <= 0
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

// One rule for each list, which calls the rules of the list.
KernelPattern rulesThatCall(const std::vector<std::vector<RuleIndex>>& calledRulesOfEach)
{
    KernelPattern pattern;
    for (const std::vector<RuleIndex>& calledRules : calledRulesOfEach) {
        std::vector<ExpressionIndex> calls;
        for (const RuleIndex rule : calledRules) {
            calls.push_back(pattern.add(RuleCall{rule}));
        }
        const ExpressionIndex body = pattern.add(Alternative{std::move(calls)});
        pattern.rules.push_back(KernelRule{std::format("R{}", pattern.rules.size()), false, body, pattern.add(Conjunction{}), {}});
    }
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
    expectEqual(describeKernelPattern(pattern), "AB = a{n}b{m} where n - m <= 0\n");
    const ReadingSteps steps = readingStepsOf(pattern, 0);
    expectTrue(WordReader(steps).accepts(U"abb") && WordReader(steps).accepts(U"") && WordReader(steps).accepts(U"b"), "words with at least as many b");
    expectTrue(!WordReader(steps).accepts(U"aab") && !WordReader(steps).accepts(U"ba"), "the other words");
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
    expectTrue(someViolationHolds(nested, "the repetition bound to n lies inside the body of another bound repetition"), "(a{n}){m}");
}

TEST_CASE(kernelCheckRefusesABoundRepetitionThatTwoRulesHold)
{
    KernelPattern shared = twoBlocksWhereTheSecondIsAtLeastAsLong();
    const ConditionIndex always = shared.add(Conjunction{});
    shared.rules.push_back(KernelRule{"OnlyA", false, 2, always, {"k"}});
    expectTrue(someViolationHolds(shared, "rule AB and rule OnlyA hold the same bound repetition, expression 2"), "a{n} of AB used as the body of OnlyA");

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

TEST_CASE(kernelTellsThePartsOfAnExpression)
{
    const std::vector<ExpressionIndex> three{4, 2, 2};
    expectTrue(std::ranges::equal(partsOf(Concatenation{three}), three) && std::ranges::equal(partsOf(Alternative{three}), three), "in the order they are held");
    const KernelExpression repetition = BoundRepetition{7, 0};
    expectTrue(std::ranges::equal(partsOf(repetition), std::vector<ExpressionIndex>{7}), "the body");
    expectTrue(partsOf(OneCharacter{}).empty() && partsOf(RuleCall{3}).empty() && partsOf(Concatenation{}).empty(), "a character and a call have none");
}

TEST_CASE(kernelFindsTheRulesThatARuleReaches)
{
    const KernelPattern pattern = rulesThatCall({{1, 2}, {0, 1}, {3}, {}, {0}});
    std::vector<RuleIndex> reached = rulesReachableFrom(pattern, 0);
    expectEqual(reached.front(), RuleIndex{0});
    std::ranges::sort(reached);
    expectTrue(reached == std::vector<RuleIndex>{0, 1, 2, 3}, "every rule but the last one, each one once");
    expectTrue(rulesReachableFrom(pattern, 3) == std::vector<RuleIndex>{3}, "a rule that calls none reaches itself");
}

TEST_CASE(kernelKnowsWhetherSomeRuleCallsItself)
{
    expectTrue(!reachesARuleThatCallsItself(rulesThatCall({{}}), 0), "a rule that calls none");
    expectTrue(reachesARuleThatCallsItself(rulesThatCall({{0}}), 0), "a rule that calls itself");
    expectTrue(!reachesARuleThatCallsItself(rulesThatCall({{1, 2, 3}, {2, 3}, {3, 3}, {}}), 0), "rules that are called from several places");

    const KernelPattern circle = rulesThatCall({{1, 4}, {2}, {3}, {1}, {}});
    expectTrue(reachesARuleThatCallsItself(circle, 0) && reachesARuleThatCallsItself(circle, 2), "three rules in a circle, from outside and from inside");
    expectTrue(!reachesARuleThatCallsItself(circle, 4), "a rule that does not go there");
}

TEST_CASE(kernelFollowsALongChainOfCalls)
{
    constexpr RuleIndex ruleCount = 100'000;
    std::vector<std::vector<RuleIndex>> chain;
    for (RuleIndex rule = 1; rule < ruleCount; ++rule) {
        chain.push_back({rule});
    }
    chain.emplace_back();
    expectTrue(!reachesARuleThatCallsItself(rulesThatCall(chain), 0), "a chain that ends");
    chain.back().push_back(0);
    expectTrue(reachesARuleThatCallsItself(rulesThatCall(chain), 0), "a chain that comes back to its beginning");
}

TEST_CASE(kernelIsCheckedOnceHoweverOftenAPartIsShared)
{
    KernelPattern doubled;
    const ExpressionIndex letter = doubled.add(OneCharacter{CharacterSet::ofCharacter(U'a')});
    const ExpressionIndex countedLetters = doubled.add(BoundRepetition{letter, 0});
    ExpressionIndex block = countedLetters;
    ConditionIndex condition = doubled.add(AtMostZero{LinearExpression{-3, {{0, 1}}}});
    for (int doubling = 0; doubling < 70; ++doubling) {
        block = doubled.add(Concatenation{{block, block}});
        condition = doubled.add(Conjunction{{condition, condition}});
    }
    doubled.rules.push_back(KernelRule{"Doubled", false, block, condition, {"n"}});
    expectTrue(wellFormednessViolations(doubled).empty(), "seventy doublings of one part are one part to check");

    doubled.rules[0].body = doubled.add(BoundRepetition{block, 0});
    const std::vector<std::string> violations = wellFormednessViolations(doubled);
    expectEqual(violations.size(), std::size_t{1});
    expectEqual(violations[0], "rule Doubled: the repetition bound to n lies inside the body of another bound repetition");

    doubled.rules[0].body = block;
    doubled.rules[0].condition = doubled.add(Conjunction{{condition, doubled.add(AtMostZero{LinearExpression{0, {{7, 1}}}})}});
    expectTrue(someViolationHolds(doubled, "uses variable 7, which the rule does not have"), "what is wrong beside a shared part is still found");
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
    const ExpressionIndex twiceTheSame = pattern.add(Concatenation{{2, 2, either}});
    expectTrue(variablesBoundOnEveryPath(pattern, rule, twiceTheSame) == std::vector{true, false}, "a part held twice binds once");
}

TEST_CASE(kernelTakesAnExpressionWithoutPathAsBindingEveryVariable)
{
    KernelPattern pattern = twoBlocksWhereTheSecondIsAtLeastAsLong();
    const KernelRule& rule = pattern.rules[0];
    const ExpressionIndex noPath = pattern.add(Alternative{});
    expectTrue(variablesBoundOnEveryPath(pattern, rule, noPath) == std::vector{true, true}, "an alternative without branch has no path that leaves a variable unbound");
    const ExpressionIndex afterNoPath = pattern.add(Concatenation{{noPath, 0}});
    expectTrue(variablesBoundOnEveryPath(pattern, rule, afterNoPath) == std::vector{true, true}, "nor has a concatenation that holds it");
    const ExpressionIndex orNoPath = pattern.add(Alternative{{noPath, 2, noPath}});
    expectTrue(variablesBoundOnEveryPath(pattern, rule, orNoPath) == std::vector{true, false}, "beside another branch, only that branch counts");
    const ExpressionIndex emptyWord = pattern.add(Concatenation{});
    expectTrue(variablesBoundOnEveryPath(pattern, rule, emptyWord) == std::vector{false, false}, "the empty word binds nothing");
}

TEST_CASE(kernelFindsTheBoundVariablesOfARuleWithThousandsOfThem)
{
    constexpr VariableIndex variableCount = 20'000;
    KernelPattern pattern;
    const ExpressionIndex letter = pattern.add(OneCharacter{CharacterSet::ofCharacter(U'a')});
    KernelRule rule;
    std::vector<ExpressionIndex> everyRepetition;
    std::vector<ExpressionIndex> repetitionsOfEvenVariables;
    for (VariableIndex variable = 0; variable < variableCount; ++variable) {
        rule.variableNames.push_back("v" + std::to_string(variable));
        everyRepetition.push_back(pattern.add(BoundRepetition{letter, variable}));
        if (variable % 2 == 0) {
            repetitionsOfEvenVariables.push_back(everyRepetition.back());
        }
    }
    std::ranges::reverse(everyRepetition);
    const ExpressionIndex all = pattern.add(Concatenation{everyRepetition});
    const ExpressionIndex evenOnes = pattern.add(Concatenation{repetitionsOfEvenVariables});
    const std::vector<bool> boundByEither = variablesBoundOnEveryPath(pattern, rule, pattern.add(Alternative{{all, evenOnes}}));
    expectEqual(boundByEither.size(), std::size_t{variableCount});
    for (VariableIndex variable = 0; variable < variableCount; ++variable) {
        expectTrue(boundByEither[variable] == (variable % 2 == 0), "the variables that both branches bind, whatever the order of the repetitions");
    }
}

// ─── Linear expressions ──────────────────────────────────────────────────────

TEST_CASE(linearExpressionsAreCombinedVariableByVariable)
{
    const LinearExpression left{5, {{0, 2}, {2, -1}}};
    const LinearExpression right{-3, {{1, 4}, {2, 1}, {7, 9}}};
    expectTrue(sumOf(left, right) == LinearExpression{2, {{0, 2}, {1, 4}, {7, 9}}}, "a sum keeps the variables sorted and drops the one that vanishes");
    expectTrue(differenceOf(left, right) == LinearExpression{8, {{0, 2}, {1, -4}, {2, -2}, {7, -9}}}, "a difference takes the opposite of what only the right side holds");
    expectTrue(differenceOf(left, left) == LinearExpression{}, "an expression minus itself is zero");
    expectTrue(sumOf(left, LinearExpression{}) == left && differenceOf(left, LinearExpression{}) == left, "zero changes nothing");
    expectTrue(productOf(left, -3) == LinearExpression{-15, {{0, -6}, {2, 3}}} && productOf(left, 0) == LinearExpression{}, "a product scales every term, and zero leaves none");
    expectTrue(LinearExpression::ofConstant(7).isConstant() && !LinearExpression::ofVariable(3).isConstant(), "a constant holds no variable");
}

TEST_CASE(linearExpressionsLeaveTheRangeOnlyWhenTheResultDoes)
{
    constexpr Integer largest = std::numeric_limits<Integer>::max();
    constexpr Integer smallest = std::numeric_limits<Integer>::min();
    const LinearExpression largestTimesN{largest, {{0, largest}}};
    const LinearExpression smallestTimesN{smallest, {{0, smallest}}};
    const LinearExpression oneMoreN{1, {{0, 1}}};
    expectTrue(!sumOf(largestTimesN, oneMoreN) && !differenceOf(smallestTimesN, oneMoreN), "one beyond the largest and one below the smallest");
    expectTrue(sumOf(largestTimesN, smallestTimesN) == LinearExpression{-1, {{0, -1}}}, "the two ends of the range add up to minus one");
    expectTrue(differenceOf(LinearExpression{-1, {{0, -1}}}, smallestTimesN) == largestTimesN, "minus one minus the smallest integer is the largest: nothing leaves the range");
    expectTrue(!differenceOf(LinearExpression{}, smallestTimesN), "the opposite of the smallest integer does not exist");
    expectTrue(differenceOf(largestTimesN, largestTimesN) == LinearExpression{}, "the largest minus itself");
    expectTrue(!productOf(smallestTimesN, -1) && !productOf(largestTimesN, 2) && productOf(largestTimesN, -1) == LinearExpression{-largest, {{0, -largest}}}, "products at the two ends");
    expectTrue(productOf(smallestTimesN, 0) == LinearExpression{} && productOf(smallestTimesN, 1) == smallestTimesN, "zero and one never leave the range");
}

TEST_CASE(integersAreCombinedWithoutEverWrapping)
{
    constexpr Integer largest = std::numeric_limits<Integer>::max();
    constexpr Integer smallest = std::numeric_limits<Integer>::min();
    expectTrue(sumWithoutOverflow(largest, 0) == largest && !sumWithoutOverflow(largest, 1) && !sumWithoutOverflow(smallest, -1) && sumWithoutOverflow(largest, smallest) == -1, "sums");
    expectTrue(differenceWithoutOverflow(-1, smallest) == largest && !differenceWithoutOverflow(0, smallest) && !differenceWithoutOverflow(largest, -1)
            && differenceWithoutOverflow(smallest, smallest) == 0,
        "differences");
    expectTrue(productWithoutOverflow(smallest, 1) == smallest && !productWithoutOverflow(smallest, -1) && !productWithoutOverflow(3037000500, 3037000500)
            && productWithoutOverflow(3037000499, 3037000499) == 9223372030926249001,
        "products");
    expectTrue(flooredRemainder(7, 3) == 1 && flooredRemainder(-7, 3) == 2 && flooredRemainder(-6, 3) == 0 && flooredRemainder(smallest, 2) == 0 && flooredRemainder(smallest, largest) == largest - 1
            && flooredRemainder(largest, largest) == 0,
        "a remainder lies between zero and its divisor, whatever the sign of what is divided");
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
        R"(R = (aa|\d|()){n}(aa){m}<R>{m}(a<R>\d){n}[](aa|\d|()) )"
        "where (2*n - m - 3 <= 0 or 5 <= 0) and not (2*n - m - 3 <= 0 or 5 <= 0) and true and false\n");
}

TEST_CASE(kernelDescriptionCanBeReadAsRules)
{
    KernelPattern pattern;
    std::vector<ExpressionIndex> characters;
    for (const char32_t character : std::u32string_view(U"a.(<\\ \n\u0001\u00E9")) {
        characters.push_back(pattern.add(OneCharacter{CharacterSet::ofCharacter(character)}));
    }
    const ExpressionIndex text = pattern.add(Concatenation{characters});
    const ExpressionIndex onePart = pattern.add(Concatenation{{pattern.add(Alternative{{characters[0], characters[1]}})}});
    const ExpressionIndex repeatedOnePart = pattern.add(BoundRepetition{onePart, 0});
    const ExpressionIndex oneBranch = pattern.add(Alternative{{characters[0]}});
    const ExpressionIndex body = pattern.add(Concatenation{{text, repeatedOnePart, oneBranch, pattern.add(RuleCall{1})}});
    const ConditionIndex always = pattern.add(Conjunction{});
    pattern.rules.push_back(KernelRule{"", false, body, always, {"n"}});
    pattern.rules.push_back(KernelRule{"#1", true, pattern.add(BoundRepetition{characters[0], 0}), always, {"#1"}});

    expectTrue(wellFormednessViolations(pattern).empty(), "no violation");
    expectEqual(describeKernelPattern(pattern), "a\\.\\(\\<\\\\ \\n\\u{1}\u00E9(a|\\.){n}a<#1>\n#1 = a{#1}\n");
}

TEST_CASE(kernelDescriptionPutsInParenthesesTheConditionsThatHoldLessTightly)
{
    KernelPattern pattern;
    const ExpressionIndex body = pattern.add(Concatenation{{pattern.add(BoundRepetition{pattern.add(Concatenation{}), 0})}});
    const ConditionIndex first = pattern.add(AtMostZero{LinearExpression{-1, {{0, 1}}}});
    const ConditionIndex second = pattern.add(AtMostZero{LinearExpression{-2, {{0, 1}}}});
    const ConditionIndex third = pattern.add(AtMostZero{LinearExpression{-3, {{0, 1}}}});
    const ConditionIndex eitherOfTwo = pattern.add(Disjunction{{first, second}});
    const ConditionIndex bothOfTwo = pattern.add(Conjunction{{first, second}});
    const auto descriptionOf = [&](KernelCondition condition) {
        pattern.rules.assign(1, KernelRule{"R", false, body, pattern.add(std::move(condition)), {"n"}});
        return describeKernelPattern(pattern);
    };

    expectEqual(descriptionOf(Conjunction{{eitherOfTwo, third}}), "R = (){n} where (n - 1 <= 0 or n - 2 <= 0) and n - 3 <= 0\n");
    expectEqual(descriptionOf(Disjunction{{bothOfTwo, third}}), "R = (){n} where n - 1 <= 0 and n - 2 <= 0 or n - 3 <= 0\n");
    expectEqual(descriptionOf(Conjunction{{bothOfTwo, third}}), "R = (){n} where n - 1 <= 0 and n - 2 <= 0 and n - 3 <= 0\n");
    expectEqual(descriptionOf(Disjunction{{eitherOfTwo, third}}), "R = (){n} where n - 1 <= 0 or n - 2 <= 0 or n - 3 <= 0\n");
    const ConditionIndex eitherOfTwoAlone = pattern.add(Conjunction{{eitherOfTwo}});
    expectEqual(descriptionOf(Conjunction{{eitherOfTwoAlone, third}}), "R = (){n} where (n - 1 <= 0 or n - 2 <= 0) and n - 3 <= 0\n");
    expectEqual(descriptionOf(Conjunction{{eitherOfTwo}}), "R = (){n} where n - 1 <= 0 or n - 2 <= 0\n");
    expectEqual(descriptionOf(Negation{bothOfTwo}), "R = (){n} where not (n - 1 <= 0 and n - 2 <= 0)\n");
}
