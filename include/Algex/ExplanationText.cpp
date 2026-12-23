#include "Algex/ExplanationText.hpp"

#include "Algex/Diagnostic.hpp"
#include "Algex/Utf8.hpp"

#include <algorithm>
#include <cstddef>
#include <format>
#include <iterator>
#include <optional>
#include <variant>

namespace Algex {

namespace {

constexpr std::size_t mostLinesOfEachKind = 5;
constexpr std::string_view beginningOfALine = "    ";

std::string placeIn(std::string_view text, std::size_t byteOffset)
{
    const LineAndColumn place = lineAndColumnOf(text, byteOffset);
    return text.contains('\n') ? std::format("line {}, column {}", place.line, place.column) : std::format("column {}", place.column);
}

// One character as itself, several as an expression writes them.
std::string describeCharacters(const CharacterSet& characters)
{
    if (characters == CharacterSet::everyCharacter()) {
        return "any character";
    }
    const bool isOneCharacter = characters.ranges().size() == 1 && characters.ranges().front().first == characters.ranges().front().last;
    return std::format("`{}`", isOneCharacter ? quotedInAMessage(encodeUtf8(std::u32string(1, characters.ranges().front().first))) : characters.describe());
}

// As they come in the pattern or, when there are many of them, all together.
std::vector<std::string> describeEachSet(const std::vector<CharacterSet>& sets)
{
    constexpr std::size_t mostSetsToldApart = 4;
    std::vector<std::string> descriptions;
    if (sets.size() <= mostSetsToldApart) {
        std::ranges::transform(sets, std::back_inserter(descriptions), describeCharacters);
    } else {
        descriptions.push_back(describeCharacters(std::ranges::fold_left(sets, CharacterSet::none(), &CharacterSet::joinedWith)));
    }
    return descriptions;
}

class ExplanationWriter {
public:
    ExplanationWriter(std::string_view utf8Word, const KernelPattern& kernelPattern, const std::vector<RuleSource>& rulesAsWritten)
        : word(utf8Word)
        , pattern(kernelPattern)
        , writtenRules(rulesAsWritten)
    {
        for (std::size_t byteOffset = 0; byteOffset <= word.size(); ++byteOffset) {
            if (byteOffset == word.size() || !isUtf8ContinuationByte(word[byteOffset])) {
                byteOffsetOfCharacter.push_back(byteOffset);
            }
        }
    }

    std::string describeWay(const Explanation& explanation)
    {
        text = "accepted\n";
        for (const RuleOfTheWay& rule : explanation.way) {
            constexpr std::size_t spacesOfOneLevel = 2;
            addLine(std::format("{}{} {}{}", std::string(spacesOfOneLevel * rule.depth, ' '), nameOf(rule.read.rule), whatItRead(rule.read), withItsValues(rule.read)));
        }
        addHowManyAreLeft(explanation.ruleCountOfTheWay - explanation.way.size(), "rule");
        addWhatIsMissingFrom(explanation);
        return text;
    }

    std::string describeStop(const Explanation& explanation)
    {
        text = describePlace(explanation.stopsAt);
        addTheFirstOnes(explanation.failedConditions, "condition", [&](const FailedCondition& failed) { return describeFailedCondition(failed); });
        addTheFirstOnes(explanation.expected, "rule", [&](const WhatWasExpected& expected) { return describeExpectation(expected); });
        addWhatIsMissingFrom(explanation);
        return text;
    }

private:
    void addLine(std::string_view line) { text.append(beginningOfALine).append(line).push_back('\n'); }

    void addWhatIsMissingFrom(const Explanation& explanation)
    {
        if (explanation.isCutShort) {
            addLine("the word is too long, or can be read in too many ways, for more to be said");
        }
    }

    template <typename Things, typename Describe>
    void addTheFirstOnes(const Things& things, std::string_view whatOneIs, const Describe& describeOne)
    {
        const std::size_t shownCount = std::min(things.size(), mostLinesOfEachKind);
        for (std::size_t index = 0; index < shownCount; ++index) {
            addLine(describeOne(things[index]));
        }
        addHowManyAreLeft(things.size() - shownCount, whatOneIs);
    }

    void addHowManyAreLeft(std::size_t count, std::string_view whatOneIs)
    {
        if (count > 0) {
            addLine(std::format("\u2026 and {} more {}{}", count, whatOneIs, count == 1 ? "" : "s"));
        }
    }

    // What cannot come there, then the place shown in the word.
    [[nodiscard]] std::string describePlace(std::size_t position) const
    {
        const bool isTheEndOfTheWord = position + 1 == byteOffsetOfCharacter.size();
        const std::size_t begin = byteOffsetOfCharacter[position];
        const std::size_t end = isTheEndOfTheWord ? begin : byteOffsetOfCharacter[position + 1];
        const std::string whatIsNotPossible = isTheEndOfTheWord ? "the word cannot end here" : std::format("`{}` cannot come here", quotedInAMessage(word.substr(begin, end - begin)));
        return std::format("refused at {}: {}\n{}", placeIn(word, begin), whatIsNotPossible, underlinedExcerpt(word, begin, end));
    }

    [[nodiscard]] std::string describeFailedCondition(const FailedCondition& failed) const
    {
        const std::string rule = std::format("{}{}", nameOf(failed.read.rule), whereItBegan(failed.read));
        const std::string condition = whatHasToHoldIn(failed.read.rule);
        return failed.isAtTheEndOfTheRule ? std::format("{} read {}{}: {} does not hold", rule, whatItRead(failed.read), withItsValues(failed.read), condition)
                                          : std::format("{}{}: {} cannot hold", rule, withItsValues(failed.read), condition);
    }

    [[nodiscard]] std::string describeExpectation(const WhatWasExpected& expected) const
    {
        return std::format("{}{}{} expects {}", nameOf(expected.read.rule), whereItBegan(expected.read), withItsValues(expected.read), whatIsExpectedIn(expected));
    }

    [[nodiscard]] std::string_view nameOf(RuleIndex rule) const
    {
        const std::string& name = nameAmongAllRules(writtenRules[rule]);
        return name.empty() ? "the pattern" : std::string_view(name);
    }

    [[nodiscard]] std::string whatItRead(const RuleInAWord& read) const
    {
        const std::size_t begin = byteOffsetOfCharacter[read.begin];
        return std::format("\"{}\"", quotedInAMessage(word.substr(begin, byteOffsetOfCharacter[read.end] - begin)));
    }

    // A rule that began with the word says nothing of it, nor of the line when it is the one where the word stops.
    [[nodiscard]] std::string whereItBegan(const RuleInAWord& read) const
    {
        if (read.begin == 0) {
            return {};
        }
        const LineAndColumn place = lineAndColumnOf(word, byteOffsetOfCharacter[read.begin]);
        const bool isOnTheSameLine = place.line == lineAndColumnOf(word, byteOffsetOfCharacter[read.end]).line;
        return isOnTheSameLine ? std::format(" from column {}", place.column) : std::format(" from line {}, column {}", place.line, place.column);
    }

    [[nodiscard]] static std::string whatIsExpectedIn(const WhatWasExpected& expected)
    {
        std::vector<std::string> choices = describeEachSet(expected.characters);
        if (expected.orTheEndOfTheWord) {
            choices.emplace_back("the end of the word");
        }
        return choiceInAMessage(choices);
    }

    // The variables that the rule names, and not the ones that the translation made.
    [[nodiscard]] std::string withItsValues(const RuleInAWord& read) const
    {
        std::string values;
        for (std::size_t variable = 0; variable < read.values.size(); ++variable) {
            const std::string& name = pattern.rules[read.rule].variableNames[variable];
            const AllowedValues allowed = read.values[variable];
            if (!isMadeByTheTranslation(name) && !allowed.isEveryValue()) {
                values += std::format("{}{} {} {}", values.empty() ? " with " : ", ", name, allowed.isExact() ? "=" : ">=", allowed.least);
            }
        }
        return values;
    }

    [[nodiscard]] static bool isMadeByTheTranslation(std::string_view variableName) { return variableName.starts_with('#'); }

    [[nodiscard]] std::string whatHasToHoldIn(RuleIndex rule) const
    {
        const std::string& condition = writtenRules[rule].condition;
        const bool isWithoutCondition = std::ranges::all_of(condition, [](char character) { return character == ' ' || character == '\t' || character == '\n' || character == '\r'; });
        const std::string_view aComputedCount = "one of its computed counts";
        if (isWithoutCondition) {
            return std::string(aComputedCount);
        }
        return std::format("{}{}", quotedInAMessage(condition), holdsAComputedCount(rule) ? std::format(", or {},", aComputedCount) : "");
    }

    // The turns of b{n+1} are counted by a variable of their own, which a condition of its own ties to n + 1.
    [[nodiscard]] bool holdsAComputedCount(RuleIndex rule) const
    {
        const RuleIndex theOnlyRule[] = {rule};
        const std::vector<ExpressionIndex> expressions = expressionsOfEachRule(pattern, theOnlyRule).front();
        return std::ranges::any_of(expressions, [&](ExpressionIndex expression) {
            const BoundRepetition* repetition = std::get_if<BoundRepetition>(&pattern.expressions[expression]);
            return repetition != nullptr && !isTheEmptyWord(pattern, repetition->body) && isMadeByTheTranslation(pattern.rules[rule].variableNames[repetition->countVariable]);
        });
    }

    std::string_view word;
    const KernelPattern& pattern;
    const std::vector<RuleSource>& writtenRules;
    // And one more: the end of the word.
    std::vector<std::size_t> byteOffsetOfCharacter;
    std::string text;
};

}

std::string describe(const Explanation& explanation, std::string_view utf8Word, const KernelPattern& pattern, const std::vector<RuleSource>& writtenRules)
{
    ExplanationWriter writer(utf8Word, pattern, writtenRules);
    return explanation.isAccepted ? writer.describeWay(explanation) : writer.describeStop(explanation);
}

std::string describeTextThatIsNotUtf8(std::string_view text)
{
    std::size_t byteOffset = 0;
    while (const std::optional<DecodedCharacter> decoded = decodeUtf8CharacterAt(text, byteOffset)) {
        byteOffset += decoded->byteCount;
    }
    return std::format("refused at {}: the text is not valid UTF-8 here\n{}", placeIn(text, byteOffset), underlinedExcerpt(text, byteOffset, byteOffset + 1));
}

}
