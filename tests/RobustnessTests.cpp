#include "Algex/Algex.hpp"
#include "tools/TestFramework.hpp"

#include <algorithm>
#include <array>
#include <random>

using namespace Algex;
using TestFramework::expectTrue;

namespace {

class RandomSource {
public:
    explicit RandomSource(std::uint64_t seed)
        : engine(seed)
    {
    }

    std::size_t below(std::size_t bound) { return static_cast<std::size_t>(engine() % bound); }

private:
    std::mt19937_64 engine;
};

constexpr std::array<std::string_view, 86> syntaxFragments{
    "a", "b", "c", "(", ")", "(?:", "(?=", "(?!", "(?<=", "(?<!", "(?>", "(?<g>", "\\k<g>", "\\1", "\\2", "|", "*", "+", "?", "*?", "+?", "{",
    "}", ",", "{2}", "{n}", "{m}", "{n,m}", "{2*n}", "{n+1}", "{,n}", "{n,}", "[", "]", "[a-c]", "[^a]", "^", "$", "\\b", "\\B", ".", "\\d",
    "\\w", "\\s", "\\", "\\x4", "\\x41", "(?i)", "(?x)", "(?{", "n", "m", " == ", "+", "*", "/", "%", "^", "(", ")", "isPrime(", "min(", "1",
    "0", "-", ">", "<=", "and", "or", "!", "})", "#", "\n", "\xff", "(?<n>", "(?<w>", "(?<n:int>", "(?<w:str>", "(?<x:hex>", "\\k{", "\\k{w}",
    "\\k{n}", "w", "\"a\"", "reverse(", "len(",
};

std::string randomSubject(RandomSource& random, std::size_t maximumLength)
{
    std::string subject;
    const std::size_t length = random.below(maximumLength + 1);
    for (std::size_t index = 0; index < length; ++index) {
        subject += "abc 1\n"[random.below(6)];
    }
    return subject;
}

std::string randomCount(RandomSource& random)
{
    constexpr std::array<std::string_view, 15> counts{"{n}", "{m}", "{p}", "{2}", "{n+1}", "{2*n}", "{n,m}", "{,n}", "{1,}", "*", "+", "?", "{n}?", "{m}+", "*?"};
    return std::string(counts[random.below(counts.size())]);
}

std::string randomAlgebraicNode(RandomSource& random, int depth)
{
    constexpr std::array<std::string_view, 5> conditions{"(?{ n >= 1 })", "(?{ n == m })", "(?{ p == n + m })", "(?{ (n + m) % 2 == 0 })", "(?{ isPrime(n) })"};
    constexpr std::array<std::string_view, 6> captures{"(?<w>[ab]+)", "(?<n>1{1,2})", "\\k{w}", "\\k{reverse(w)}", "\\k{n + 1}", "(?{ len(w) <= n })"};
    switch (random.below(depth > 0 ? 8 : 3)) {
    case 0:
        return std::string(1, "ab"[random.below(2)]) + randomCount(random);
    case 1:
        return "[ab]" + randomCount(random);
    case 2:
        return "c";
    case 3:
        return "(" + randomAlgebraicNode(random, depth - 1) + randomAlgebraicNode(random, depth - 1) + ")" + randomCount(random);
    case 4:
        return "(?:" + randomAlgebraicNode(random, depth - 1) + "|" + randomAlgebraicNode(random, depth - 1) + ")";
    case 5:
        return std::string(conditions[random.below(conditions.size())]);
    case 6:
        return std::string(captures[random.below(captures.size())]);
    default:
        return randomAlgebraicNode(random, depth - 1) + randomAlgebraicNode(random, depth - 1);
    }
}

}

ALGEX_TEST(Robustness, RandomSyntaxNeverCrashes)
{
    RandomSource random(7);
    const MatchLimits limits{.maximumBacktracks = 100'000};
    std::size_t compiled = 0;
    for (int attempt = 0; attempt < 6000; ++attempt) {
        std::string patternText;
        const std::size_t fragmentCount = 1 + random.below(12);
        for (std::size_t fragment = 0; fragment < fragmentCount; ++fragment) {
            patternText += syntaxFragments[random.below(syntaxFragments.size())];
        }
        const PatternOptions options{.caseInsensitive = random.below(5) == 0, .multiline = random.below(5) == 0, .extendedSyntax = random.below(7) == 0};
        const auto pattern = Pattern::compile(patternText, {}, options);
        if (!pattern) {
            static_cast<void>(pattern.error().describe(patternText, {}));
            continue;
        }
        ++compiled;
        for (int subjectIndex = 0; subjectIndex < 3; ++subjectIndex) {
            const std::string subject = randomSubject(random, 10);
            try {
                static_cast<void>(pattern->findAll(subject, limits));
                static_cast<void>(pattern->explain(subject, limits).toText());
            } catch (const MatchBudgetExceeded&) {
            }
        }
    }
    expectTrue(compiled > 300, std::format("enough random patterns compile ({})", compiled));
}

ALGEX_TEST(Robustness, ExplanationAgreesWithMatching)
{
    RandomSource random(11);
    const MatchLimits limits{.maximumBacktracks = 200'000};
    std::size_t checked = 0;
    for (int attempt = 0; attempt < 3000; ++attempt) {
        const std::string patternText = randomAlgebraicNode(random, 3);
        const auto pattern = Pattern::compile(patternText);
        if (!pattern) {
            continue;
        }
        for (int subjectIndex = 0; subjectIndex < 6; ++subjectIndex) {
            const std::string subject = randomSubject(random, 9);
            try {
                const bool matchesWhole = pattern->matchesWhole(subject, limits);
                const bool explainedAsMatching = pattern->explain(subject, limits).matched();
                ++checked;
                if (matchesWhole != explainedAsMatching || (matchesWhole && !pattern->findFirst(subject, 0, limits))) {
                    TestFramework::reportFailure(std::format("/{}/ on {}: matchesWhole {}, explain {}", patternText, quoteForDisplay(subject), matchesWhole, explainedAsMatching),
                        std::source_location::current());
                }
            } catch (const MatchBudgetExceeded&) {
            }
        }
        if (attempt % 25 == 0) {
            for (const std::string& example : pattern->generateExamples({.count = 3, .maximumLength = 9, .maximumSteps = 50'000})) {
                expectTrue(pattern->matchesWhole(example), std::format("example {} of /{}/ must match", quoteForDisplay(example), patternText));
            }
        }
    }
    expectTrue(checked > 10'000, std::format("enough checks ({})", checked));
}

namespace {

std::string randomStackNode(RandomSource& random, int depth)
{
    constexpr std::array<std::string_view, 6> leaves{"(?<-s>[ab])", "(?<-s>)", "(?{ s == \"a\" })", "(?{ count(s) <= 2 })", "c", "[ab]"};
    constexpr std::array<std::string_view, 5> counts{"*", "?", "{0,2}", "+?", "{2}"};
    switch (random.below(depth > 0 ? 5 : 1)) {
    case 0:
        return std::string(leaves[random.below(leaves.size())]);
    case 1:
        return "(?:" + randomStackNode(random, depth - 1) + "|" + randomStackNode(random, depth - 1) + ")";
    case 2:
        return "(?:" + randomStackNode(random, depth - 1) + ")" + std::string(counts[random.below(counts.size())]);
    case 3:
        return "(?<-s>" + randomStackNode(random, depth - 1) + ")";
    default:
        return randomStackNode(random, depth - 1) + randomStackNode(random, depth - 1);
    }
}

}

ALGEX_TEST(Robustness, StackPatternsAgreeEverywhere)
{
    RandomSource random(13);
    const MatchLimits limits{.maximumBacktracks = 200'000};
    std::size_t checked = 0;
    for (int attempt = 0; attempt < 1500; ++attempt) {
        const std::string patternText = "(?:(?<s[]>[ab])|" + randomStackNode(random, 3) + ")*" + randomStackNode(random, 3);
        const std::string_view condition = random.below(2) == 0 ? std::string_view("count(s) == 0") : std::string_view();
        const auto pattern = Pattern::compile(patternText, condition);
        if (!pattern) {
            TestFramework::reportFailure(std::format("/{}/ does not compile: {}", patternText, pattern.error().message()), std::source_location::current());
            continue;
        }
        for (int subjectIndex = 0; subjectIndex < 6; ++subjectIndex) {
            const std::string subject = randomSubject(random, 8);
            try {
                const bool matchesWhole = pattern->matchesWhole(subject, limits);
                ++checked;
                if (matchesWhole != pattern->explain(subject, limits).matched()) {
                    TestFramework::reportFailure(std::format("/{}/ where `{}` on {}: explain disagrees", patternText, condition, quoteForDisplay(subject)), std::source_location::current());
                }
            } catch (const MatchBudgetExceeded&) {
            }
        }
        if (attempt % 10 == 0) {
            for (const std::string& example : pattern->generateExamples({.count = 3, .maximumLength = 8, .maximumSteps = 50'000})) {
                expectTrue(pattern->matchesWhole(example), std::format("example {} of /{}/ where `{}` must match", quoteForDisplay(example), patternText, condition));
            }
        }
    }
    expectTrue(checked > 5'000, std::format("enough checks ({})", checked));
}
