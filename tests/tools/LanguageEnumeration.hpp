#pragma once

#include "Algex/Algex.hpp"
#include "Algex/Overloaded.hpp"

#include <cstddef>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace LanguageEnumeration {

using Language = std::set<std::u32string>;

// The equations of docs/semantics.md, applied as they are written: the languages of the rules start empty and grow
// until they are stable; every valuation with values up to maximumValue is tried, and the words longer than
// maximumLength are dropped. Far too slow for anything but a second opinion on short words.
class EquationsAppliedDirectly {
public:
    EquationsAppliedDirectly(const Algex::KernelPattern& kernelPattern, std::u32string_view alphabetOfTheWords, std::size_t maximumLengthOfWords, Algex::Integer maximumValueOfVariables)
        : pattern(kernelPattern)
        , alphabet(alphabetOfTheWords)
        , maximumLength(maximumLengthOfWords)
        , maximumValue(maximumValueOfVariables)
        , languageOfRule(kernelPattern.rules.size())
    {
        bool someLanguageGrew = true;
        while (someLanguageGrew) {
            someLanguageGrew = false;
            for (std::size_t rule = 0; rule < pattern.rules.size(); ++rule) {
                Language language = languageOfRuleFromTheCurrentOnes(pattern.rules[rule]);
                if (language.size() != languageOfRule[rule].size()) {
                    languageOfRule[rule] = std::move(language);
                    someLanguageGrew = true;
                }
            }
        }
    }

    [[nodiscard]] const Language& languageOf(Algex::RuleIndex rule) const { return languageOfRule[rule]; }

private:
    // L(A) = the union of ⟦body⟧ν over the valuations ν that satisfy the condition of A
    Language languageOfRuleFromTheCurrentOnes(const Algex::KernelRule& rule) const
    {
        Language language;
        std::vector<Algex::Integer> valuation(rule.variableNames.size(), 0);
        for (;;) {
            if (conditionHolds(rule.condition, valuation)) {
                language.merge(languageOf(rule.body, valuation));
            }
            std::size_t variable = 0;
            while (variable < valuation.size() && valuation[variable] == maximumValue) {
                valuation[variable] = 0;
                ++variable;
            }
            if (variable == valuation.size()) {
                return language;
            }
            ++valuation[variable];
        }
    }

    Language concatenationOf(const Language& first, const Language& second) const
    {
        Language concatenation;
        for (const std::u32string& head : first) {
            for (const std::u32string& tail : second) {
                if (head.size() + tail.size() <= maximumLength) {
                    concatenation.insert(head + tail);
                }
            }
        }
        return concatenation;
    }

    Language languageOf(Algex::ExpressionIndex expression, const std::vector<Algex::Integer>& valuation) const
    {
        return std::visit(
            Algex::Overloaded{
                [&](const Algex::OneCharacter& oneCharacter) {
                    Language language;
                    for (const char32_t character : alphabet) {
                        if (maximumLength >= 1 && oneCharacter.allowedCharacters.contains(character)) {
                            language.insert(std::u32string(1, character));
                        }
                    }
                    return language;
                },
                [&](const Algex::Concatenation& concatenation) {
                    Language language{std::u32string{}};
                    for (const Algex::ExpressionIndex part : concatenation.parts) {
                        language = concatenationOf(language, languageOf(part, valuation));
                    }
                    return language;
                },
                [&](const Algex::Alternative& alternative) {
                    Language language;
                    for (const Algex::ExpressionIndex branch : alternative.branches) {
                        language.merge(languageOf(branch, valuation));
                    }
                    return language;
                },
                [&](const Algex::RuleCall& call) { return languageOfRule[call.rule]; },
                [&](const Algex::BoundRepetition& repetition) {
                    const Language body = languageOf(repetition.body, valuation);
                    Language language{std::u32string{}};
                    for (Algex::Integer turn = 0; turn < valuation[repetition.countVariable] && !language.empty(); ++turn) {
                        language = concatenationOf(language, body);
                    }
                    return language;
                },
            },
            pattern.expressions[expression]);
    }

    bool conditionHolds(Algex::ConditionIndex condition, const std::vector<Algex::Integer>& valuation) const
    {
        return std::visit(
            Algex::Overloaded{
                [&](const Algex::AtMostZero& atMostZero) {
                    Algex::Integer value = atMostZero.expression.constant;
                    for (const Algex::ScaledVariable& scaledVariable : atMostZero.expression.scaledVariables) {
                        value += scaledVariable.coefficient * valuation[scaledVariable.variable];
                    }
                    return value <= 0;
                },
                [&](const Algex::Conjunction& conjunction) {
                    for (const Algex::ConditionIndex operand : conjunction.operands) {
                        if (!conditionHolds(operand, valuation)) {
                            return false;
                        }
                    }
                    return true;
                },
                [&](const Algex::Disjunction& disjunction) {
                    for (const Algex::ConditionIndex operand : disjunction.operands) {
                        if (conditionHolds(operand, valuation)) {
                            return true;
                        }
                    }
                    return false;
                },
                [&](const Algex::Negation& negation) { return !conditionHolds(negation.operand, valuation); },
            },
            pattern.conditions[condition]);
    }

    const Algex::KernelPattern& pattern;
    std::u32string_view alphabet;
    std::size_t maximumLength;
    Algex::Integer maximumValue;
    std::vector<Language> languageOfRule;
};

// Every word over the alphabet, up to the given length.
inline std::vector<std::u32string> everyWordUpTo(std::u32string_view alphabet, std::size_t maximumLength)
{
    std::vector<std::u32string> words{std::u32string{}};
    std::size_t firstWordOfTheLastLength = 0;
    for (std::size_t length = 1; length <= maximumLength; ++length) {
        const std::size_t endOfTheLastLength = words.size();
        for (std::size_t shorter = firstWordOfTheLastLength; shorter < endOfTheLastLength; ++shorter) {
            for (const char32_t character : alphabet) {
                words.push_back(words[shorter] + character);
            }
        }
        firstWordOfTheLastLength = endOfTheLastLength;
    }
    return words;
}

}
