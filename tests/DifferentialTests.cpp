#include "Algex/Algex.hpp"
#include "tools/TestFramework.hpp"

#include <algorithm>

#include <functional>
#include <map>
#include <random>
#include <cstdlib>
#include <fstream>

using namespace Algex;
using TestFramework::expectTrue;

namespace {

class RandomSource {
public:
    explicit RandomSource(std::uint64_t seed)
        : engine(seed)
    {
    }

    int below(int bound) { return std::uniform_int_distribution<int>(0, bound - 1)(engine); }
    bool chance(int percent) { return below(100) < percent; }

    template <typename Element>
    const Element& pick(const std::vector<Element>& choices)
    {
        return choices[static_cast<std::size_t>(below(static_cast<int>(choices.size())))];
    }

private:
    std::mt19937_64 engine;
};

std::vector<std::string_view> splitTabs(std::string_view line)
{
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', start);
        fields.push_back(line.substr(start, tab == std::string_view::npos ? std::string_view::npos : tab - start));
        if (tab == std::string_view::npos) {
            return fields;
        }
        start = tab + 1;
    }
}

struct FlatBlock {
    char letter;
    std::optional<std::string> variable;
    Integer constant;
};

struct ConditionTemplate {
    std::string text;
    std::vector<std::string> variables;
    std::function<bool(const std::map<std::string, Integer>&)> holds;
};

std::vector<ConditionTemplate> conditionTemplates()
{
    return {
        {"", {}, [](const auto&) { return true; }},
        {"p == n + m", {"n", "m", "p"}, [](const auto& v) { return v.at("p") == v.at("n") + v.at("m"); }},
        {"n == m", {"n", "m"}, [](const auto& v) { return v.at("n") == v.at("m"); }},
        {"n != m", {"n", "m"}, [](const auto& v) { return v.at("n") != v.at("m"); }},
        {"n >= m", {"n", "m"}, [](const auto& v) { return v.at("n") >= v.at("m"); }},
        {"n * m == 4", {"n", "m"}, [](const auto& v) { return v.at("n") * v.at("m") == 4; }},
        {"(n + m) % 2 == 0", {"n", "m"}, [](const auto& v) { return (v.at("n") + v.at("m")) % 2 == 0; }},
        {"isPrime(n)", {"n"}, [](const auto& v) { return v.at("n") == 2 || v.at("n") == 3 || v.at("n") == 5 || v.at("n") == 7; }},
        {"p == 2*n", {"n", "p"}, [](const auto& v) { return v.at("p") == 2 * v.at("n"); }},
        {"n + m + p == 5", {"n", "m", "p"}, [](const auto& v) { return v.at("n") + v.at("m") + v.at("p") == 5; }},
        {"max(n, m) == 2", {"n", "m"}, [](const auto& v) { return std::max(v.at("n"), v.at("m")) == 2; }},
        {"2*m == n + 1", {"n", "m"}, [](const auto& v) { return 2 * v.at("m") == v.at("n") + 1; }},
    };
}

bool bruteForceMatches(const std::vector<FlatBlock>& blocks, std::size_t blockIndex, std::string_view text, std::size_t position, std::map<std::string, Integer>& variables, const ConditionTemplate& condition)
{
    if (blockIndex == blocks.size()) {
        return position == text.size() && condition.holds(variables);
    }
    const FlatBlock& block = blocks[blockIndex];
    std::size_t run = 0;
    while (position + run < text.size() && text[position + run] == block.letter) {
        ++run;
    }
    const auto consume = [&](Integer count) {
        return static_cast<std::size_t>(count) <= run && bruteForceMatches(blocks, blockIndex + 1, text, position + static_cast<std::size_t>(count), variables, condition);
    };
    if (!block.variable) {
        return consume(block.constant);
    }
    if (const auto bound = variables.find(*block.variable); bound != variables.end()) {
        return consume(bound->second);
    }
    for (std::size_t count = 0; count <= run; ++count) {
        variables[*block.variable] = static_cast<Integer>(count);
        if (consume(static_cast<Integer>(count))) {
            variables.erase(*block.variable);
            return true;
        }
    }
    variables.erase(*block.variable);
    return false;
}

}

ALGEX_TEST(Differential, ClassicRegexAgreesWithEcmaScriptCorpus)
{
    const char* externalCorpus = std::getenv("ALGEX_ECMASCRIPT_CORPUS");
    std::ifstream corpus(externalCorpus != nullptr ? externalCorpus : "tests/data/EcmaScriptCorpus.tsv");
    std::string line;
    std::size_t compared = 0;
    std::size_t disagreements = 0;
    while (std::getline(corpus, line) && disagreements < 10) {
        if (line.starts_with('#')) {
            continue;
        }
        const std::vector<std::string_view> fields = splitTabs(line);
        const auto pattern = Pattern::compile(fields[0]);
        if (!pattern) {
            TestFramework::reportFailure(std::format("/{}/ rejected: {}", fields[0], pattern.error().message()), std::source_location::current());
            ++disagreements;
            continue;
        }
        for (std::size_t field = 1; field + 1 < fields.size(); field += 2) {
            const std::string_view subject = fields[field];
            const std::optional<Match> found = pattern->findFirst(subject);
            const std::string actual = found ? std::format("{},{}", found->start(), found->end()) : "NOMATCH";
            ++compared;
            if (actual != fields[field + 1]) {
                ++disagreements;
                TestFramework::reportFailure(std::format("/{}/ on {}: ECMAScript {}, Algex {}", fields[0], quoteForDisplay(subject), fields[field + 1], actual), std::source_location::current());
            }
        }
    }
    const std::size_t expectedComparisons = externalCorpus != nullptr ? 1 : 18000;
    expectTrue(compared >= expectedComparisons, std::format("ECMAScript corpus loaded ({} comparisons)", compared));
}

ALGEX_TEST(Differential, AlgebraicPatternsAgreeWithBruteForce)
{
    RandomSource random(42);
    const std::vector<ConditionTemplate> templates = conditionTemplates();
    const std::vector<std::string> variableNames{"n", "m", "p"};
    std::size_t compared = 0;
    std::size_t disagreements = 0;
    for (int patternIndex = 0; patternIndex < 1500 && disagreements < 10; ++patternIndex) {
        std::vector<FlatBlock> blocks;
        std::string patternText;
        std::vector<std::string> usedVariables;
        const int blockCount = 1 + random.below(4);
        for (int block = 0; block < blockCount; ++block) {
            FlatBlock flat{random.chance(50) ? 'a' : 'b', std::nullopt, 0};
            if (random.chance(70)) {
                flat.variable = random.pick(variableNames);
                patternText += std::format("{}{{{}}}", flat.letter, *flat.variable);
                if (std::ranges::find(usedVariables, *flat.variable) == usedVariables.end()) {
                    usedVariables.push_back(*flat.variable);
                }
            } else {
                flat.constant = random.below(3);
                patternText += std::format("{}{{{}}}", flat.letter, flat.constant);
            }
            blocks.push_back(flat);
        }
        std::vector<const ConditionTemplate*> applicable;
        for (const ConditionTemplate& candidate : templates) {
            if (std::ranges::all_of(candidate.variables, [&](const std::string& name) { return std::ranges::find(usedVariables, name) != usedVariables.end(); })) {
                applicable.push_back(&candidate);
            }
        }
        const ConditionTemplate& condition = *applicable[static_cast<std::size_t>(random.below(static_cast<int>(applicable.size())))];
        const auto pattern = Pattern::compile(patternText, condition.text);
        if (!pattern) {
            TestFramework::reportFailure(std::format("/{}/ where `{}` rejected: {}", patternText, condition.text, pattern.error().message()), std::source_location::current());
            ++disagreements;
            continue;
        }
        for (int subjectIndex = 0; subjectIndex < 12; ++subjectIndex) {
            std::string subject;
            const int length = random.below(11);
            for (int index = 0; index < length; ++index) {
                subject += random.chance(50) ? 'a' : 'b';
            }
            std::map<std::string, Integer> variables;
            const bool expected = bruteForceMatches(blocks, 0, subject, 0, variables, condition);
            const bool actual = pattern->matchesWhole(subject);
            ++compared;
            if (expected != actual) {
                ++disagreements;
                TestFramework::reportFailure(std::format("/{}/ where `{}` on {}: brute force {}, Algex {}", patternText, condition.text, quoteForDisplay(subject), expected, actual),
                    std::source_location::current());
            }
        }
    }
    expectTrue(compared > 10000, std::format("at least 10000 comparisons ({} done)", compared));
}
