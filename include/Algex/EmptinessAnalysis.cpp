#include "Algex/EmptinessAnalysis.hpp"

#include "Algex/LinearConstraintSolver.hpp"
#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <utility>
#include <variant>

namespace Algex {

namespace {

// Under which valuations of its rule an expression matches at least one word. While rules are found to match a word,
// an expression can only move from one of these to a later one.
enum class Words : unsigned char {
    UnderNoValuation,
    UnderSomeValuations,
    UnderEveryValuation,
};

enum class Verdict : unsigned char {
    NoWordSoFar,
    MatchesSomeWord,
    BeyondTheSolver,
};

// The words of an expression, and how many of its parts have each kind of words. A part held twice counts twice.
struct KnownOfExpression {
    Words words = Words::UnderNoValuation;
    std::array<std::uint32_t, 3> partCountOfWords{};

    [[nodiscard]] std::uint32_t& partCountOf(Words wordsOfThePart) { return partCountOfWords[std::to_underlying(wordsOfThePart)]; }
    [[nodiscard]] bool hasPartWith(Words wordsOfThePart) const { return partCountOfWords[std::to_underlying(wordsOfThePart)] > 0; }
};

// One list of numbers per index, kept in one block: each number remembers the one added before it to the same list,
// and a list is read from the number added last.
class ListsByIndex {
public:
    explicit ListsByIndex(std::size_t listCount)
        : lastLinkOfList(listCount, noLink)
    {
    }

    void add(std::uint32_t list, std::uint32_t number)
    {
        const auto link = static_cast<std::uint32_t>(links.size());
        links.push_back({number, std::exchange(lastLinkOfList[list], link)});
    }

    template <typename Action>
    void forEach(std::uint32_t list, Action action) const
    {
        for (std::uint32_t link = lastLinkOfList[list]; link != noLink; link = links[link].linkAddedBefore) {
            action(links[link].number);
        }
    }

private:
    struct Link {
        std::uint32_t number;
        std::uint32_t linkAddedBefore;
    };
    static constexpr std::uint32_t noLink = std::numeric_limits<std::uint32_t>::max();

    std::vector<Link> links;
    std::vector<std::uint32_t> lastLinkOfList;
};

// The least set of rules such that a rule is in it when some valuation satisfies its condition and gives its body a
// word, a call matching a word when the rule called is in the set. When a rule enters the set, what is known of the
// expressions is brought up to date from its calls upward, and the rules that call it are asked again, until nothing
// changes: the rules left out match no word. Beside the questions to the solver, the work is proportional to the size
// of the pattern, a part shared twice counting twice.
class EmptinessAnalysis {
public:
    explicit EmptinessAnalysis(const KernelPattern& analyzedPattern)
        : pattern(analyzedPattern)
        , verdictOfRule(analyzedPattern.rules.size(), Verdict::NoWordSoFar)
        , conditionAloneHasSolution(analyzedPattern.rules.size())
        , knownOfExpression(analyzedPattern.expressions.size())
        , holdersOfExpression(analyzedPattern.expressions.size())
        , callsOfRule(analyzedPattern.rules.size())
        , callersOfRule(analyzedPattern.rules.size())
    {
        questions.conditions = pattern.conditions;
    }

    std::vector<RuleWithoutWord> rulesWithoutWord()
    {
        findTheRulesThatMatchSomeWord();
        return theRulesLeftWithoutWordAndWhy();
    }

    WordRanks wordRanks()
    {
        findTheRulesThatMatchSomeWord();
        return ranksInTheOrderTheRulesWereFound();
    }

private:
    void findTheRulesThatMatchSomeWord()
    {
        readEveryExpressionWhileNoRuleMatches();
        listTheCallersOfEachRule();
        askEveryRuleUntilNothingChanges();
    }

    // ─── What the expressions match ──────────────────────────────────────────

    [[nodiscard]] Words wordsOf(ExpressionIndex expression) const { return knownOfExpression[expression].words; }

    // A rule that is beyond the solver counts as matching a word: nothing is said of it, nor because of it.
    [[nodiscard]] bool ruleCountsAsMatchingSomeWord(RuleIndex rule) const { return verdictOfRule[rule] != Verdict::NoWordSoFar; }

    // From its characters, from the rule it calls, or from what is known of its parts.
    [[nodiscard]] Words wordsFromWhatIsKnown(ExpressionIndex expression) const
    {
        const KnownOfExpression& known = knownOfExpression[expression];
        return std::visit(
            Overloaded{
                [](const OneCharacter& oneCharacter) { return oneCharacter.allowedCharacters.isEmpty() ? Words::UnderNoValuation : Words::UnderEveryValuation; },
                [&](const RuleCall& call) { return ruleCountsAsMatchingSomeWord(call.rule) ? Words::UnderEveryValuation : Words::UnderNoValuation; },
                // Zero turns need no word of the body. No bound repetition lies inside another: the body matches the
                // same words under every valuation.
                [&](const BoundRepetition&) { return known.hasPartWith(Words::UnderEveryValuation) ? Words::UnderEveryValuation : Words::UnderSomeValuations; },
                // A concatenation needs a word of every part.
                [&](const Concatenation&) {
                    if (known.hasPartWith(Words::UnderNoValuation)) {
                        return Words::UnderNoValuation;
                    }
                    return known.hasPartWith(Words::UnderSomeValuations) ? Words::UnderSomeValuations : Words::UnderEveryValuation;
                },
                // An alternative needs a word of one branch.
                [&](const Alternative&) {
                    if (known.hasPartWith(Words::UnderEveryValuation)) {
                        return Words::UnderEveryValuation;
                    }
                    return known.hasPartWith(Words::UnderSomeValuations) ? Words::UnderSomeValuations : Words::UnderNoValuation;
                },
            },
            pattern.expressions[expression]);
    }

    // Parts come before what holds them: each expression is read once its parts are known.
    void readEveryExpressionWhileNoRuleMatches()
    {
        for (ExpressionIndex expression = 0; expression < pattern.expressions.size(); ++expression) {
            for (const ExpressionIndex part : partsOf(pattern.expressions[expression])) {
                holdersOfExpression.add(part, expression);
                ++knownOfExpression[expression].partCountOf(wordsOf(part));
            }
            if (const RuleCall* call = std::get_if<RuleCall>(&pattern.expressions[expression])) {
                callsOfRule.add(call->rule, expression);
            }
            knownOfExpression[expression].words = wordsFromWhatIsKnown(expression);
        }
    }

    // The expression may match under more valuations than was known, and then so may the expressions that hold it.
    void readExpressionAgain(ExpressionIndex expression)
    {
        const Words wordsKnown = wordsOf(expression);
        const Words wordsNow = wordsFromWhatIsKnown(expression);
        if (wordsNow == wordsKnown) {
            return;
        }
        knownOfExpression[expression].words = wordsNow;
        holdersOfExpression.forEach(expression, [&](ExpressionIndex holder) {
            --knownOfExpression[holder].partCountOf(wordsKnown);
            ++knownOfExpression[holder].partCountOf(wordsNow);
            readExpressionAgain(holder);
        });
    }

    // ─── Who calls whom ──────────────────────────────────────────────────────

    // A rule that calls another several times lists it once, as its caller and then as what it blocks: whether it is
    // listed already is told by the last rule that listed it. The rules list one after the other.
    bool isListedForTheFirstTimeBy(RuleIndex listingRule, RuleIndex listedRule)
    {
        return std::exchange(lastRuleThatListedRule[listedRule], listingRule) != listingRule;
    }

    void listTheCallersOfEachRule()
    {
        lastRuleThatListedRule.assign(pattern.rules.size(), std::nullopt);
        for (RuleIndex caller = 0; caller < pattern.rules.size(); ++caller) {
            listAsCallerOfTheRulesCalledIn(pattern.rules[caller].body, caller);
        }
    }

    void listAsCallerOfTheRulesCalledIn(ExpressionIndex expression, RuleIndex caller)
    {
        const KernelExpression& read = pattern.expressions[expression];
        if (const RuleCall* call = std::get_if<RuleCall>(&read); call != nullptr && isListedForTheFirstTimeBy(caller, call->rule)) {
            callersOfRule.add(call->rule, caller);
        }
        for (const ExpressionIndex part : partsOf(read)) {
            listAsCallerOfTheRulesCalledIn(part, caller);
        }
    }

    // ─── The rules that match some word ──────────────────────────────────────

    // The rules written last are asked first: they are the ones that the others call.
    void askEveryRuleUntilNothingChanges()
    {
        for (RuleIndex rule = 0; rule < pattern.rules.size(); ++rule) {
            rulesToAsk.push_front(rule);
        }
        isWaitingToBeAsked.assign(pattern.rules.size(), true);
        while (!rulesToAsk.empty()) {
            const RuleIndex rule = rulesToAsk.front();
            rulesToAsk.pop_front();
            isWaitingToBeAsked[rule] = false;
            if (const Verdict verdict = verdictOfRuleNow(rule); verdict != Verdict::NoWordSoFar) {
                letTheRuleCountAsMatchingSomeWord(rule, verdict);
            }
        }
    }

    void letTheRuleCountAsMatchingSomeWord(RuleIndex rule, Verdict verdict)
    {
        verdictOfRule[rule] = verdict;
        rulesInTheOrderFound.push_back(rule);
        callsOfRule.forEach(rule, [&](ExpressionIndex call) { readExpressionAgain(call); });
        callersOfRule.forEach(rule, [&](RuleIndex caller) { askAgainUnlessSettledOrWaiting(caller); });
    }

    void askAgainUnlessSettledOrWaiting(RuleIndex rule)
    {
        if (verdictOfRule[rule] == Verdict::NoWordSoFar && !isWaitingToBeAsked[rule]) {
            isWaitingToBeAsked[rule] = true;
            rulesToAsk.push_back(rule);
        }
    }

    // Whether some valuation satisfies the condition of the rule and gives its body a word, with what is known now.
    Verdict verdictOfRuleNow(RuleIndex ruleIndex)
    {
        const KernelRule& rule = pattern.rules[ruleIndex];
        switch (wordsOf(rule.body)) {
        case Words::UnderNoValuation: return Verdict::NoWordSoFar;
        case Words::UnderEveryValuation: return verdictFromTheSolver(conditionOfRuleHasSolution(ruleIndex));
        case Words::UnderSomeValuations: return verdictFromTheSolver(someValuationSatisfiesTheConditionAndGivesAWord(rule));
        }
        std::unreachable();
    }

    [[nodiscard]] static Verdict verdictFromTheSolver(std::optional<bool> questionHasSolution)
    {
        if (!questionHasSolution) {
            return Verdict::BeyondTheSolver;
        }
        return *questionHasSolution ? Verdict::MatchesSomeWord : Verdict::NoWordSoFar;
    }

    // ─── Questions to the solver ─────────────────────────────────────────────

    // The condition on the valuation under which the expression matches a word. Only for an expression that matches
    // under some valuations and not under others: it holds a repetition that needs zero turns.
    ConditionIndex conditionToMatchSomeWord(ExpressionIndex expression)
    {
        return std::visit(
            Overloaded{
                [&](const BoundRepetition& repetition) { return questions.add(AtMostZero{LinearExpression::ofVariable(repetition.countVariable)}); },
                [&](const Concatenation& concatenation) { return questions.add(Conjunction{conditionsOfThoseThatDependOnTheValuation(concatenation.parts)}); },
                [&](const Alternative& alternative) { return questions.add(Disjunction{conditionsOfThoseThatDependOnTheValuation(alternative.branches)}); },
                [](const auto&) -> ConditionIndex { throw std::logic_error("Algex: a character or a call matches the same words under every valuation"); },
            },
            pattern.expressions[expression]);
    }

    // In a concatenation the others match under every valuation, and in an alternative under none.
    std::vector<ConditionIndex> conditionsOfThoseThatDependOnTheValuation(const std::vector<ExpressionIndex>& expressions)
    {
        std::vector<ConditionIndex> conditions;
        for (const ExpressionIndex expression : expressions) {
            if (wordsOf(expression) == Words::UnderSomeValuations) {
                conditions.push_back(conditionToMatchSomeWord(expression));
            }
        }
        return conditions;
    }

    // What the question adds to the conditions is forgotten once it is answered.
    std::optional<bool> someValuationSatisfiesTheConditionAndGivesAWord(const KernelRule& rule)
    {
        const std::size_t conditionCountBeforeTheQuestion = questions.conditions.size();
        const ConditionIndex bodyMatchesSomeWord = conditionToMatchSomeWord(rule.body);
        const std::optional<bool> answer = solverAnswer(rule, questions.add(Conjunction{{rule.condition, bodyMatchesSomeWord}}));
        questions.conditions.resize(conditionCountBeforeTheQuestion);
        return answer;
    }

    // Asked once: the condition of a rule does not change. A rule written without condition needs no solver.
    std::optional<bool> conditionOfRuleHasSolution(RuleIndex rule)
    {
        if (isConditionWithoutRequirement(pattern, pattern.rules[rule].condition)) {
            return true;
        }
        if (!conditionAloneHasSolution[rule]) {
            conditionAloneHasSolution[rule] = solverAnswer(pattern.rules[rule], pattern.rules[rule].condition);
        }
        return *conditionAloneHasSolution[rule];
    }

    // Nothing when the question is beyond the solver.
    [[nodiscard]] std::optional<bool> solverAnswer(const KernelRule& rule, ConditionIndex condition) const
    {
        const ValuationBox everyValuation(rule.variableNames.size());
        try {
            return conditionHasSolution(questions, condition, everyValuation, maximumStepsOfOneEmptinessQuestion);
        } catch (const SolverLimitExceeded&) {
            return std::nullopt;
        } catch (const std::overflow_error&) {
            return std::nullopt;
        }
    }

    // ─── From which rules a word can be made ─────────────────────────────────

    // A rule is found because the rules found before it give it a word.
    [[nodiscard]] WordRanks ranksInTheOrderTheRulesWereFound() const
    {
        WordRanks ranks;
        ranks.ofRule.assign(pattern.rules.size(), WordRanks::withoutWord);
        for (std::size_t rank = 0; rank < rulesInTheOrderFound.size(); ++rank) {
            ranks.ofRule[rulesInTheOrderFound[rank]] = rank;
        }
        for (const KernelExpression& expression : pattern.expressions) {
            ranks.ofExpression.push_back(rankOfExpression(expression, ranks));
        }
        return ranks;
    }

    // From the ranks of its parts, which come before it. An expression without word has the highest rank there is.
    [[nodiscard]] static std::size_t rankOfExpression(const KernelExpression& expression, const WordRanks& ranks)
    {
        const auto rankOf = [&](ExpressionIndex part) { return ranks.ofExpression[part]; };
        return std::visit(
            Overloaded{
                [](const OneCharacter& oneCharacter) { return oneCharacter.allowedCharacters.isEmpty() ? WordRanks::withoutWord : 0; },
                [&](const RuleCall& call) { return ranks.ofRule[call.rule] == WordRanks::withoutWord ? WordRanks::withoutWord : ranks.ofRule[call.rule] + 1; },
                // Zero turns make a word of nothing.
                [](const BoundRepetition&) { return std::size_t{0}; },
                [&](const Concatenation& concatenation) {
                    return concatenation.parts.empty() ? std::size_t{0} : std::ranges::max(concatenation.parts | std::views::transform(rankOf));
                },
                [&](const Alternative& alternative) {
                    return alternative.branches.empty() ? WordRanks::withoutWord : std::ranges::min(alternative.branches | std::views::transform(rankOf));
                },
            },
            expression);
    }

    // ─── Why a rule matches no word ──────────────────────────────────────────

    std::vector<RuleWithoutWord> theRulesLeftWithoutWordAndWhy()
    {
        lastRuleThatListedRule.assign(pattern.rules.size(), std::nullopt);
        std::vector<RuleWithoutWord> found;
        for (RuleIndex rule = 0; rule < pattern.rules.size(); ++rule) {
            if (verdictOfRule[rule] == Verdict::NoWordSoFar) {
                found.push_back(whyTheRuleMatchesNoWord(rule));
            }
        }
        return found;
    }

    RuleWithoutWord whyTheRuleMatchesNoWord(RuleIndex ruleIndex)
    {
        const KernelRule& rule = pattern.rules[ruleIndex];
        RuleWithoutWord found;
        found.rule = ruleIndex;
        if (conditionOfRuleHasSolution(ruleIndex) == false) {
            found.cause = EmptinessCause::ConditionHasNoSolution;
            return found;
        }
        found.cause = wordsOf(rule.body) == Words::UnderNoValuation ? EmptinessCause::EveryWayIsBlocked : EmptinessCause::EveryWayTheConditionAllowsIsBlocked;
        noteWhatBlocks(rule.body, found);
        return found;
    }

    // What matches no word among the parts that a way may have to go through.
    void noteWhatBlocks(ExpressionIndex expression, RuleWithoutWord& found)
    {
        if (wordsOf(expression) == Words::UnderEveryValuation) {
            return;
        }
        std::visit(
            Overloaded{
                [&](const OneCharacter&) { found.isBlockedByAnEmptyCharacterSet = true; },
                [&](const Alternative& alternative) { found.isBlockedByAnEmptyCharacterSet = found.isBlockedByAnEmptyCharacterSet || alternative.branches.empty(); },
                [&](const RuleCall& call) {
                    if (isListedForTheFirstTimeBy(found.rule, call.rule)) {
                        found.blockingRules.push_back(call.rule);
                    }
                },
                [](const auto&) {},
            },
            pattern.expressions[expression]);
        for (const ExpressionIndex part : partsOf(pattern.expressions[expression])) {
            noteWhatBlocks(part, found);
        }
    }

    const KernelPattern& pattern;
    // The conditions of the pattern, followed by the ones that a question adds for the time it is asked.
    KernelPattern questions;
    std::vector<Verdict> verdictOfRule;
    // For each rule, the answer about its condition alone once it was asked: nothing inside when it is beyond the solver.
    std::vector<std::optional<std::optional<bool>>> conditionAloneHasSolution;
    std::vector<KnownOfExpression> knownOfExpression;
    // The expressions that hold each expression as a part, once for each time they hold it.
    ListsByIndex holdersOfExpression;
    // The expressions that call each rule, and the rules that hold one of them.
    ListsByIndex callsOfRule;
    ListsByIndex callersOfRule;
    std::vector<RuleIndex> rulesInTheOrderFound;
    std::deque<RuleIndex> rulesToAsk;
    std::vector<bool> isWaitingToBeAsked;
    std::vector<std::optional<RuleIndex>> lastRuleThatListedRule;
};

}

std::vector<RuleWithoutWord> rulesThatMatchNoWord(const KernelPattern& pattern)
{
    return EmptinessAnalysis(pattern).rulesWithoutWord();
}

WordRanks wordRanksOf(const KernelPattern& pattern)
{
    return EmptinessAnalysis(pattern).wordRanks();
}

}
