#include "Algex/EmptinessWarnings.hpp"

#include "Algex/EmptinessAnalysis.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <stdexcept>
#include <string>
#include <string_view>

namespace Algex {

namespace {

// What blocks a written rule, in terms of what is written: the first rules that it calls and that match no word,
// whether there are others, and whether a character set without character is in the way.
struct WrittenBlockers {
    static constexpr std::size_t mostRulesNamed = 5;

    std::vector<RuleIndex> firstRules;
    bool holdOtherRules = false;
    bool holdACharacterSetWithoutCharacter = false;

    void add(RuleIndex rule)
    {
        if (std::ranges::contains(firstRules, rule)) {
            return;
        }
        if (firstRules.size() < mostRulesNamed) {
            firstRules.push_back(rule);
        } else {
            holdOtherRules = true;
        }
    }
};

class EmptinessWarningsWriter {
public:
    EmptinessWarningsWriter(const PatternSyntax& patternSyntax, const KernelPattern& kernelPattern, const std::vector<bool>& holdsAComputedCount)
        : syntax(patternSyntax)
        , kernel(kernelPattern)
        , writtenRuleHoldsAComputedCount(holdsAComputedCount)
        , rulesWithoutWord(rulesThatMatchNoWord(kernelPattern))
    {
    }

    // A rule without a name is the one that is compiled: it is the pattern.
    [[nodiscard]] std::vector<Diagnostic> warnings() const
    {
        std::vector<Diagnostic> written;
        for (const RuleWithoutWord& found : rulesWithoutWord) {
            if (kernel.rules[found.rule].isGenerated) {
                continue;
            }
            const RuleSyntax& rule = syntax.rules[found.rule];
            const std::string subject = rule.fullName.empty() ? "the pattern" : std::format("rule {}", rule.fullName);
            written.push_back({rule.nameSpan, std::format("{} matches no word: {}", subject, whyTheRuleMatchesNoWord(found))});
        }
        return written;
    }

private:
    [[nodiscard]] std::string whyTheRuleMatchesNoWord(const RuleWithoutWord& found) const
    {
        if (found.cause == EmptinessCause::ConditionHasNoSolution) {
            return whyTheConditionHasNoSolution(found.rule);
        }
        WrittenBlockers blockers;
        addWhatBlocks(found, blockers);
        const std::string_view whichWays = found.cause == EmptinessCause::EveryWayIsBlocked ? "every way through it" : "every way through it that its condition allows";
        return std::format("{} {}", whichWays, whatBlocksEveryWay(found.rule, blockers));
    }

    // A computed count hides a condition: when the rule has one, its written condition may not be the one at fault.
    [[nodiscard]] std::string whyTheConditionHasNoSolution(RuleIndex rule) const
    {
        if (!writtenRuleHoldsAComputedCount[rule]) {
            return "its condition has no solution";
        }
        const std::string_view whatHasNoSolution = syntax.rules[rule].condition ? "its condition and its computed counts have" : "its computed counts have";
        return std::format("{} no solution together: a count is never negative", whatHasNoSolution);
    }

    // A generated rule is a loop of the written rule that calls it: what blocks the loop blocks the written rule.
    void addWhatBlocks(const RuleWithoutWord& found, WrittenBlockers& blockers) const
    {
        blockers.holdACharacterSetWithoutCharacter = blockers.holdACharacterSetWithoutCharacter || found.isBlockedByAnEmptyCharacterSet;
        for (const RuleIndex blockingRule : found.blockingRules) {
            if (kernel.rules[blockingRule].isGenerated) {
                addWhatBlocks(whatWasFoundAbout(blockingRule), blockers);
            } else {
                blockers.add(blockingRule);
            }
        }
    }

    // The rules without word come in the order of the rules, and a rule that blocks another is one of them.
    [[nodiscard]] const RuleWithoutWord& whatWasFoundAbout(RuleIndex blockingRule) const
    {
        const auto found = std::ranges::lower_bound(rulesWithoutWord, blockingRule, {}, &RuleWithoutWord::rule);
        if (found == rulesWithoutWord.end() || found->rule != blockingRule) {
            throw std::logic_error("Algex: a rule that blocks another is not among the rules that match no word");
        }
        return *found;
    }

    // The call of a rule as an expression writes it: <Name>
    [[nodiscard]] std::string writtenCallOf(RuleIndex rule) const { return std::format("<{}>", syntax.rules[rule].name); }

    // What a way through a rule may go through, each in the words of a message.
    [[nodiscard]] std::vector<std::string> namesOfWhatBlocks(const WrittenBlockers& blockers) const
    {
        std::vector<std::string> names;
        for (const RuleIndex blockingRule : blockers.firstRules) {
            names.push_back(writtenCallOf(blockingRule));
        }
        if (blockers.holdOtherRules) {
            names.emplace_back("another rule that it calls");
        }
        if (blockers.holdACharacterSetWithoutCharacter) {
            names.emplace_back("a character set that holds no character");
        }
        return names;
    }

    // What every way through the rule goes through, as the end of a sentence.
    [[nodiscard]] std::string whatBlocksEveryWay(RuleIndex rule, const WrittenBlockers& blockers) const
    {
        const bool onlyCallsItself = blockers.firstRules == std::vector{rule} && !blockers.holdACharacterSetWithoutCharacter;
        if (onlyCallsItself) {
            return std::format("calls {} again; a rule that calls itself needs a way that does not", writtenCallOf(rule));
        }
        const std::vector<std::string> names = namesOfWhatBlocks(blockers);
        if (names.empty()) {
            throw std::logic_error("Algex: a rule matches no word, its condition has solutions, and nothing blocks it");
        }
        if (names.size() == 1) {
            return std::format("goes through {}{}", names.front(), blockers.firstRules.empty() ? "" : ", which matches no word");
        }
        return std::format("goes through {}, and none of them matches a word", choiceInAMessage(names));
    }

    const PatternSyntax& syntax;
    const KernelPattern& kernel;
    const std::vector<bool>& writtenRuleHoldsAComputedCount;
    std::vector<RuleWithoutWord> rulesWithoutWord;
};

}

std::vector<Diagnostic> warningsAboutRulesThatMatchNoWord(const PatternSyntax& syntax, const KernelPattern& kernel, const std::vector<bool>& writtenRuleHoldsAComputedCount)
{
    return EmptinessWarningsWriter(syntax, kernel, writtenRuleHoldsAComputedCount).warnings();
}

}
