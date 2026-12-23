#include "Algex/Algex.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <print>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct Demonstration {
    std::string_view title;
    std::expected<Algex::Pattern, Algex::Diagnostics> pattern;
    std::vector<std::string_view> words;
};

// Each line of the text, the first one after the label and the others below it.
void printBelowLabel(std::string_view label, std::string_view text)
{
    while (!text.empty()) {
        const std::size_t lineLength = std::min(text.find('\n'), text.size());
        std::println("  {:<9} {}", label, text.substr(0, lineLength));
        text.remove_prefix(std::min(lineLength + 1, text.size()));
        label = "";
    }
}

void printWithItsAnswer(std::string_view word, const Algex::Pattern& pattern)
{
    const bool isAccepted = pattern.accepts(word);
    std::println("  {}  \"{}\"", isAccepted ? "accepted" : "refused ", word);
    if (!isAccepted) {
        printBelowLabel("why", pattern.explain(word));
    }
}

void printExamples(std::string_view label, const std::vector<std::string>& examples)
{
    std::print("  {:<9}", label);
    for (const std::string& example : examples) {
        std::print(" \"{}\"", example);
    }
    std::println("");
}

// Whether the pattern compiled.
bool show(const Demonstration& demonstration)
{
    constexpr std::size_t exampleCount = 5;
    constexpr std::uint64_t anySeed = 2026;
    std::println("{}", demonstration.title);
    if (!demonstration.pattern) {
        std::print("{}", demonstration.pattern.error());
        return false;
    }
    const Algex::Pattern& pattern = *demonstration.pattern;
    std::print("{}", pattern.warnings());
    printBelowLabel("rules", pattern.show());
    printBelowLabel("kernel", pattern._show());
    for (const std::string_view word : demonstration.words) {
        printWithItsAnswer(word, pattern);
    }
    printExamples("first", pattern.generate(exampleCount));
    printExamples("drawn", pattern.generate(exampleCount, anySeed));
    std::println("");
    return true;
}

}

int main()
{
    const Algex::Rule balanced("S", R"(\(<S>\)<S>|())");
    const Algex::Rule sameLength("ABC", "a{n}b{n}c{n}");
    const Algex::Rule sum("SUM", "a{n}b{m}a{p}", "p == n + m");
    const Algex::Rule line("Line", "a{n}b{n};");
    const Algex::Rules lines("Lines", "<Line>*", line);

    const Demonstration demonstrations[] = {
        {"Balanced parentheses", Algex::Pattern::compile(balanced), {"", "(())()", "(()", ")("}},
        {"As many a, b and c, in blocks", Algex::Pattern::compile(sameLength), {"", "aabbcc", "aabbc", "abcabc"}},
        {"The last block is as long as the first two together", Algex::Pattern::compile(sum), {"aabaaa", "aaaa", "aaa", "abaaa"}},
        {"Crossed dependencies", Algex::Pattern::compile("a{n}b{m}c{n}d{m}"), {"aabccd", "abbcdd", "aabcdd"}},
        {"Lines that each choose their own length", Algex::Pattern::compile(lines), {"ab;aabb;", "ab;aab;"}},
    };

    std::println("Algex {}\n", Algex::libraryVersion());
    bool everyPatternCompiled = true;
    for (const Demonstration& demonstration : demonstrations) {
        everyPatternCompiled = show(demonstration) && everyPatternCompiled;
    }
    return everyPatternCompiled ? 0 : 1;
}
