#include "Algex/BacktrackingMachine.hpp"
#include "Algex/CompiledPattern.hpp"
#include "tools/TestFramework.hpp"

#include <cstdlib>
#include <format>
#include <random>
#include <string>
#include <vector>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

class RandomPatterns {
public:
    explicit RandomPatterns(std::uint64_t seed)
        : engine(seed)
    {
    }

    std::string pattern()
    {
        groupCount = 0;
        return alternation(0);
    }

    std::string text(std::size_t length)
    {
        static const std::vector<std::string> pieces{"a", "b", "a", "b", "@", ".", "é", " ", " ", "x", "\n", "Z", "😀", "ab", "a@b.c", "éé"};
        std::string generated;
        while (generated.size() < length) {
            generated += pieces[below(pieces.size())];
        }
        return generated;
    }

    std::size_t below(std::size_t bound) { return std::uniform_int_distribution<std::size_t>(0, bound - 1)(engine); }

private:
    std::string alternation(int depth)
    {
        std::string result = sequence(depth);
        while (depth < 2 && below(5) == 0) {
            result += "|" + sequence(depth);
        }
        return result;
    }

    std::string sequence(int depth)
    {
        std::string result;
        const std::size_t length = 1 + below(4);
        for (std::size_t element = 0; element < length; ++element) {
            result += quantified(depth);
        }
        return result;
    }

    std::string quantified(int depth)
    {
        std::string atomText = atom(depth);
        if (atomText.starts_with("(?=") || atomText.starts_with("(?!") || atomText.starts_with("(?<") || atomText == "\\b" || atomText == "^" || atomText == "$") {
            return atomText;
        }
        static const std::vector<std::string> quantifiers{"", "", "", "*", "+", "?", "{1,3}", "{2}", "*?", "+?", "++", "{0,2}?"};
        return atomText + quantifiers[below(quantifiers.size())];
    }

    std::string atom(int depth)
    {
        static const std::vector<std::string> leaves{"a", "b", "@", "\\.", "é", " ", "x", "\\w", "\\W", "\\s", "\\S", "\\d", "[^ ]", "[a-zé]", ".", "\\p{L}", "[ab@]", "\\b", "^", "$", "ab", "a@"};
        const std::size_t choice = below(depth < 2 ? 12 : 6);
        if (choice == 0 && depth < 2) {
            ++groupCount;
            return "(" + alternation(depth + 1) + ")";
        }
        if (choice == 1 && depth < 2) {
            return "(?:" + alternation(depth + 1) + ")";
        }
        if (choice == 2 && depth < 2) {
            return (below(2) == 0 ? "(?=" : "(?!") + sequence(depth + 1) + ")";
        }
        if (choice == 3 && depth < 2) {
            static const std::vector<std::string> lookBehinds{"(?<=a)", "(?<!b)", "(?<=é|ab)", "(?<=\\s)", "(?<!\\w)", "(?<=.)"};
            return lookBehinds[below(lookBehinds.size())];
        }
        if (choice == 4 && groupCount > 0) {
            return "\\1";
        }
        return leaves[below(leaves.size())];
    }

    std::mt19937_64 engine;
    int groupCount = 0;
};

struct FoundMatch {
    std::vector<std::size_t> captures;

    bool operator==(const FoundMatch&) const = default;
};

std::vector<FoundMatch> enumerate(BacktrackingMachine& machine, std::string_view text)
{
    std::vector<FoundMatch> found;
    std::size_t from = 0;
    while (from <= text.size() && machine.searchFrom(text, from, true, found.empty() ? SearchContinuation::StartsEnumeration : SearchContinuation::ContinuesEnumeration)) {
        found.push_back(FoundMatch{machine.captureSlots()});
        from = machine.matchEnd() == machine.matchStart() ? machine.matchEnd() + 1 : machine.matchEnd();
    }
    return found;
}

std::vector<FoundMatch> searchEach(BacktrackingMachine& machine, std::string_view text, const std::vector<std::size_t>& starts)
{
    std::vector<FoundMatch> found;
    for (const std::size_t from : starts) {
        found.push_back(machine.searchFrom(text, from) ? FoundMatch{machine.captureSlots()} : FoundMatch{});
        found.push_back(machine.searchFrom(text, from, false) ? FoundMatch{{1}} : FoundMatch{});
    }
    return found;
}

}

ALGEX_TEST(Strategy, AutomataAndLiteralsFindWhatAttemptsFind)
{
    const char* extraRounds = std::getenv("ALGEX_STRATEGY_ROUNDS");
    const int rounds = extraRounds != nullptr ? std::atoi(extraRounds) : 400;
    const char* seed = std::getenv("ALGEX_STRATEGY_SEED");
    RandomPatterns random(seed != nullptr ? std::strtoull(seed, nullptr, 10) : 20261204);
    std::size_t compared = 0;
    for (int round = 0; round < rounds; ++round) {
        const std::string source = random.pattern();
        const PatternOptions options{.caseInsensitive = random.below(6) == 0, .multiline = random.below(4) == 0, .unicode = random.below(5) != 0};
        auto compiled = compilePattern(source, {}, options);
        if (!compiled) {
            continue;
        }
        const std::string text = random.text(300 + random.below(1700));
        std::vector<std::size_t> starts{0, text.size() / 3, text.size() / 2, text.size()};
        BacktrackingMachine automata;
        BacktrackingMachine attempts;
        automata.load(*compiled, MatchLimits{.maximumBacktracks = 3'000'000});
        attempts.load(*compiled, MatchLimits{.maximumBacktracks = 3'000'000});
        attempts.useAttemptsOnly(true);
        try {
            const auto expected = enumerate(attempts, text);
            const auto expectedEach = searchEach(attempts, text, starts);
            expectTrue(enumerate(automata, text) == expected, std::format("findAll of /{}/ ({} matches)", source, expected.size()));
            expectTrue(searchEach(automata, text, starts) == expectedEach, std::format("searches of /{}/", source));
            ++compared;
        } catch (const MatchBudgetExceeded&) {
        } catch (const std::exception& error) {
            TestFramework::reportFailure(std::format("/{}/ on a text of {} bytes: {}", source, text.size(), error.what()), std::source_location::current());
        }
    }
    expectTrue(compared > static_cast<std::size_t>(rounds) * 3 / 4, std::format("{} patterns compared", compared));
}

ALGEX_TEST(Strategy, InnerLiteralSearchesFindWhatAttemptsFind)
{
    RandomPatterns random(7);
    const std::vector<std::string> prefixes{"\\w+", "[a-zé]+", "[^ @]+?", "\\p{L}{1,3}", "(?:a|b)+", "(b*)a", "\\b\\w", "x?", "(?<=a)b+", "(\\w)\\w*"};
    const std::vector<std::string> literals{"@", "@b", "Z", "😀", "\\.c"};
    const std::vector<std::string> suffixes{"", "\\w+", "[a-z]{2}", "\\1", "(?=\\s)", "\\b", ".*?Z"};
    std::size_t withInnerLiteral = 0;
    for (const std::string& prefix : prefixes) {
        for (const std::string& literal : literals) {
            for (const std::string& suffix : suffixes) {
                const std::string source = prefix + literal + suffix;
                auto compiled = compilePattern(source, {}, PatternOptions{.caseInsensitive = random.below(4) == 0});
                if (!compiled) {
                    continue;
                }
                withInnerLiteral += (*compiled)->analysis.innerLiteral.has_value() ? 1 : 0;
                const std::string text = random.text(2000);
                BacktrackingMachine automata;
                BacktrackingMachine attempts;
                automata.load(*compiled, {});
                attempts.load(*compiled, {});
                attempts.useAttemptsOnly(true);
                const std::vector<std::size_t> starts{0, 700, 1999};
                expectTrue(enumerate(automata, text) == enumerate(attempts, text), std::format("findAll of /{}/", source));
                expectTrue(searchEach(automata, text, starts) == searchEach(attempts, text, starts), std::format("searches of /{}/", source));
            }
        }
    }
    expectTrue(withInnerLiteral > 150, std::format("{} patterns searched around their inner literal", withInnerLiteral));
}

ALGEX_TEST(Strategy, InnerLiteralsAndRareLiteralsAreChosen)
{
    const auto analysisOf = [](std::string_view source) { return (*compilePattern(source, {}, {}))->analysis; };
    const PatternAnalysis email = analysisOf(R"(\w+@\w+\.com)");
    expectTrue(email.innerLiteral && email.innerLiteral->literal.text() == "@", "the inner literal of an address is @");
    expectEqual(email.requiredLiteral.text(), std::string("@"), "@ is rarer than .com");
    expectTrue(!analysisOf(R"(\S+@x)").innerLiteral, "the prefix can contain @: no inner literal");
    expectTrue(analysisOf("(?i)[a-z]+HELLO").requiredLiteral.ignoresCase(), "case-insensitive literals are required too");
    const auto compiled = compilePattern(R"(\w+@\w+\.com)", {}, {});
    std::string text(5000, 'w');
    text += " joe@example.com";
    BacktrackingMachine machine;
    machine.load(*compiled, {});
    expectTrue(machine.searchFrom(text, 0) && machine.matchStart() == 5001, "found after a long word without @");
}
