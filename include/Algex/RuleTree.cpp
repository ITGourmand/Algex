#include "Algex/RuleTree.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace Algex {

namespace {

// Reads the tree depth first. A rule gets its number the first time it is reached, and the rules it was given are
// read right after it.
class RuleTreeReader {
public:
    std::vector<RuleSource> sourcesOfTheTreeOf(const SharedRule& rule)
    {
        numberOf(rule, std::nullopt);
        while (!openRules.empty()) {
            if (openRules.back().placesLeft.empty()) {
                openRules.pop_back();
            } else {
                readTheNextPlaceOfTheLastOpenRule();
            }
        }
        giveAFullNameToTheRulesThatShareAName();
        return std::move(sources);
    }

private:
    // A rule whose given rules are being read, and those that are left to read.
    struct OpenRule {
        std::uint32_t number = 0;
        std::span<SharedRule* const> placesLeft;
    };

    std::uint32_t numberOf(const SharedRule& rule, std::optional<std::uint32_t> ruleThatLedToIt)
    {
        const auto numberWhenNew = static_cast<std::uint32_t>(sources.size());
        const auto [known, isReachedForTheFirstTime] = numberOfEach.try_emplace(&rule, numberWhenNew);
        if (isReachedForTheFirstTime) {
            sources.push_back(sourceThatCallsItselfOnly(rule, numberWhenNew));
            ruleThatLedToEach.push_back(ruleThatLedToIt);
            openRules.push_back({numberWhenNew, rule.givenRules.places()});
        }
        return known->second;
    }

    // A rule before it is given anything: it calls itself, when it has a name to do so, and nothing else. A Rule stays
    // so (docs/decisions.md, D12).
    static RuleSource sourceThatCallsItselfOnly(const SharedRule& rule, std::uint32_t number)
    {
        RuleSource source{.name = rule.texts.name, .expression = rule.texts.expression, .condition = rule.texts.condition};
        source.canBeGivenRules = rule.canBeGivenRules;
        if (!source.name.empty()) {
            source.callableRules.push_back(number);
        }
        return source;
    }

    // Reaching a rule opens it, which may move the open ones: what is needed of the last one is taken first.
    void readTheNextPlaceOfTheLastOpenRule()
    {
        const std::uint32_t openRule = openRules.back().number;
        const SharedRule* const given = openRules.back().placesLeft.front();
        openRules.back().placesLeft = openRules.back().placesLeft.subspan(1);
        if (given == nullptr) {
            return;
        }
        const std::uint32_t givenRule = numberOf(*given, openRule);
        const bool isGivenItself = givenRule == openRule;
        if (!isGivenItself) {
            sources[openRule].callableRules.push_back(givenRule);
        }
    }

    // Rules that bear the same name are told apart by the names of the rules that led to each of them, from the one
    // that is compiled down to it: Line.Key.Word
    void giveAFullNameToTheRulesThatShareAName()
    {
        std::map<std::string_view, std::size_t> countOfEachName;
        for (const RuleSource& source : sources) {
            ++countOfEachName[source.name];
        }
        for (std::uint32_t rule = 0; rule < sources.size(); ++rule) {
            if (countOfEachName[sources[rule].name] > 1) {
                giveItsFullNameTo(rule);
            }
        }
    }

    // The rule that is compiled has nothing above it and keeps its name; compiled without a name, it is left out of
    // the full names. A name that is too long is going to be refused, and is not copied whole for each rule under it.
    void giveItsFullNameTo(std::uint32_t rule)
    {
        std::vector<std::uint32_t> rulesAboveIt;
        for (std::optional<std::uint32_t> above = ruleThatLedToEach[rule]; above; above = ruleThatLedToEach[*above]) {
            if (rulesAboveIt.size() == maximumRulesAboveASharedName) {
                sources[rule].sharesItsNameTooDeep = true;
                return;
            }
            rulesAboveIt.push_back(*above);
        }
        std::string fullName;
        for (const std::uint32_t ruleAbove : rulesAboveIt | std::views::reverse) {
            if (!sources[ruleAbove].name.empty()) {
                fullName.append(sources[ruleAbove].name, 0, maximumLengthOfAName).push_back('.');
            }
        }
        if (!fullName.empty()) {
            sources[rule].fullName = fullName + sources[rule].name;
        }
    }

    std::vector<RuleSource> sources;
    std::vector<std::optional<std::uint32_t>> ruleThatLedToEach;
    std::unordered_map<const SharedRule*, std::uint32_t> numberOfEach;
    std::vector<OpenRule> openRules;
};

}

std::vector<RuleSource> sourcesOfTheTreeOf(const SharedRule& rule)
{
    return RuleTreeReader().sourcesOfTheTreeOf(rule);
}

}
