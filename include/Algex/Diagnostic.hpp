#pragma once

#include "Algex/RuleSource.hpp"
#include "Algex/SourceSpan.hpp"

#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <source_location>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

// Why a pattern is refused, or what looks like a mistake in it, and where.
struct Diagnostic {
    SourceSpan span;
    std::string message;
};

// Both start at 1; the column counts characters, not bytes.
struct LineAndColumn {
    std::size_t line = 1;
    std::size_t column = 1;

    bool operator==(const LineAndColumn&) const = default;
};

[[nodiscard]] LineAndColumn lineAndColumnOf(std::string_view text, std::size_t byteOffset);

// The text as a message may quote it, whatever bytes it holds. A control character or an invisible one is written as
// an expression writes it, \n or \u{A0}; a byte that is not well-formed UTF-8 becomes U+FFFD; and "…" stands for what
// goes beyond so many characters.
[[nodiscard]] std::string quotedInAMessage(std::string_view text, std::size_t mostCharacters = 60);

// One choice or several, as a sentence names them: "a", "a or b", "a, b or c".
[[nodiscard]] std::string choiceInAMessage(const std::vector<std::string>& choices);

// The line of the text that holds these bytes, then a line that underlines them, as Diagnostics shows them below.
[[nodiscard]] std::string underlinedExcerpt(std::string_view text, std::size_t begin, std::size_t end);

enum class Severity : unsigned char {
    Refusal,
    Warning,
};

// Where a program asked for a compilation, for the messages, which leave out what is not known. In C++ it is a
// std::source_location; the bindings give the place in a program of their own language.
struct PlaceInAProgram {
    PlaceInAProgram() = default;
    PlaceInAProgram(std::source_location place)
        : file(place.file_name())
        , line(place.line())
        , column(place.column())
    {
    }

    std::string file;
    std::uint32_t line = 0;
    std::uint32_t column = 0;
};

// A compilation keeps this many refusals at most, and this many warnings: the first ones in reading order, then one
// diagnostic that says how many there were. What a damaged text gets back stays small beside the text itself.
inline constexpr std::size_t maximumDiagnosticsKept = 100;

// The refusals of one compilation, or its warnings, with what it takes to show them: the rules they are about and
// the place of the program where the compilation was asked.
class Diagnostics {
public:
    Diagnostics(Severity severityOfEach, std::vector<Diagnostic> diagnostics, std::shared_ptr<const std::vector<RuleSource>> compiledRules,
        PlaceInAProgram placeOfTheCall);

    [[nodiscard]] bool empty() const { return entries.empty(); }
    [[nodiscard]] std::size_t size() const { return entries.size(); }
    [[nodiscard]] std::vector<Diagnostic>::const_iterator begin() const { return entries.begin(); }
    [[nodiscard]] std::vector<Diagnostic>::const_iterator end() const { return entries.end(); }
    [[nodiscard]] const Diagnostic& operator[](std::size_t index) const { return entries[index]; }

    // Where a diagnostic is, in words: "expression of rule Lines, column 9". Empty when it is about a rule as a whole.
    [[nodiscard]] std::string placeOf(const Diagnostic& diagnostic) const;

    // The text that a diagnostic is about, in which its span counts bytes: the name, the expression or the condition of
    // a rule.
    [[nodiscard]] std::string_view textOf(const Diagnostic& diagnostic) const;

    // One diagnostic after the other, each in the format of a C++ compiler, followed by the line it is about:
    //   src/main.cpp:12:49: error: expression of rule Lines, column 1: rule Lnie is not defined
    //       <Lnie>*
    //       ^^^^^^
    // A line of more than 120 characters is cut around the place, with "…" at each cut. What is shown can always be
    // printed: a control character of the line or an invisible one is shown as a space, and a byte that is not UTF-8
    // as U+FFFD.
    [[nodiscard]] std::string describe() const;

private:
    [[nodiscard]] std::string describeOne(const Diagnostic& diagnostic) const;

    Severity severity = Severity::Refusal;
    std::vector<Diagnostic> entries;
    std::shared_ptr<const std::vector<RuleSource>> rules;
    PlaceInAProgram callPlace;
};

}

template <>
struct std::formatter<Algex::Diagnostics> : std::formatter<std::string> {
    template <typename FormatContext>
    auto format(const Algex::Diagnostics& diagnostics, FormatContext& context) const
    {
        return std::formatter<std::string>::format(diagnostics.describe(), context);
    }
};
