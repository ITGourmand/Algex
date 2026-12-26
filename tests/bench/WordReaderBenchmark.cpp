#include "Algex/Algex.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <expected>
#include <limits>
#include <print>
#include <string>
#include <string_view>

namespace {

using Compilation = std::expected<Algex::Pattern, Algex::Diagnostics>;

std::string upTo(std::size_t length, std::string_view piece)
{
    std::string text;
    text.reserve(length + piece.size());
    while (text.size() < length) {
        text += piece;
    }
    return text;
}

// A pattern, and one of its words of about the length that is asked.
struct Measurement {
    std::string_view title;
    Compilation pattern;
    std::string (*wordOfLength)(std::size_t length);
};

Compilation programTokens()
{
    const Algex::Rule space("Space", R"(\s+)");
    const Algex::Rule word("Word", R"([A-Za-z_]\w*)");
    const Algex::Rule number("Number", R"(\d+(\.\d+)?)");
    const Algex::Rule text("Text", R"("([^"\\\n]|\\[^\n])*")");
    const Algex::Rule comment("Comment", R"(//[^\n]*)");
    const Algex::Rule sign("Sign", R"([-+*/%=<>!&|(){};,.\[\]:?]+)");
    return Algex::Pattern::compile(Algex::Rules("Source", "(<Space>|<Word>|<Number>|<Text>|<Comment>|<Sign>)*", space, word, number, text, comment, sign));
}

Compilation json()
{
    const Algex::Rule space("Space", R"([ \t\r\n]*)");
    const Algex::Rule text("Text", R"("([^"\\]|\\.)*")");
    const Algex::Rule number("Number", R"(-?\d+(\.\d+)?([eE][-+]?\d+)?)");
    Algex::Rules value("Value", "<Space>(<Text>|<Number>|<List>|<Object>|true|false|null)<Space>", space, text, number);
    const Algex::Rules list("List", R"(\[(<Value>(,<Value>)*|<Space>)\])", value, space);
    const Algex::Rules member("Member", "<Space><Text><Space>:<Value>", space, text, value);
    const Algex::Rules object("Object", R"(\{(<Member>(,<Member>)*|<Space>)\})", member, space);
    value.add(list, object);
    return Algex::Pattern::compile(value);
}

Compilation report()
{
    const Algex::Rule word("Word", R"(\w+)");
    const Algex::Rule comment("Comment", R"(#[^\n]*\n)");
    const Algex::Rule bar("Bar", R"(\[={n}-{m}\])", "n + m == 10");
    const Algex::Rules line("Line", R"(<Word>: <Bar>\n)", word, bar);
    return Algex::Pattern::compile(Algex::Rules("Report", "(<Line>|<Comment>)*", line, comment));
}

// Each list is a rule that ends with itself, as a grammar writes it.
Compilation listsOfLists()
{
    const Algex::Rule letter("Letter", "[a-z]");
    const Algex::Rules word("Word", "<Letter><Word>|<Letter>", letter);
    const Algex::Rules line("Line", R"(<Word> <Line>|<Word>\n)", word);
    return Algex::Pattern::compile(Algex::Rules("Text", "<Line><Text>|<Line>", line));
}

Compilation balancedParentheses()
{
    return Algex::Pattern::compile(Algex::Rule("S", R"(\(<S>\)<S>|())"));
}

// How long a question takes at best, when it is asked so many times in a row. The answer that is expected is yes.
template <typename Question>
double fewestMicroseconds(int rounds, int questionsInARow, const Question& ask)
{
    double fewest = std::numeric_limits<double>::max();
    for (int round = 0; round < rounds; ++round) {
        bool isAlwaysAccepted = true;
        const auto start = std::chrono::steady_clock::now();
        for (int question = 0; question < questionsInARow; ++question) {
            isAlwaysAccepted = ask() && isAlwaysAccepted;
        }
        const std::chrono::duration<double, std::micro> elapsed = std::chrono::steady_clock::now() - start;
        fewest = std::min(fewest, elapsed.count() / questionsInARow);
        if (!isAlwaysAccepted) {
            std::println("REFUSED, AGAINST WHAT IS EXPECTED");
        }
    }
    return fewest;
}

void measure(const Measurement& measurement)
{
    if (!measurement.pattern) {
        std::print("{}", measurement.pattern.error());
        return;
    }
    const Algex::Pattern& pattern = *measurement.pattern;
    const std::string shortWord = measurement.wordOfLength(100);
    const std::string longWord = measurement.wordOfLength(10'000'000);
    const double shortWordRead = fewestMicroseconds(20, 1000, [&] { return pattern.accepts(shortWord); });
    const double longWordRead = fewestMicroseconds(3, 1, [&] { return pattern.accepts(longWord); });
    const double shortWordExplained = fewestMicroseconds(10, 1, [&] { return pattern.explain(shortWord).starts_with("accepted"); });
    std::println("{:<40} {:>8.2f} µs {:>10.0f} ms {:>12.1f} µs", measurement.title, shortWordRead, longWordRead / 1000, shortWordExplained);
}

}

int main()
{
    const Measurement measurements[] = {
        {"lines of text", Algex::Pattern::compile(R"([^\n]*(\n[^\n]*)*)"), [](std::size_t length) { return upTo(length, "a line of an ordinary text file, with words\n"); }},
        {"the tokens of a program", programTokens(), [](std::size_t length) { return upTo(length, "int main() { // begin\n    const double x_1 = 3.14 * f(\"a \\\"text\\\"\", 42);\n}\n"); }},
        {"JSON", json(), [](std::size_t length) { return "[" + upTo(length, R"({"name": "some words", "values": [1, -22, 3.5e10], "next": {"a": null, "b": [true, false]}}, )") + "0]"; }},
        {"the report of the README", report(), [](std::size_t length) { return upTo(length, "# build status\ncpu: [=======---]\ndisk: [==--------]\n"); }},
        {"text, lines, words, letters: four rules", listsOfLists(), [](std::size_t length) { return upTo(length, "a line of an ordinary text\n"); }},
        {"S = <S><S><S>|a", Algex::Pattern::compile(Algex::Rule("S", "<S><S><S>|a")), [](std::size_t length) { return std::string(length / 2 * 2 + 1, 'a'); }},
        {"sums and products, with one rule", Algex::Pattern::compile(Algex::Rule("E", R"(<E>[-+*/]<E>|\(<E>\)|\d+)")), [](std::size_t length) { return upTo(length, "1+23*(4-5)/") + "6"; }},
        {"parentheses, side by side", balancedParentheses(), [](std::size_t length) { return upTo(length, "(()())((()))"); }},
        {"parentheses, one inside the other", balancedParentheses(), [](std::size_t length) { return std::string(length / 2, '(') + std::string(length / 2, ')'); }},
        {"a{n}b{n}c{n}", Algex::Pattern::compile("a{n}b{n}c{n}"), [](std::size_t length) { return std::string(length / 3, 'a') + std::string(length / 3, 'b') + std::string(length / 3, 'c'); }},
        {"a{n}b{m}a{p} where p == n + m", Algex::Pattern::compile("a{n}b{m}a{p}", "p == n + m"),
            [](std::size_t length) { return std::string(length / 4, 'a') + std::string(length / 4, 'b') + std::string(length / 4 * 2, 'a'); }},
        {"a{n}a{m}a{p}a{q} where n + m == p + q", Algex::Pattern::compile("a{n}a{m}a{p}a{q}", "n + m == p + q"), [](std::size_t length) { return std::string(length, 'a'); }},
    };

    std::println("{:<40} {:>11} {:>13} {:>15}", "", "100 letters", "10 million", "100, explained");
    for (const Measurement& measurement : measurements) {
        measure(measurement);
    }
}
