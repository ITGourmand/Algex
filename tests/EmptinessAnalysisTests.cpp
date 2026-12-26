#include "Algex/Algex.hpp"
#include "tools/LanguageEnumeration.hpp"
#include "tools/PatternTesting.hpp"
#include "tools/RandomKernels.hpp"
#include "tools/RandomRules.hpp"

#include <algorithm>
#include <cstddef>
#include <deque>
#include <expected>
#include <format>
#include <source_location>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace Algex;
using PatternTesting::expectDiagnosticAt;
using PatternTesting::kernelOf;
using PatternTesting::RepeatableRandom;
using PatternTesting::TestedRules;
using PatternTesting::warningsOf;
using Testing::expectEqual;
using Testing::expectTrue;

namespace {

using Names = std::vector<std::string>;

// The names of the written rules that the analysis finds without word, in the order it gives them.
Names rulesWithoutWordOf(const TestedRules& rules, std::source_location location = std::source_location::current())
{
    const KernelPattern kernel = kernelOf(rules, location);
    Names names;
    for (const RuleWithoutWord& found : rulesThatMatchNoWord(kernel)) {
        if (!kernel.rules[found.rule].isGenerated) {
            names.push_back(kernel.rules[found.rule].name);
        }
    }
    return names;
}

// What the analysis says of the first rule, which must be without word.
RuleWithoutWord whyTheFirstRuleMatchesNoWord(const TestedRules& rules, std::source_location location = std::source_location::current())
{
    const std::vector<RuleWithoutWord> found = rulesThatMatchNoWord(kernelOf(rules, location));
    if (found.empty() || found.front().rule != 0) {
        throw Testing::FailedExpectation{"the first rule should match no word", location};
    }
    return found.front();
}

// The messages of the warnings, without their place.
Names warningMessagesOf(const std::expected<Pattern, Diagnostics>& compilation, std::source_location location = std::source_location::current())
{
    Names messages;
    for (const Diagnostic& warning : warningsOf(compilation, location)) {
        messages.push_back(warning.message);
    }
    return messages;
}

constexpr std::string_view conditionBeyondTheSolver = "1000000007*n == 999999937*m + 1";

// What the enumeration takes for granted about what an expression goes through.
struct Assumptions {
    std::vector<bool> ruleMatchesSomeWord;
    bool setWithoutCharacterMatches = false;
};

// Whether the expression matches a word under the valuation, when these rules do and the others do not.
bool matchesSomeWord(const KernelPattern& pattern, const Assumptions& assumptions, ExpressionIndex expression, const std::vector<Integer>& valuation)
{
    const auto matches = [&](ExpressionIndex part) { return matchesSomeWord(pattern, assumptions, part, valuation); };
    return std::visit(
        Overloaded{
            [&](const OneCharacter& oneCharacter) { return assumptions.setWithoutCharacterMatches || !oneCharacter.allowedCharacters.isEmpty(); },
            [&](const Concatenation& concatenation) { return std::ranges::all_of(concatenation.parts, matches); },
            [&](const Alternative& alternative) {
                return std::ranges::any_of(alternative.branches, matches) || (assumptions.setWithoutCharacterMatches && alternative.branches.empty());
            },
            [&](const RuleCall& call) -> bool { return assumptions.ruleMatchesSomeWord[call.rule]; },
            [&](const BoundRepetition& repetition) { return valuation[repetition.countVariable] == 0 || matches(repetition.body); },
        },
        pattern.expressions[expression]);
}

// Whether some valuation with values up to the limit passes the test.
template <class Test>
bool someValuationUpTo(Integer limit, std::size_t variableCount, const Test& test)
{
    std::vector<Integer> valuation(variableCount, 0);
    for (;;) {
        if (test(valuation)) {
            return true;
        }
        std::size_t variable = 0;
        while (variable < valuation.size() && valuation[variable] == limit) {
            valuation[variable] = 0;
            ++variable;
        }
        if (variable == valuation.size()) {
            return false;
        }
        ++valuation[variable];
    }
}

bool someValuationUpToSatisfiesTheCondition(const KernelPattern& pattern, const KernelRule& rule, Integer limit)
{
    return someValuationUpTo(limit, rule.variableNames.size(), [&](const std::vector<Integer>& valuation) { return LanguageEnumeration::conditionHolds(pattern, rule.condition, valuation); });
}

bool someValuationUpToGivesTheBodyAWord(const KernelPattern& pattern, const Assumptions& assumptions, const KernelRule& rule, Integer limit)
{
    return someValuationUpTo(limit, rule.variableNames.size(), [&](const std::vector<Integer>& valuation) { return matchesSomeWord(pattern, assumptions, rule.body, valuation); });
}

bool someValuationUpToGivesAWord(const KernelPattern& pattern, const Assumptions& assumptions, const KernelRule& rule, Integer limit)
{
    return someValuationUpTo(limit, rule.variableNames.size(), [&](const std::vector<Integer>& valuation) {
        return LanguageEnumeration::conditionHolds(pattern, rule.condition, valuation) && matchesSomeWord(pattern, assumptions, rule.body, valuation);
    });
}

// The rules that match some word, found without solver: rules are added to the ones taken for granted until nothing
// changes.
std::vector<bool> rulesThatMatchSomeWordByEnumeration(const KernelPattern& pattern, Integer limit, Assumptions assumptions = {})
{
    assumptions.ruleMatchesSomeWord.resize(pattern.rules.size(), false);
    bool someRuleWasAdded = true;
    while (someRuleWasAdded) {
        someRuleWasAdded = false;
        for (RuleIndex rule = 0; rule < pattern.rules.size(); ++rule) {
            if (!assumptions.ruleMatchesSomeWord[rule] && someValuationUpToGivesAWord(pattern, assumptions, pattern.rules[rule], limit)) {
                assumptions.ruleMatchesSomeWord[rule] = true;
                someRuleWasAdded = true;
            }
        }
    }
    return assumptions.ruleMatchesSomeWord;
}

// The reason that the analysis gives for a rule without word, checked by enumeration: its cause, that what it says
// blocks the rule matches no word, and that the rule would match a word if all of it did.
void expectTheReasonToHold(const KernelPattern& pattern, const std::vector<bool>& ruleMatchesSomeWord, const RuleWithoutWord& found, Integer limit,
    std::source_location location = std::source_location::current())
{
    const KernelRule& rule = pattern.rules[found.rule];
    const std::string description = std::format("rule {} of\n{}", rule.name, describeKernelPattern(pattern));
    const bool conditionHasSolution = someValuationUpToSatisfiesTheCondition(pattern, rule, limit);
    const bool bodyMatchesUnderSomeValuation = someValuationUpToGivesTheBodyAWord(pattern, {ruleMatchesSomeWord, false}, rule, limit);
    switch (found.cause) {
    case EmptinessCause::ConditionHasNoSolution:
        expectTrue(!conditionHasSolution && found.blockingRules.empty() && !found.isBlockedByAnEmptyCharacterSet, "the condition has no solution: " + description, location);
        return;
    case EmptinessCause::EveryWayIsBlocked: expectTrue(conditionHasSolution && !bodyMatchesUnderSomeValuation, "every way is blocked: " + description, location); break;
    case EmptinessCause::EveryWayTheConditionAllowsIsBlocked:
        expectTrue(conditionHasSolution && bodyMatchesUnderSomeValuation, "only the ways that the condition allows are blocked: " + description, location);
        break;
    }
    Assumptions withoutWhatBlocks{ruleMatchesSomeWord, found.isBlockedByAnEmptyCharacterSet};
    expectTrue(!found.blockingRules.empty() || found.isBlockedByAnEmptyCharacterSet, "something blocks the rule: " + description, location);
    for (const RuleIndex blockingRule : found.blockingRules) {
        expectTrue(!ruleMatchesSomeWord[blockingRule], "what blocks is a rule without word: " + description, location);
        withoutWhatBlocks.ruleMatchesSomeWord[blockingRule] = true;
    }
    expectTrue(rulesThatMatchSomeWordByEnumeration(pattern, limit, withoutWhatBlocks)[found.rule], "the rule would match a word if what blocks it did: " + description, location);
}

}

// ─── Which rules match no word ───────────────────────────────────────────────

TEST_CASE(emptinessAnalysisNamesNoRuleOfAPatternWhoseRulesMatchWords)
{
    for (const char* expression : {"a", "()", "a*", "[]*", "[]?", "a|[]", "[]{,3}", "a{n}b{n}c{n}", "(a{n}|x)c{n}", "(a{n}b){3}"}) {
        expectTrue(rulesWithoutWordOf(expression).empty(), std::format("{} matches a word", expression));
    }
    expectTrue(rulesWithoutWordOf({"a{n}b{m}a{p}", "p == n + m"}).empty(), "the sum of two blocks");
    expectTrue(rulesWithoutWordOf({"a{n}b{n-2}", "n % 3 == 1"}).empty(), "a computed count and a remainder that agree");
    expectTrue(rulesWithoutWordOf({{"S", R"(\(<S>\)<S>|())"}}).empty(), "a rule that calls itself and can do without");
    expectTrue(rulesWithoutWordOf({{"S", "<S>a|b"}}).empty(), "left recursion with a way out");
    expectTrue(rulesWithoutWordOf({{"Lines", "<Line>*"}, {"Line", "a{n}b{n};"}}).empty(), "a rule and the rule it repeats");
}

TEST_CASE(emptinessAnalysisFindsARuleThatAlwaysCallsItself)
{
    expectEqual(rulesWithoutWordOf({{"Group", R"(\[<Group>\])"}}), Names{"Group"});
    expectEqual(rulesWithoutWordOf({{"Group", R"(\[<Group>+\])"}}), Names{"Group"});
    expectEqual(rulesWithoutWordOf({{"Group", R"(\[<Group>{7}\])"}}), Names{"Group"});
    expectEqual(rulesWithoutWordOf({{"Group", R"(\[<Group>{2,}\])"}}), Names{"Group"});
    expectEqual(rulesWithoutWordOf({{"Group", R"(\[<Group>{n}\])", "1 <= n < 8"}}), Names{"Group"});
    expectEqual(rulesWithoutWordOf({{"A", "<A>"}}), Names{"A"});
    expectEqual(rulesWithoutWordOf({{"A", "<A>a|b<A>"}}), Names{"A"});

    expectTrue(rulesWithoutWordOf({{"Group", R"(\[<Group>*\])"}}).empty(), "zero turns end the recursion");
    expectTrue(rulesWithoutWordOf({{"Group", R"(\[<Group>?\])"}}).empty(), "so does an optional call");
    expectTrue(rulesWithoutWordOf({{"Group", R"(\[<Group>{,7}\])"}}).empty(), "and a count that may be zero");
    expectTrue(rulesWithoutWordOf({{"Group", R"(\[<Group>{n}\])", "n < 8"}}).empty(), "n may be zero");
    expectTrue(rulesWithoutWordOf({{"Group", R"(\[<Group>\]|x)"}}).empty(), "one branch makes no call");
}

TEST_CASE(emptinessAnalysisFollowsRulesThatCallEachOther)
{
    expectEqual(rulesWithoutWordOf({{"First", "x<Second>"}, {"Second", "y<First>"}}), (Names{"First", "Second"}));
    expectTrue(rulesWithoutWordOf({{"First", "x<Second>"}, {"Second", "y<First>|z"}}).empty(), "the second rule ends the circle");
    expectTrue(rulesWithoutWordOf({{"First", "x<Second>|z"}, {"Second", "y<First>"}}).empty(), "the first rule ends the circle");
    expectEqual(rulesWithoutWordOf({{"A", "<B>"}, {"B", "<C>"}, {"C", "<A>"}}), (Names{"A", "B", "C"}));
    expectTrue(rulesWithoutWordOf({{"A", "<B>|x"}, {"B", "<C>y"}, {"C", "<A>z"}}).empty(), "a circle of three with a way out in the first");
    expectTrue(rulesWithoutWordOf({{"A", "<B>"}, {"B", "<C>y"}, {"C", "<A>z|<D>"}, {"D", "d{n}", "n >= 2"}}).empty(), "the way out is four rules away");
    expectEqual(rulesWithoutWordOf({{"A", "<B>|<C>"}, {"B", "b<B>"}, {"C", "c"}}), Names{"B"});
    expectEqual(rulesWithoutWordOf({{"A", "<B><C>"}, {"B", "b<B>"}, {"C", "c"}}), (Names{"A", "B"}));
}

TEST_CASE(emptinessAnalysisLooksThroughTheLoopsOfARule)
{
    expectEqual(rulesWithoutWordOf({{"A", "<B>+"}, {"B", "[]"}}), (Names{"A", "B"}));
    expectEqual(rulesWithoutWordOf({{"A", "x<B>{2,}"}, {"B", "[]"}}), (Names{"A", "B"}));
    expectEqual(rulesWithoutWordOf({{"A", "(a{n}<B>){2}"}, {"B", "[]"}}), (Names{"A", "B"}));
    expectEqual(rulesWithoutWordOf({{"A", "((<B>x)+y)+"}, {"B", "[]"}}), (Names{"A", "B"}));
    for (const char* expression : {"<B>*", "<B>?", "<B>{,3}", "<B>{0,2}", "(<B>x)*y", "(a{n}<B>){0,2}", "((<B>x)+y)*"}) {
        expectEqual(rulesWithoutWordOf({{"A", expression}, {"B", "[]"}}), Names{"B"});
    }
    expectEqual(whyTheFirstRuleMatchesNoWord({{"A", "(a{n}<B>){3}"}, {"B", "[]"}}).blockingRules, std::vector<RuleIndex>{1});

    const KernelPattern withALoop = kernelOf({{"A", "x(<B>y)+"}, {"B", "[]"}});
    const std::vector<RuleWithoutWord> found = rulesThatMatchNoWord(withALoop);
    expectEqual(found.size(), std::size_t{3});
    expectTrue(found[0].cause == EmptinessCause::EveryWayIsBlocked && found[0].blockingRules == std::vector<RuleIndex>{2} && withALoop.rules[2].isGenerated,
        "the rule is blocked by its loop, which is a rule of its own in the kernel");
    expectTrue(found[2].cause == EmptinessCause::EveryWayTheConditionAllowsIsBlocked && found[2].blockingRules == std::vector<RuleIndex>{1},
        "the loop needs one turn at least, and every turn calls B");
}

// ─── Why a rule matches no word ──────────────────────────────────────────────

TEST_CASE(emptinessAnalysisTellsTheThreeCausesApart)
{
    const RuleWithoutWord withoutSolution = whyTheFirstRuleMatchesNoWord({"a{n}b{m}", "n < m and m < n"});
    expectTrue(withoutSolution.cause == EmptinessCause::ConditionHasNoSolution && withoutSolution.blockingRules.empty() && !withoutSolution.isBlockedByAnEmptyCharacterSet,
        "no values satisfy the condition");

    const RuleWithoutWord alwaysBlocked = whyTheFirstRuleMatchesNoWord("a[]b");
    expectTrue(alwaysBlocked.cause == EmptinessCause::EveryWayIsBlocked && alwaysBlocked.blockingRules.empty() && alwaysBlocked.isBlockedByAnEmptyCharacterSet,
        "a set without character on the only way");

    const RuleWithoutWord blockedByTheCondition = whyTheFirstRuleMatchesNoWord({"a{n}[]{n}b", "n >= 1"});
    expectTrue(blockedByTheCondition.cause == EmptinessCause::EveryWayTheConditionAllowsIsBlocked && blockedByTheCondition.isBlockedByAnEmptyCharacterSet,
        "the condition asks for a turn of what matches nothing");
    expectTrue(rulesWithoutWordOf({"a{n}[]{n}b", "n <= 3"}).empty(), "with zero turns the set is not on the way");

    expectTrue(whyTheFirstRuleMatchesNoWord({"[]a{n}", "n < 0"}).cause == EmptinessCause::ConditionHasNoSolution, "a condition without solution is said first");
    expectTrue(whyTheFirstRuleMatchesNoWord({"a{n}b{n-2}", "n < 2"}).cause == EmptinessCause::ConditionHasNoSolution, "a computed count is part of the condition");
    expectTrue(whyTheFirstRuleMatchesNoWord({"a{n}", "n % 3 == 5"}).cause == EmptinessCause::ConditionHasNoSolution, "a remainder is below its divisor");
}

TEST_CASE(emptinessAnalysisNamesOnlyWhatStandsInTheWay)
{
    const TestedRules avoidable{{"A", "(<B>|x)<C>"}, {"B", "[]"}, {"C", "[]"}};
    expectEqual(whyTheFirstRuleMatchesNoWord(avoidable).blockingRules, std::vector<RuleIndex>{2});
    const TestedRules either{{"A", "<C>|y<B>"}, {"B", "[]"}, {"C", "[]"}};
    expectEqual(whyTheFirstRuleMatchesNoWord(either).blockingRules, (std::vector<RuleIndex>{2, 1}));
    const TestedRules calledTwice{{"A", "<B>x<B>|<B>"}, {"B", "[]"}};
    expectEqual(whyTheFirstRuleMatchesNoWord(calledTwice).blockingRules, std::vector<RuleIndex>{1});
    const TestedRules itselfOrAnother{{"A", "a<A>|<B>"}, {"B", "[]"}};
    expectEqual(whyTheFirstRuleMatchesNoWord(itselfOrAnother).blockingRules, (std::vector<RuleIndex>{0, 1}));

    const RuleWithoutWord besideARuleWithWords = whyTheFirstRuleMatchesNoWord({{"A", "<B>[]"}, {"B", "b"}});
    expectTrue(besideARuleWithWords.blockingRules.empty() && besideARuleWithWords.isBlockedByAnEmptyCharacterSet, "a rule that matches words is not in the way");
    const RuleWithoutWord underATurnThatMayBeZero = whyTheFirstRuleMatchesNoWord({{"A", "<B>{n}<C>{m}", "m >= 1"}, {"B", "[]"}, {"C", "[]"}});
    expectTrue(underATurnThatMayBeZero.cause == EmptinessCause::EveryWayTheConditionAllowsIsBlocked, "n may be zero, m may not");
    expectEqual(underATurnThatMayBeZero.blockingRules, (std::vector<RuleIndex>{1, 2}));
}

TEST_CASE(emptinessAnalysisSaysNothingOfWhatIsBeyondTheSolver)
{
    const std::string beyond(conditionBeyondTheSolver);
    expectTrue(rulesWithoutWordOf({"a{n}b{m}", beyond}).empty(), "a question that takes too many steps is left without answer");
    expectTrue(rulesWithoutWordOf({{"A", "<B>x"}, {"B", "a{n}b{m}", beyond}}).empty(), "and so is the rule that calls it");
    expectEqual(rulesWithoutWordOf({{"A", "<B>|<C>"}, {"B", "a{n}b{m}", beyond}, {"C", "c<C>"}}), Names{"C"});

    const RuleWithoutWord blockedWhateverTheCondition = whyTheFirstRuleMatchesNoWord({"[]a{n}b{m}", beyond});
    expectTrue(blockedWhateverTheCondition.cause == EmptinessCause::EveryWayIsBlocked, "a rule that is blocked needs no solver");
    expectTrue(rulesWithoutWordOf({"a{n}b{m}", "3037000500*n == 3037000499*m + 1"}).empty(), "numbers that leave 64 bits on the way give no answer either");
    expectTrue(warningsOf(Pattern::compile("a{n}b{m}", conditionBeyondTheSolver)).empty(), "and the compilation says nothing");
}

TEST_CASE(emptinessAnalysisReadsAKernelBuiltByHand)
{
    KernelPattern pattern;
    const ExpressionIndex letter = pattern.add(OneCharacter{CharacterSet::ofCharacter(U'a')});
    const ExpressionIndex nothing = pattern.add(Alternative{});
    const ExpressionIndex emptyWord = pattern.add(Concatenation{});
    const ExpressionIndex turnsOfNothing = pattern.add(BoundRepetition{nothing, 0});
    const ExpressionIndex callOfTheLoop = pattern.add(RuleCall{3});
    const ConditionIndex always = pattern.add(Conjunction{});
    const ConditionIndex atLeastOneTurn = pattern.add(AtMostZero{LinearExpression{1, {{0, -1}}}});
    pattern.rules.push_back(KernelRule{"WithoutBranch", false, pattern.add(Concatenation{{letter, nothing}}), always, {}});
    pattern.rules.push_back(KernelRule{"EmptyWord", false, emptyWord, always, {}});
    pattern.rules.push_back(KernelRule{"ThroughALoop", false, pattern.add(Concatenation{{letter, callOfTheLoop}}), always, {}});
    pattern.rules.push_back(KernelRule{"ThroughALoop#1", true, turnsOfNothing, atLeastOneTurn, {"#1"}});
    expectTrue(wellFormednessViolations(pattern).empty(), "the kernel is well-formed");

    const std::vector<RuleWithoutWord> found = rulesThatMatchNoWord(pattern);
    expectEqual(found.size(), std::size_t{3});
    expectTrue(found[0].rule == 0 && found[0].cause == EmptinessCause::EveryWayIsBlocked && found[0].isBlockedByAnEmptyCharacterSet,
        "an alternative without branch matches nothing, like a set without character");
    expectTrue(found[1].rule == 2 && found[1].cause == EmptinessCause::EveryWayIsBlocked && found[1].blockingRules == std::vector<RuleIndex>{3}
            && !found[1].isBlockedByAnEmptyCharacterSet,
        "a rule is blocked by the generated rule that it calls");
    expectTrue(found[2].rule == 3 && found[2].cause == EmptinessCause::EveryWayTheConditionAllowsIsBlocked && found[2].isBlockedByAnEmptyCharacterSet,
        "and the generated rule has its own reason");
}

TEST_CASE(emptinessAnalysisReadsAPartThatIsSharedOrHeldTwice)
{
    KernelPattern pattern;
    const ExpressionIndex callOfTheLast = pattern.add(RuleCall{2});
    const ExpressionIndex nothing = pattern.add(OneCharacter{CharacterSet::none()});
    const ConditionIndex always = pattern.add(Conjunction{});
    pattern.rules.push_back(KernelRule{"Twice", false, pattern.add(Concatenation{{callOfTheLast, callOfTheLast}}), always, {}});
    pattern.rules.push_back(KernelRule{"OrNothing", false, pattern.add(Alternative{{nothing, callOfTheLast}}), always, {}});
    pattern.rules.push_back(KernelRule{"Last", false, pattern.add(OneCharacter{CharacterSet::ofCharacter(U'a')}), always, {}});
    expectTrue(wellFormednessViolations(pattern).empty(), "the kernel is well-formed");
    expectTrue(rulesThatMatchNoWord(pattern).empty(), "one call, held twice by a rule and once by another, lets both match");

    pattern.rules[2].body = callOfTheLast;
    const std::vector<RuleWithoutWord> found = rulesThatMatchNoWord(pattern);
    expectEqual(found.size(), std::size_t{3});
    expectTrue(found[0].blockingRules == std::vector<RuleIndex>{2} && !found[0].isBlockedByAnEmptyCharacterSet, "a call held twice blocks once");
    expectTrue(found[1].blockingRules == std::vector<RuleIndex>{2} && found[1].isBlockedByAnEmptyCharacterSet, "each branch of the other rule is blocked");
    expectTrue(found[2].blockingRules == std::vector<RuleIndex>{2}, "the last rule only calls itself");
}

namespace {

// One rule that calls every rule of a chain, in which each rule calls the one before it and the first is the given
// expression. The rules are written in the order that makes the rule over the chain wait for each of them in turn.
KernelPattern oneRuleOverAChain(RuleIndex chainLength, KernelExpression firstOfTheChain)
{
    KernelPattern pattern;
    const ConditionIndex always = pattern.add(Conjunction{});
    const ExpressionIndex letter = pattern.add(OneCharacter{CharacterSet::ofCharacter(U'a')});
    pattern.rules.push_back(KernelRule{"OverTheChain", false, 0, always, {}});
    pattern.rules.push_back(KernelRule{"Link1", false, pattern.add(std::move(firstOfTheChain)), always, {}});
    std::vector<ExpressionIndex> callsOfTheChain{pattern.add(RuleCall{1})};
    for (RuleIndex link = 2; link <= chainLength; ++link) {
        pattern.rules.push_back(KernelRule{std::format("Link{}", link), false, pattern.add(Concatenation{{pattern.add(RuleCall{link - 1}), letter}}), always, {}});
        callsOfTheChain.push_back(pattern.add(RuleCall{link}));
    }
    pattern.rules.front().body = pattern.add(Concatenation{std::move(callsOfTheChain)});
    return pattern;
}

}

TEST_CASE(wordRanksTellFromWhichRulesAWordCanBeMade)
{
    const KernelPattern kernel = kernelOf({{"A", "<B>x"}, {"B", "<A>|<C>y"}, {"C", "c"}, {"None", "n<None>"}, {"Any", "<None>{n}<C>"}});
    const WordRanks ranks = wordRanksOf(kernel);
    const auto rankOf = [&](std::string_view name) { return ranks.ofRule[static_cast<std::size_t>(std::ranges::find(kernel.rules, name, &KernelRule::name) - kernel.rules.begin())]; };
    expectTrue(rankOf("A") > rankOf("B") && rankOf("B") > rankOf("C"), "a word of A calls B, which calls C, which calls nothing");
}

TEST_CASE(wordRanksOfARuleWithoutWordAreTheHighestThereIs)
{
    const KernelPattern kernel = kernelOf({{"A", "(<None>|a)<None>{n}"}, {"None", "n<None>"}});
    const WordRanks ranks = wordRanksOf(kernel);
    expectEqual(ranks.ofRule[0], std::size_t{0});
    expectEqual(ranks.ofRule[1], WordRanks::withoutWord);
    expectTrue(ranks.ofExpression[kernel.rules[0].body] == 0 && ranks.ofExpression[kernel.rules[1].body] == WordRanks::withoutWord, "zero turns of None make a word, and so does the other branch");
}

TEST_CASE(emptinessAnalysisFollowsALongChainUnderOneRule)
{
    constexpr RuleIndex chainLength = 5000;
    const KernelPattern withWords = oneRuleOverAChain(chainLength, OneCharacter{CharacterSet::ofCharacter(U'a')});
    expectTrue(wellFormednessViolations(withWords).empty(), "the kernel is well-formed");
    expectTrue(rulesThatMatchNoWord(withWords).empty(), "every rule of the chain matches a word, and so does the rule over them");

    const std::vector<RuleWithoutWord> found = rulesThatMatchNoWord(oneRuleOverAChain(chainLength, OneCharacter{CharacterSet::none()}));
    expectEqual(found.size(), std::size_t{chainLength} + 1);
    expectEqual(found.front().blockingRules.size(), std::size_t{chainLength});
    expectTrue(found[1].blockingRules.empty() && found[1].isBlockedByAnEmptyCharacterSet, "the first rule of the chain holds the set without character");
    expectTrue(found.back().blockingRules == std::vector<RuleIndex>{chainLength - 1} && !found.back().isBlockedByAnEmptyCharacterSet,
        "and each of the others is blocked by the one before it");
}

// ─── What the compiler says ──────────────────────────────────────────────────

TEST_CASE(compilerWarnsAboutARuleThatAlwaysCallsItself)
{
    constexpr std::string_view advice = "a rule that calls itself needs a way that does not";
    for (const char* expression : {R"(\[<Group>\])", R"(\[<Group>+\])", R"(\[<Group>{7}\])"}) {
        expectEqual(warningMessagesOf(Pattern::compile(Rule("Group", expression))),
            Names{std::format("rule Group matches no word: every way through it calls <Group> again; {}", advice)});
    }
    expectEqual(warningMessagesOf(Pattern::compile(Rule("Group", R"(\[<Group>{n}\])", "1 <= n < 8"))),
        Names{std::format("rule Group matches no word: every way through it that its condition allows calls <Group> again; {}", advice)});
    for (const char* expression : {R"(\[<Group>*\])", R"(\[<Group>?\])", R"(\[<Group>\]|x)"}) {
        expectTrue(warningsOf(Pattern::compile(Rule("Group", expression))).empty(), std::format("{} matches words", expression));
    }
    expectTrue(warningsOf(Pattern::compile(Rule("Group", R"(\[<Group>{n}\])", "n < 8"))).empty(), "n may be zero");
    expectTrue(!Pattern::compile(Rule("Group", R"(\[<Group>\])"))->accepts("[]") && Pattern::compile(Rule("Group", R"(\[<Group>*\])"))->accepts("[[][]]"),
        "the pattern still compiles, and answers no to every word");
}

TEST_CASE(compilerSaysWhatStandsInTheWayOfARule)
{
    Rule nothing("Nothing", "[]");
    Rule never("Never", "x<Never>");
    Rule word("Word", "[a-z]+");

    Rules needsOne("A", "<Word><Nothing>", word, nothing);
    expectEqual(warningMessagesOf(Pattern::compile(needsOne)),
        (Names{"rule A matches no word: every way through it goes through <Nothing>, which matches no word",
            "rule Nothing matches no word: every way through it goes through a character set that holds no character"}));

    Rules needsOneOfTwo("A", "<Nothing>|<Never>y", nothing, never);
    expectDiagnosticAt(warningsOf(Pattern::compile(needsOneOfTwo)), "",
        "rule A matches no word: every way through it goes through <Nothing> or <Never>, and none of them matches a word");

    Rules needsOneOfThree("A", "<Nothing>|<Never>|a[]|<A>", nothing, never);
    expectDiagnosticAt(warningsOf(Pattern::compile(needsOneOfThree)), "",
        "rule A matches no word: every way through it goes through <Nothing>, <Never>, <A> or a character set that holds no character, and none of them matches a word");

    Rules underTheCondition("A", "<Word>{n}<Nothing>{n}", word, nothing);
    underTheCondition.setCondition("n >= 2");
    expectDiagnosticAt(warningsOf(Pattern::compile(underTheCondition)), "",
        "rule A matches no word: every way through it that its condition allows goes through <Nothing>, which matches no word");

    Rules doesWithout("A", "<Word>|<Nothing>", word, nothing);
    expectEqual(warningMessagesOf(Pattern::compile(doesWithout)), Names{"rule Nothing matches no word: every way through it goes through a character set that holds no character"});

    Rules throughTwoLoops("A", "(<Nothing>x)+(y<Nothing>){2,}", nothing);
    expectDiagnosticAt(warningsOf(Pattern::compile(throughTwoLoops)), "", "rule A matches no word: every way through it goes through <Nothing>, which matches no word");
}

TEST_CASE(compilerNamesFiveRulesAtMostAmongThoseThatStandInTheWay)
{
    std::deque<Rule> nothings;
    Rules needsSeven("A", "");
    std::string expression;
    for (int number = 0; number < 7; ++number) {
        nothings.emplace_back(std::format("N{}", number), "[]");
        needsSeven.add(nothings.back());
        expression += std::format("<N{}>", number);
    }
    needsSeven.setExpression(expression);
    expectDiagnosticAt(warningsOf(Pattern::compile(needsSeven)), "",
        "rule A matches no word: every way through it goes through <N0>, <N1>, <N2>, <N3>, <N4> or another rule that it calls, and none of them matches a word");
    needsSeven.setExpression("<N0><N1><N2><N3><N4>");
    expectDiagnosticAt(warningsOf(Pattern::compile(needsSeven)), "",
        "rule A matches no word: every way through it goes through <N0>, <N1>, <N2>, <N3> or <N4>, and none of them matches a word");
}

TEST_CASE(compilerSaysWhenAConditionLeavesNoWord)
{
    expectEqual(warningMessagesOf(Pattern::compile("a{n}b{m}", "n < m and m < n")), Names{"the pattern matches no word: its condition has no solution"});
    expectEqual(warningMessagesOf(Pattern::compile(Rule("A", "a{n}", "n % 3 == 5"))), Names{"rule A matches no word: its condition has no solution"});
    expectEqual(warningMessagesOf(Pattern::compile("a{n}b{n-2}", "n < 2")),
        Names{"the pattern matches no word: its condition and its computed counts have no solution together: a count is never negative"});
    expectEqual(warningMessagesOf(Pattern::compile("a{n}b{n-2}c{1-n}")),
        Names{"the pattern matches no word: its computed counts have no solution together: a count is never negative"});
    expectEqual(warningMessagesOf(Pattern::compile("a[]b")), Names{"the pattern matches no word: every way through it goes through a character set that holds no character"});
    expectTrue(warningsOf(Pattern::compile("a{n}b{n-2}", "n < 3")).empty(), "n may be 2");
}

TEST_CASE(compilerPutsTheWarningOfARuleWithTheOthersAboutIt)
{
    Rule line("Line", "a{n}b{n};(Line)?", "n < 0");
    Rules lines("Lines", "Line*", line);
    const std::source_location here = std::source_location::current();
    const auto pattern = Pattern::compile(lines, here);
    const std::string warning = std::format("{}:{}:{}: warning: ", here.file_name(), here.line(), here.column());
    expectEqual(std::format("{}", pattern->warnings()),
        warning + "expression of rule Lines, column 1: `Line` is the name of a rule: write <Line> to call it\n"
                  "    Line*\n"
                  "    ^^^^\n"
            + warning + "rule Line is never used: Lines is given it and never calls it\n"
            + warning + "rule Line matches no word: its condition has no solution\n"
            + warning + "expression of rule Line, column 11: `Line` is the name of a rule: write <Line> to call it\n"
                        "    a{n}b{n};(Line)?\n"
                        "              ^^^^\n");
}

TEST_CASE(compilerNamesARuleWithoutWordAsItsOtherMessagesDo)
{
    Rule nothing("Word", "[]");
    Rule any("Word", R"(\w+)");
    Rules key("Key", "<Word>", nothing);
    Rules line("Line", "<Key>|<Word>", key, any);
    expectEqual(warningMessagesOf(Pattern::compile(line)),
        (Names{"rule Key matches no word: every way through it goes through <Word>, which matches no word",
            "rule Line.Key.Word matches no word: every way through it goes through a character set that holds no character"}));
}

// ─── Against the enumeration ─────────────────────────────────────────────────

namespace {

struct RulesCompared {
    int ruleCount = 0;
    int ruleWithoutWordCount = 0;
};

// Each rule that matches a word has a rank of its own, and its body has a word made of rules of a lower rank.
void expectRanksThatGoDownToTheRulesThatNeedNoOther(const KernelPattern& kernel, const std::vector<RuleWithoutWord>& rulesWithoutWord, std::source_location location)
{
    const WordRanks ranks = wordRanksOf(kernel);
    std::vector<bool> rankIsTaken(kernel.rules.size() - rulesWithoutWord.size(), false);
    for (RuleIndex rule = 0; rule < kernel.rules.size(); ++rule) {
        const std::size_t rank = ranks.ofRule[rule];
        if (std::ranges::contains(rulesWithoutWord, rule, &RuleWithoutWord::rule)) {
            expectTrue(rank == WordRanks::withoutWord, "a rule without word has no rank", location);
            continue;
        }
        expectTrue(rank < rankIsTaken.size() && !rankIsTaken[rank], "the ranks go from 0 up, each one for one rule", location);
        rankIsTaken[rank] = true;
        expectTrue(ranks.ofExpression[kernel.rules[rule].body] <= rank, "the rules below its rank give the rule a word", location);
    }
}

// The analysis and the enumeration must name the same rules, and the reasons of the analysis must hold.
RulesCompared expectTheSameRulesWithoutWordAsTheEnumeration(const KernelPattern& kernel, Integer largestValueTried, std::source_location location = std::source_location::current())
{
    const std::vector<bool> ruleMatchesSomeWord = rulesThatMatchSomeWordByEnumeration(kernel, largestValueTried);
    const std::vector<RuleWithoutWord> found = rulesThatMatchNoWord(kernel);
    RulesCompared compared;
    for (RuleIndex rule = 0; rule < kernel.rules.size(); ++rule) {
        const bool isNamedWithoutWord = std::ranges::contains(found, rule, &RuleWithoutWord::rule);
        expectTrue(isNamedWithoutWord != ruleMatchesSomeWord[rule],
            std::format("rule {} of\n{}{}, and the enumeration says the opposite", kernel.rules[rule].name, describeKernelPattern(kernel),
                isNamedWithoutWord ? "is said to match no word" : "is said to match a word"),
            location);
        ++compared.ruleCount;
        compared.ruleWithoutWordCount += isNamedWithoutWord ? 1 : 0;
    }
    for (const RuleWithoutWord& ruleWithoutWord : found) {
        expectTheReasonToHold(kernel, ruleMatchesSomeWord, ruleWithoutWord, largestValueTried, location);
    }
    expectRanksThatGoDownToTheRulesThatNeedNoOther(kernel, found, location);
    return compared;
}

}

TEST_CASE(emptinessAnalysisAgreesWithTheEnumerationOnRandomRules)
{
    constexpr Integer largestValueTried = 12;
    constexpr std::size_t mostVariablesEnumerated = 4;
    RepeatableRandom random(21122026);
    RandomRules::RandomRulesWriter writer(random);
    int comparedRuleCount = 0;
    int ruleWithoutWordCount = 0;
    for (int trial = 0; trial < 1500; ++trial) {
        const TestedRules rules = writer.writeRules();
        if (!PatternTesting::compile(rules)) {
            continue;
        }
        const KernelPattern kernel = kernelOf(rules);
        if (std::ranges::any_of(kernel.rules, [&](const KernelRule& rule) { return rule.variableNames.size() > mostVariablesEnumerated; })) {
            continue;
        }
        const RulesCompared compared = expectTheSameRulesWithoutWordAsTheEnumeration(kernel, largestValueTried);
        comparedRuleCount += compared.ruleCount;
        ruleWithoutWordCount += compared.ruleWithoutWordCount;
    }
    expectTrue(comparedRuleCount > 1500, std::format("most random rules are compared ({})", comparedRuleCount));
    expectTrue(ruleWithoutWordCount > 100 && ruleWithoutWordCount < comparedRuleCount / 2, std::format("some of them match no word ({} of {})", ruleWithoutWordCount, comparedRuleCount));
}

TEST_CASE(emptinessAnalysisAgreesWithTheEnumerationOnRandomKernels)
{
    constexpr Integer largestValue = 5;
    RepeatableRandom random(23122026);
    RandomKernels::RandomKernelWriter writer(random, largestValue);
    int comparedRuleCount = 0;
    int ruleWithoutWordCount = 0;
    int countOfCause[3] = {0, 0, 0};
    for (int trial = 0; trial < 3000; ++trial) {
        const KernelPattern kernel = writer.writeKernel();
        expectTrue(wellFormednessViolations(kernel).empty(), "a random kernel is well-formed:\n" + describeKernelPattern(kernel));
        const RulesCompared compared = expectTheSameRulesWithoutWordAsTheEnumeration(kernel, largestValue);
        comparedRuleCount += compared.ruleCount;
        ruleWithoutWordCount += compared.ruleWithoutWordCount;
        for (const RuleWithoutWord& found : rulesThatMatchNoWord(kernel)) {
            ++countOfCause[static_cast<std::size_t>(found.cause)];
        }
    }
    expectTrue(ruleWithoutWordCount > 500 && ruleWithoutWordCount < comparedRuleCount - 500, std::format("both answers are met ({} of {})", ruleWithoutWordCount, comparedRuleCount));
    expectTrue(countOfCause[0] > 30 && countOfCause[1] > 30 && countOfCause[2] > 30,
        std::format("the three causes are met ({}, {} and {})", countOfCause[0], countOfCause[1], countOfCause[2]));
}

TEST_CASE(emptinessAnalysisNamesNoRuleThatTheEquationsGiveAWord)
{
    RepeatableRandom random(22122026);
    RandomRules::RandomRulesWriter writer(random);
    int ruleWithoutWordCount = 0;
    for (int trial = 0; trial < 300; ++trial) {
        const TestedRules rules = writer.writeRules();
        if (!PatternTesting::compile(rules)) {
            continue;
        }
        const KernelPattern kernel = kernelOf(rules);
        const LanguageEnumeration::EquationsAppliedDirectly equations(kernel, U"ab", 4, 4);
        for (const RuleWithoutWord& found : rulesThatMatchNoWord(kernel)) {
            expectTrue(equations.languageOf(found.rule).empty(),
                std::format("rule {} of\n{}is said to match no word, and the equations give it one", kernel.rules[found.rule].name, describeKernelPattern(kernel)));
            ++ruleWithoutWordCount;
        }
    }
    expectTrue(ruleWithoutWordCount > 20, std::format("some random rules match no word ({})", ruleWithoutWordCount));
}
