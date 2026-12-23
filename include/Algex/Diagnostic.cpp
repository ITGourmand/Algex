#include "Algex/Diagnostic.hpp"

#include "Algex/InvisibleCharacter.hpp"
#include "Algex/Utf8.hpp"

#include <algorithm>
#include <optional>
#include <utility>

namespace Algex {

namespace {

// A line is shown whole up to this many characters. A longer one is cut, and then this many characters are shown
// before the place that the excerpt is about.
constexpr std::size_t mostCharactersOfAnExcerpt = 120;
constexpr std::size_t charactersShownBeforeThePlace = 40;
constexpr std::string_view markOfACut = "\u2026";

// No full name that is accepted is longer. A name that is refused can be, and may hold anything.
constexpr std::size_t longestFullName = (maximumRulesAboveASharedName + 1) * (maximumLengthOfAName + 1);

std::size_t characterCount(std::string_view text)
{
    return text.size() - static_cast<std::size_t>(std::ranges::count_if(text, isUtf8ContinuationByte));
}

std::size_t startOfLineContaining(std::string_view text, std::size_t byteOffset)
{
    const std::size_t previousLineBreak = byteOffset == 0 ? std::string_view::npos : text.rfind('\n', byteOffset - 1);
    return previousLineBreak == std::string_view::npos ? 0 : previousLineBreak + 1;
}

std::size_t endOfLineContaining(std::string_view text, std::size_t byteOffset)
{
    const std::size_t lineBreak = text.find('\n', byteOffset);
    return lineBreak == std::string_view::npos ? text.size() : lineBreak;
}

std::string_view nameOfPart(RulePart part)
{
    switch (part) {
    case RulePart::Name: return "name";
    case RulePart::Expression: return "expression";
    case RulePart::Condition: return "condition";
    }
    std::unreachable();
}

// Where the character that stands so many characters before byteOffset begins, or lineStart when the line starts
// later than that.
std::size_t offsetOfCharactersBefore(std::string_view text, std::size_t byteOffset, std::size_t charactersToGoBack, std::size_t lineStart)
{
    while (byteOffset > lineStart && charactersToGoBack > 0) {
        --byteOffset;
        if (!isUtf8ContinuationByte(text[byteOffset])) {
            --charactersToGoBack;
        }
    }
    return byteOffset;
}

// A character of the text as an excerpt shows it, and the bytes it stands for. A tab, another control character or an
// invisible one is shown as a space, and a byte that is not well-formed UTF-8 as U+FFFD: the underline stays below
// what it marks, and the excerpt can be printed whatever the text holds.
DecodedCharacter characterShownAt(std::string_view text, std::size_t byteOffset)
{
    const std::optional<DecodedCharacter> decoded = decodeUtf8CharacterAt(text, byteOffset);
    if (!decoded) {
        return {replacementCharacter, 1};
    }
    return {isShownAsItself(decoded->character) ? decoded->character : U' ', decoded->byteCount};
}

// Where the excerpt of a line begins: with the line when it is shown whole or when the place is near its start,
// some characters before the place otherwise.
std::size_t beginOfExcerpt(std::string_view textUpToTheEndOfTheLine, std::size_t lineStart, std::size_t place)
{
    const bool lineIsShownWhole = offsetOfCharactersBefore(textUpToTheEndOfTheLine, textUpToTheEndOfTheLine.size(), mostCharactersOfAnExcerpt, lineStart) == lineStart;
    const bool placeIsNearTheStart = offsetOfCharactersBefore(textUpToTheEndOfTheLine, place, mostCharactersOfAnExcerpt - charactersShownBeforeThePlace, lineStart) == lineStart;
    return lineIsShownWhole || placeIsNearTheStart ? lineStart : offsetOfCharactersBefore(textUpToTheEndOfTheLine, place, charactersShownBeforeThePlace, lineStart);
}

struct Excerpt {
    std::string shownCharacters;
    std::size_t charactersBeforeTheUnderline = 0;
    std::size_t underlinedCharacters = 0;
    std::size_t byteOffsetOfItsEnd = 0;
};

Excerpt excerptOf(std::string_view textUpToTheEndOfTheLine, std::size_t excerptBegin, std::size_t underlineBegin, std::size_t underlineEnd)
{
    Excerpt excerpt;
    std::size_t& byteOffset = excerpt.byteOffsetOfItsEnd;
    byteOffset = excerptBegin;
    for (std::size_t shownCount = 0; byteOffset < textUpToTheEndOfTheLine.size() && shownCount < mostCharactersOfAnExcerpt; ++shownCount) {
        const DecodedCharacter shown = characterShownAt(textUpToTheEndOfTheLine, byteOffset);
        excerpt.charactersBeforeTheUnderline += byteOffset < underlineBegin ? 1 : 0;
        excerpt.underlinedCharacters += byteOffset >= underlineBegin && byteOffset < underlineEnd ? 1 : 0;
        appendUtf8(excerpt.shownCharacters, shown.character);
        byteOffset += shown.byteCount;
    }
    return excerpt;
}

}

// A long line is cut around the place where the bytes begin, and each cut is marked.
std::string underlinedExcerpt(std::string_view text, std::size_t begin, std::size_t end)
{
    const std::size_t spanBegin = std::min(begin, text.size());
    const std::size_t lineStart = startOfLineContaining(text, spanBegin);
    const std::string_view textUpToTheEndOfTheLine = text.substr(0, endOfLineContaining(text, spanBegin));
    const std::size_t underlineEnd = std::clamp(end, spanBegin, textUpToTheEndOfTheLine.size());
    const std::size_t excerptBegin = beginOfExcerpt(textUpToTheEndOfTheLine, lineStart, spanBegin);
    const Excerpt excerpt = excerptOf(textUpToTheEndOfTheLine, excerptBegin, spanBegin, underlineEnd);
    const std::string_view cutBefore = excerptBegin > lineStart ? markOfACut : "";
    const std::string_view cutAfter = excerpt.byteOffsetOfItsEnd < textUpToTheEndOfTheLine.size() ? markOfACut : "";
    return std::format("    {}{}{}\n    {}{}\n", cutBefore, excerpt.shownCharacters, cutAfter, std::string(excerpt.charactersBeforeTheUnderline + (cutBefore.empty() ? 0 : 1), ' '),
        std::string(std::max<std::size_t>(1, excerpt.underlinedCharacters), '^'));
}

std::string quotedInAMessage(std::string_view text, std::size_t mostCharacters)
{
    std::string quoted;
    std::size_t byteOffset = 0;
    for (std::size_t quotedCount = 0; byteOffset < text.size() && quotedCount < mostCharacters; ++quotedCount) {
        const DecodedCharacter character = decodeUtf8CharacterAt(text, byteOffset).value_or(DecodedCharacter{replacementCharacter, 1});
        if (!appendEscapeUnlessShownAsItself(quoted, character.character)) {
            appendUtf8(quoted, character.character);
        }
        byteOffset += character.byteCount;
    }
    return byteOffset < text.size() ? quoted.append(markOfACut) : quoted;
}

std::string choiceInAMessage(const std::vector<std::string>& choices)
{
    std::string list;
    for (std::size_t choice = 0; choice < choices.size(); ++choice) {
        list += choice == 0 ? "" : choice + 1 == choices.size() ? " or " : ", ";
        list += choices[choice];
    }
    return list;
}

LineAndColumn lineAndColumnOf(std::string_view text, std::size_t byteOffset)
{
    byteOffset = std::min(byteOffset, text.size());
    const std::size_t lineStart = startOfLineContaining(text, byteOffset);
    const std::size_t precedingLineBreaks = static_cast<std::size_t>(std::ranges::count(text.substr(0, lineStart), '\n'));
    return {precedingLineBreaks + 1, characterCount(text.substr(lineStart, byteOffset - lineStart)) + 1};
}

namespace {

// src/main.cpp:12:49:
std::string writtenBeforeAMessage(const PlaceInAProgram& place)
{
    if (place.file.empty()) {
        return {};
    }
    std::string text = place.file;
    for (const std::uint32_t number : {place.line, place.column}) {
        if (number > 0) {
            text += std::format(":{}", number);
        }
    }
    return text + ": ";
}

std::vector<Diagnostic> firstOnesKept(std::vector<Diagnostic> diagnostics, Severity severity)
{
    if (diagnostics.size() <= maximumDiagnosticsKept) {
        return diagnostics;
    }
    const std::size_t count = diagnostics.size();
    diagnostics.erase(diagnostics.begin() + maximumDiagnosticsKept, diagnostics.end());
    diagnostics.push_back({SourceSpan{0, 0, 0, RulePart::Name},
        std::format("only the first {} {} are shown, out of {}", maximumDiagnosticsKept, severity == Severity::Refusal ? "errors" : "warnings", count)});
    return diagnostics;
}

}

Diagnostics::Diagnostics(Severity severityOfEach, std::vector<Diagnostic> diagnostics, std::shared_ptr<const std::vector<RuleSource>> compiledRules,
    PlaceInAProgram placeOfTheCall)
    : severity(severityOfEach)
    , entries(firstOnesKept(std::move(diagnostics), severityOfEach))
    , rules(std::move(compiledRules))
    , callPlace(std::move(placeOfTheCall))
{
}

std::string_view Diagnostics::textOf(const Diagnostic& diagnostic) const
{
    const RuleSource& rule = rules->at(diagnostic.span.rule);
    switch (diagnostic.span.part) {
    case RulePart::Name: return rule.name;
    case RulePart::Expression: return rule.expression;
    case RulePart::Condition: return rule.condition;
    }
    std::unreachable();
}

std::string Diagnostics::placeOf(const Diagnostic& diagnostic) const
{
    if (diagnostic.span.part == RulePart::Name) {
        return {};
    }
    const std::string_view text = textOf(diagnostic);
    const LineAndColumn position = lineAndColumnOf(text, diagnostic.span.begin);
    const std::string ruleName = quotedInAMessage(nameAmongAllRules(rules->at(diagnostic.span.rule)), longestFullName);
    std::string place(nameOfPart(diagnostic.span.part));
    if (!ruleName.empty()) {
        place += std::format(" of rule {}", ruleName);
    }
    if (text.contains('\n')) {
        place += std::format(", line {}", position.line);
    }
    return place + std::format(", column {}", position.column);
}

std::string Diagnostics::describeOne(const Diagnostic& diagnostic) const
{
    const std::string place = placeOf(diagnostic);
    std::string description = std::format("{}{}: {}{}{}\n", writtenBeforeAMessage(callPlace), severity == Severity::Refusal ? "error" : "warning", place, place.empty() ? "" : ": ", diagnostic.message);
    if (!place.empty()) {
        description += underlinedExcerpt(textOf(diagnostic), diagnostic.span.begin, diagnostic.span.end);
    }
    return description;
}

std::string Diagnostics::describe() const
{
    std::string description;
    for (const Diagnostic& diagnostic : entries) {
        description += describeOne(diagnostic);
    }
    return description;
}

}
