#include "Algex/SyntaxWarnings.hpp"

#include "Algex/InvisibleCharacter.hpp"
#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <iterator>
#include <map>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace Algex {

namespace {

class WarningsAboutOneRule {
public:
    WarningsAboutOneRule(const PatternSyntax& patternSyntax, std::uint32_t numberOfTheRule)
        : syntax(patternSyntax)
        , rule(patternSyntax.rules[numberOfTheRule])
        , ruleNumber(numberOfTheRule)
    {
    }

    std::vector<Diagnostic> write()
    {
        warnAboutTheRulesItNeverCalls();
        if (!rule.bareWords.empty()) {
            rememberTheRuleOfEachName();
            warnAboutTheNamesOfOtherRules();
            warnAboutItsOwnName();
        }
        warnAboutInvisibleCharacters();
        return std::move(warnings);
    }

private:
    void warn(SourceSpan span, std::string message) { warnings.push_back({span, std::move(message)}); }

    [[nodiscard]] const SyntaxNode& nodeOf(SyntaxIndex index) const { return syntax.nodes[index]; }

    // ─── Rules that are never called ─────────────────────────────────────────

    // The warning stands at the rule that is not called, after what is said of the rule that was given it.
    void warnAboutTheRulesItNeverCalls()
    {
        const std::set<std::string_view> namesThatAreCalled = namesOfItsCalls();
        for (const std::uint32_t callable : rule.callableRules) {
            const RuleSyntax& given = syntax.rules[callable];
            const bool isTheRuleItself = callable == ruleNumber;
            if (!isTheRuleItself && !namesThatAreCalled.contains(given.name)) {
                warn(given.nameSpan, std::format("rule {} is never used: {} is given it and never calls it", given.name, nameInAMessage(rule)));
            }
        }
    }

    [[nodiscard]] std::set<std::string_view> namesOfItsCalls() const
    {
        std::set<std::string_view> names;
        for (const SyntaxIndex call : rule.calls) {
            names.insert(std::get<RuleCallSyntax>(nodeOf(call).content).ruleName);
        }
        return names;
    }

    // ─── Bare words that may be calls ────────────────────────────────────────

    void rememberTheRuleOfEachName()
    {
        for (const std::uint32_t callable : rule.callableRules) {
            ruleOfEachName.emplace(syntax.rules[callable].name, callable);
        }
    }

    void warnAboutTheBareWord(const BareWordSyntax& bareWord)
    {
        warn(bareWord.span, std::format("`{0}` is the name of a rule: write <{0}> to call it", bareWord.word));
    }

    void warnAboutTheNamesOfOtherRules()
    {
        for (const BareWordSyntax& bareWord : rule.bareWords) {
            const auto named = ruleOfEachName.find(bareWord.word);
            if (named != ruleOfEachName.end() && named->second != ruleNumber) {
                warnAboutTheBareWord(bareWord);
            }
        }
    }

    // A rule is often named after a word that it matches, as in  print = print <Value>  and  if = if|IF. Its own name is
    // reported when a call could be meant there: some way through the rule goes without it, since a rule that always
    // calls itself matches no word, and it is not a branch by itself, where a call would add nothing.
    void warnAboutItsOwnName()
    {
        const std::vector<BareWordSyntax> itsOwnName = bareWordsThatAreItsOwnName();
        if (itsOwnName.empty() || !someWayGoesWithout(itsOwnName, rule.body)) {
            return;
        }
        for (const BareWordSyntax& bareWord : itsOwnName) {
            if (!isABranchByItself(bareWord)) {
                warnAboutTheBareWord(bareWord);
            }
        }
    }

    [[nodiscard]] std::vector<BareWordSyntax> bareWordsThatAreItsOwnName() const
    {
        std::vector<BareWordSyntax> found;
        std::ranges::copy_if(rule.bareWords, std::back_inserter(found), [&](const BareWordSyntax& bareWord) {
            const auto named = ruleOfEachName.find(bareWord.word);
            return named != ruleOfEachName.end() && named->second == ruleNumber;
        });
        return found;
    }

    // The last letter of a word stands for it: a suffix that follows the word applies to that letter, and would apply
    // to the call.
    [[nodiscard]] bool someWayGoesWithout(std::span<const BareWordSyntax> words, SyntaxIndex node) const
    {
        const auto goesWithout = [&](SyntaxIndex part) { return someWayGoesWithout(words, part); };
        const auto endOfTheWord = [](const BareWordSyntax& word) { return word.span.end; };
        return std::visit(
            Overloaded{
                [&](const LiteralCharacterSyntax&) { return !std::ranges::binary_search(words, nodeOf(node).span.end, {}, endOfTheWord); },
                [&](const SequenceSyntax& sequence) { return std::ranges::all_of(sequence.items, goesWithout); },
                [&](const ChoiceSyntax& choice) { return std::ranges::any_of(choice.branches, goesWithout); },
                [&](const PlusSyntax& plus) { return goesWithout(plus.body); },
                [&](const CountedRepetitionSyntax& repetition) { return mayTurnZeroTimes(repetition) || goesWithout(repetition.body); },
                [](const auto&) { return true; },
            },
            nodeOf(node).content);
    }

    [[nodiscard]] bool mayTurnZeroTimes(const CountedRepetitionSyntax& repetition) const
    {
        const IntegerSyntax* leastCount = repetition.leastCount ? std::get_if<IntegerSyntax>(&nodeOf(*repetition.leastCount).content) : nullptr;
        return leastCount == nullptr || leastCount->value == 0;
    }

    [[nodiscard]] bool isABranchByItself(const BareWordSyntax& bareWord) const
    {
        const ChoiceSyntax* choice = std::get_if<ChoiceSyntax>(&nodeOf(rule.body).content);
        if (choice == nullptr) {
            return false;
        }
        const auto branch = std::ranges::lower_bound(choice->branches, bareWord.span.begin, {}, [&](SyntaxIndex each) { return nodeOf(each).span.begin; });
        return branch != choice->branches.end() && nodeOf(*branch).span == bareWord.span;
    }

    // ─── Invisible characters ────────────────────────────────────────────────

    // Said once for the expression, where the first one stands.
    void warnAboutInvisibleCharacters()
    {
        const auto& [first, placeOfTheFirst, count] = rule.invisibleCharacters;
        if (count == 0) {
            return;
        }
        std::string message = std::format("{} stands here, where it cannot be seen; write \\u{{{:X}}} if it is meant", describeInvisibleCharacter(first), static_cast<std::uint32_t>(first));
        if (count > 1) {
            message += std::format(". It is the first of {} such characters in this expression", count);
        }
        warn(placeOfTheFirst, std::move(message));
    }

    const PatternSyntax& syntax;
    const RuleSyntax& rule;
    std::uint32_t ruleNumber;
    std::map<std::string_view, std::uint32_t> ruleOfEachName;
    std::vector<Diagnostic> warnings;
};

}

std::vector<Diagnostic> warningsAboutWhatIsWritten(const PatternSyntax& syntax)
{
    std::vector<Diagnostic> warnings;
    for (std::uint32_t rule = 0; rule < syntax.rules.size(); ++rule) {
        std::ranges::move(WarningsAboutOneRule(syntax, rule).write(), std::back_inserter(warnings));
    }
    return warnings;
}

}
