#pragma once

#include "Algex/Algex.hpp"
#include "Algex/JoinedBlocks.hpp"
#include "Algex/WordExplainer.hpp"
#include "LanguageEnumeration.hpp"
#include "ReferenceRecognizer.hpp"
#include "Testing.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// Checks explanations without trusting what made them.

namespace ExplanationChecking {

// Checks a way to read a word, rule by rule: the body of the rule, with the values given to its variables, matches what
// the rule read when each call reads what the way says of it, and the condition holds for these values.
class WayChecker {
public:
    WayChecker(const Algex::KernelPattern& kernelPattern, std::u32string_view checkedWord, const std::vector<Algex::RuleOfTheWay>& wayToCheck)
        : pattern(kernelPattern)
        , word(checkedWord)
        , way(wayToCheck)
    {
    }

    bool isAWayToReadTheWord(Algex::RuleIndex startRule)
    {
        if (way.empty() || way[0].read.rule != startRule || way[0].read.begin != 0 || way[0].read.end != word.size() || way[0].depth != 0) {
            return false;
        }
        for (std::size_t rule = 0; rule < way.size(); ++rule) {
            if (!isRight(rule)) {
                return false;
            }
        }
        return true;
    }

private:
    // How far the word was read, and how many of the rules that were called.
    using Progress = std::pair<std::size_t, std::size_t>;

    bool isRight(std::size_t rule)
    {
        const Algex::RuleInAWord& read = way[rule].read;
        called.clear();
        for (std::size_t next = rule + 1; next < way.size() && way[next].depth > way[rule].depth; ++next) {
            if (way[next].depth == way[rule].depth + 1) {
                called.push_back(way[next].read);
            }
        }
        const bool hasANumberForEachVariable = std::ranges::all_of(read.values, &Algex::AllowedValues::isExact);
        return hasANumberForEachVariable && Algex::conditionHasSolution(pattern, pattern.rules[read.rule].condition, read.values)
            && progressAfter(pattern.rules[read.rule].body, {read.begin, 0}, read.values).contains({read.end, called.size()});
    }

    std::set<Progress> progressAfter(Algex::ExpressionIndex expression, Progress before, const Algex::ValuationBox& values)
    {
        return std::visit(
            Algex::Overloaded{
                [&](const Algex::OneCharacter& oneCharacter) {
                    const bool isRead = before.first < word.size() && oneCharacter.allowedCharacters.contains(word[before.first]);
                    return isRead ? std::set<Progress>{{before.first + 1, before.second}} : std::set<Progress>();
                },
                [&](const Algex::Concatenation& concatenation) {
                    std::set<Progress> progress{before};
                    for (const Algex::ExpressionIndex part : concatenation.parts) {
                        progress = progressAfterEach(part, progress, values);
                    }
                    return progress;
                },
                [&](const Algex::Alternative& alternative) {
                    std::set<Progress> progress;
                    for (const Algex::ExpressionIndex branch : alternative.branches) {
                        progress.merge(progressAfter(branch, before, values));
                    }
                    return progress;
                },
                [&](const Algex::RuleCall& call) { return progressAfterTheCallOf(call.rule, before); },
                [&](const Algex::BoundRepetition& repetition) {
                    std::set<Progress> progress{before};
                    for (Algex::Integer turn = 0; turn < values[repetition.countVariable].least; ++turn) {
                        progress = progressAfterEach(repetition.body, progress, values);
                    }
                    return progress;
                },
            },
            pattern.expressions[expression]);
    }

    std::set<Progress> progressAfterEach(Algex::ExpressionIndex expression, const std::set<Progress>& progress, const Algex::ValuationBox& values)
    {
        std::set<Progress> after;
        for (const Progress& before : progress) {
            after.merge(progressAfter(expression, before, values));
        }
        return after;
    }

    // A rule that read nothing is not in the way. Neither is one that the translation made: the values of its variables are
    // tried one after the other.
    std::set<Progress> progressAfterTheCallOf(Algex::RuleIndex rule, Progress before)
    {
        if (pattern.rules[rule].isGenerated) {
            return progressInAGeneratedRule(rule, before);
        }
        std::set<Progress> progress;
        if (before.second < called.size() && called[before.second].rule == rule && called[before.second].begin == before.first) {
            progress.insert({called[before.second].end, before.second + 1});
        }
        if (ReferenceRecognizer::wordBelongsToRule(pattern, rule, U"")) {
            progress.insert(before);
        }
        return progress;
    }

    std::set<Progress> progressInAGeneratedRule(Algex::RuleIndex rule, Progress before)
    {
        const Algex::Integer greatestValue = static_cast<Algex::Integer>(word.size()) + 3;
        std::set<Progress> progress;
        Algex::ValuationBox values(pattern.rules[rule].variableNames.size(), Algex::AllowedValues::exactly(0));
        for (std::size_t variable = 0; variable <= values.size();) {
            if (Algex::conditionHasSolution(pattern, pattern.rules[rule].condition, values)) {
                progress.merge(progressAfter(pattern.rules[rule].body, before, values));
            }
            for (variable = 0; variable < values.size() && values[variable].least == greatestValue; ++variable) {
                values[variable] = Algex::AllowedValues::exactly(0);
            }
            if (variable == values.size()) {
                break;
            }
            values[variable] = Algex::AllowedValues::exactly(values[variable].least + 1);
        }
        return progress;
    }

    const Algex::KernelPattern& pattern;
    std::u32string_view word;
    const std::vector<Algex::RuleOfTheWay>& way;
    std::vector<Algex::RuleInAWord> called;
};

inline bool mayBeReadIn(const Algex::WhatWasExpected& expected, char32_t character)
{
    return std::ranges::any_of(expected.characters, [&](const Algex::CharacterSet& characters) { return characters.contains(character); });
}

// The words of the language that begin with what was read go on as the explanation says, and none goes on as the word does.
inline bool stopsWhereTheLanguageDoes(const Algex::Explanation& explanation, const std::u32string& word, const std::set<std::u32string>& language)
{
    const std::u32string whatWasRead = word.substr(0, explanation.stopsAt);
    const std::u32string whatWasRefused = word.substr(0, explanation.stopsAt + 1);
    const bool isTheEndRefused = whatWasRefused == whatWasRead;
    const auto isExpected = [&](const std::u32string& other) {
        return std::ranges::any_of(explanation.expected, [&](const Algex::WhatWasExpected& expected) {
            return other.size() == whatWasRead.size() ? expected.orTheEndOfTheWord : mayBeReadIn(expected, other[whatWasRead.size()]);
        });
    };
    return std::ranges::all_of(language, [&](const std::u32string& other) {
        const bool isRefused = isTheEndRefused ? other == word : other.starts_with(whatWasRefused);
        return !other.starts_with(whatWasRead) || (!isRefused && isExpected(other));
    });
}

inline bool isReadBeyond(std::size_t position, std::u32string_view word, const Algex::KernelPattern& pattern)
{
    const Algex::Explanation explanation = Algex::explanationOf(word, pattern, pattern.startRule);
    return explanation.isAccepted || explanation.stopsAt > position;
}

// Whatever was expected can be read there.
inline bool whatWasExpectedIsPossible(const Algex::Explanation& explanation, const std::u32string& word, std::u32string_view alphabet, const Algex::KernelPattern& pattern)
{
    const std::u32string whatWasRead = word.substr(0, explanation.stopsAt);
    return std::ranges::all_of(explanation.expected, [&](const Algex::WhatWasExpected& expected) {
        const bool isTheEndPossible = !expected.orTheEndOfTheWord || Algex::explanationOf(whatWasRead, pattern, pattern.startRule).isAccepted;
        return isTheEndPossible && std::ranges::all_of(alphabet, [&](char32_t character) {
            return !mayBeReadIn(expected, character) || isReadBeyond(explanation.stopsAt, whatWasRead + character, pattern);
        });
    });
}

inline Algex::KernelPattern withoutTheConditionsOf(const std::vector<Algex::RuleIndex>& rules, Algex::KernelPattern pattern)
{
    const Algex::ConditionIndex noRequirement = pattern.add(Algex::Conjunction{});
    for (const Algex::RuleIndex rule : rules) {
        pattern.rules[rule].condition = noRequirement;
    }
    return pattern;
}

// What a rule read to its end is a word of the rule without its condition, and not with it. The values do not satisfy the
// condition, unless they are those of blocks that were joined: then the length of the blocks is what does not.
inline bool isAConditionThatFails(const Algex::FailedCondition& failed, const std::u32string& word, const Algex::KernelPattern& pattern, const Algex::KernelPattern& withoutTheCondition)
{
    const Algex::RuleIndex rule = failed.read.rule;
    const std::u32string whatTheRuleRead = word.substr(failed.read.begin, failed.read.end - failed.read.begin);
    const bool isStoppedByTheCondition = !failed.isAtTheEndOfTheRule
        || (ReferenceRecognizer::wordBelongsToRule(withoutTheCondition, rule, whatTheRuleRead) && !ReferenceRecognizer::wordBelongsToRule(pattern, rule, whatTheRuleRead));
    const Algex::KernelPattern onceJoined = Algex::withNeighbouringBlocksJoined(pattern, Algex::BlocksToJoin::CountedApart);
    const bool hasJoinedBlocks = onceJoined.rules[rule].variableNames.size() > pattern.rules[rule].variableNames.size();
    return isStoppedByTheCondition && (hasJoinedBlocks || !Algex::conditionHasSolution(pattern, pattern.rules[rule].condition, failed.read.values));
}

// The word goes further without these conditions.
inline bool failedConditionsStopTheWord(const Algex::Explanation& explanation, const std::u32string& word, const Algex::KernelPattern& pattern)
{
    std::vector<Algex::RuleIndex> rules;
    for (const Algex::FailedCondition& failed : explanation.failedConditions) {
        rules.push_back(failed.read.rule);
    }
    const Algex::KernelPattern withoutThem = withoutTheConditionsOf(rules, pattern);
    return std::ranges::all_of(explanation.failedConditions, [&](const Algex::FailedCondition& failed) { return isAConditionThatFails(failed, word, pattern, withoutThem); })
        && (rules.empty() || isReadBeyond(explanation.stopsAt, word, withoutThem));
}

inline bool comesBackToItself(Algex::RuleIndex rule, const Algex::KernelPattern& kernel)
{
    const std::vector<Algex::ExpressionIndex> expressions = Algex::expressionsOfEachRule(kernel, std::vector{rule}).front();
    return std::ranges::any_of(expressions, [&](Algex::ExpressionIndex expression) {
        const Algex::RuleCall* call = std::get_if<Algex::RuleCall>(&kernel.expressions[expression]);
        return call != nullptr && std::ranges::contains(Algex::rulesReachableFrom(kernel, call->rule), rule);
    });
}

// The rules that the translation makes are loops with one count, and they never come back to themselves. The other rules of
// a random kernel are taken for written ones.
inline Algex::KernelPattern asTheTranslationMakesThem(Algex::KernelPattern kernel)
{
    for (Algex::RuleIndex rule = 0; rule < kernel.rules.size(); ++rule) {
        const bool mayBeGenerated = kernel.rules[rule].variableNames.size() <= 1 && !comesBackToItself(rule, kernel);
        kernel.rules[rule].isGenerated = kernel.rules[rule].isGenerated && mayBeGenerated;
    }
    return kernel;
}

// The explanation of every word up to a length. maximumValue must be large enough for the rules: no valuation with a larger
// value may be needed for these words.
inline void expectRightExplanations(const Algex::KernelPattern& kernel, std::size_t maximumLength, Algex::Integer maximumValue)
{
    constexpr std::u32string_view alphabet = U"ab";
    constexpr std::size_t everyRule = 1'000'000;
    const LanguageEnumeration::EquationsAppliedDirectly equations(kernel, alphabet, maximumLength, maximumValue);
    const auto& language = equations.languageOf(kernel.startRule);
    const std::set<std::u32string> wordsOfTheLanguage(language.begin(), language.end());
    for (const std::u32string& word : LanguageEnumeration::everyWordUpTo(alphabet, maximumLength)) {
        const Algex::Explanation explanation = Algex::explanationOf(word, kernel, kernel.startRule, {.mostRules = everyRule});
        const auto expectThatIt = [&](bool isRight, std::string_view whatIsWrong) {
            Testing::expectTrue(isRight, std::format("the explanation of \"{}\" {} for\n{}", Algex::encodeUtf8(word), whatIsWrong, Algex::describeKernelPattern(kernel)));
        };
        expectThatIt(explanation.isAccepted == wordsOfTheLanguage.contains(word), "gives the wrong answer");
        if (explanation.isAccepted) {
            expectThatIt(WayChecker(kernel, word, explanation.way).isAWayToReadTheWord(kernel.startRule), "is not a way to read it");
        } else {
            expectThatIt(stopsWhereTheLanguageDoes(explanation, word, wordsOfTheLanguage), "stops at the wrong place, or leaves out what was expected");
            expectThatIt(whatWasExpectedIsPossible(explanation, word, alphabet, kernel), "expects what cannot come");
            expectThatIt(failedConditionsStopTheWord(explanation, word, kernel), "blames a condition that does not stop the word");
        }
    }
}

}
