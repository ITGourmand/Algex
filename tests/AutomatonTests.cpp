#include "Algex/Algex.hpp"
#include "Algex/CompiledPattern.hpp"
#include "Algex/LazyDfa.hpp"
#include "tools/TestFramework.hpp"

#include <algorithm>

using namespace Algex;
using TestFramework::expectEqual;
using TestFramework::expectTrue;

namespace {

std::shared_ptr<const CompiledPattern> compiledPattern(std::string_view pattern, std::string_view condition = {})
{
    auto compiled = compilePattern(pattern, condition, PatternOptions{});
    expectTrue(compiled.has_value(), std::format("/{}/ compiles", pattern));
    return compiled ? *compiled : nullptr;
}

std::vector<std::size_t> markedStarts(const CompiledPattern& pattern, std::string_view text)
{
    LazyDfa reverse(*pattern.reverseNfa(), LazyDfa::Mode::Unanchored);
    std::vector<std::uint64_t> bits;
    expectTrue(reverse.markMatchStarts(text, 0, text.size(), bits), "the reverse automaton does not give up");
    std::vector<std::size_t> starts;
    for (std::size_t position = 0; position <= text.size(); ++position) {
        if ((bits[position / 64] >> (position % 64)) & 1) {
            starts.push_back(position);
        }
    }
    return starts;
}

}

ALGEX_TEST(Automaton, ExactAutomataDecideWholeMatchesAndSearches)
{
    const auto pattern = compiledPattern("(?:ab|a)*c");
    const Nfa* forward = pattern->forwardNfa();
    expectTrue(forward != nullptr && forward->exactForWholeMatch && forward->exactForSearch, "a pure regex has an exact automaton");
    LazyDfa anchored(*forward, LazyDfa::Mode::Anchored);
    expectTrue(anchored.matchesWhole("ababac") == DfaVerdict::Accepted, "ababac");
    expectTrue(anchored.matchesWhole("c") == DfaVerdict::Accepted, "c");
    expectTrue(anchored.matchesWhole("abab") == DfaVerdict::Rejected, "abab lacks the final c");
    expectTrue(anchored.matchesWhole("abbc") == DfaVerdict::Rejected, "abbc");
    LazyDfa unanchored(*forward, LazyDfa::Mode::Unanchored);
    std::size_t end = 0;
    expectTrue(unanchored.findEarliestMatchEnd("xxabcxx", 0, end) == DfaVerdict::Accepted && end == 5, "a match inside the text ends after its c");
    expectTrue(unanchored.findEarliestMatchEnd("xxabxx", 0, end) == DfaVerdict::Rejected, "no c, no match");
    expectTrue(unanchored.findEarliestMatchEnd("c....", 1, end) == DfaVerdict::Rejected, "matches before `from` are ignored");
    expectTrue(unanchored.findEarliestMatchEnd("xxcxxabc", 3, end) == DfaVerdict::Accepted && end == 8, "the earliest end after `from`");
    const std::vector<std::size_t> starts = markedStarts(*pattern, "xabcac");
    expectTrue(starts == std::vector<std::size_t>({1, 3, 4, 5}), "the positions followed by (ab|a)*c start a match, the b at 2 does not");
}

ALGEX_TEST(Automaton, AnchorsAtTheEndsStayExactForWholeMatches)
{
    const auto anchored = compiledPattern("^a+b$");
    expectTrue(anchored->forwardNfa()->exactForWholeMatch, "^ and $ around the pattern do not change whole matches");
    expectTrue(!anchored->forwardNfa()->exactForSearch, "but they restrict searches");
    expectTrue(!compiledPattern("a\\bb")->forwardNfa()->exactForWholeMatch, "a word boundary inside is relaxed");
}

ALGEX_TEST(Automaton, AlgebraicPatternsGetARelaxedSkeleton)
{
    const auto algebraic = compiledPattern("a{n}b{m}a{p}", "p == n + m");
    const Nfa* forward = algebraic->forwardNfa();
    expectTrue(forward != nullptr && !forward->exactForWholeMatch, "counts become a*, conditions disappear: a superset");
    LazyDfa skeleton(*forward, LazyDfa::Mode::Anchored);
    expectTrue(skeleton.matchesWhole("aabba") == DfaVerdict::Accepted, "the skeleton accepts a wrong count");
    expectTrue(skeleton.matchesWhole("aabbac") == DfaVerdict::Rejected, "but rejects what no count can produce");
    expectTrue(!Pattern::compile("a{n}b{m}a{p}", "p == n + m")->matchesWhole("aabba"), "the engine still checks the condition");
    const auto references = compiledPattern(R"((?<w>[a-z]+)-\k{reverse(w)})");
    LazyDfa withReference(*references->forwardNfa(), LazyDfa::Mode::Anchored);
    expectTrue(withReference.matchesWhole("abc-anything goes") == DfaVerdict::Accepted, "\\k{} becomes any text in the skeleton");
    expectTrue(withReference.matchesWhole("ABC-x") == DfaVerdict::Rejected, "the variable-free part stays exact");
}

ALGEX_TEST(Automaton, HugeAutomataAreRefused)
{
    expectTrue(compiledPattern("a{20000}")->forwardNfa() == nullptr, "an automaton above the size limit is not built");
    expectTrue(Pattern::compile("a{20000}")->matchesWhole(std::string(20000, 'a')), "the engine still matches without it");
}

ALGEX_TEST(Automaton, SearchesSwitchToTheAutomatonWhenBacktrackingDominates)
{
    std::string lorem;
    for (int sentence = 0; sentence < 20000; ++sentence) {
        lorem += "lorem ipsum dolor sit amet ";
    }
    const auto addresses = Pattern::compile(R"(\w+@\w+\.com)");
    std::size_t found = 1;
    bool finished = true;
    try {
        found = addresses->findAll(lorem, MatchLimits{.maximumBacktracks = 20'000}).size();
    } catch (const MatchBudgetExceeded&) {
        finished = false;
    }
    expectTrue(finished, "the search leaves the backtracking engine before spending its budget");
    expectEqual(found, std::size_t{0});
    const std::string nested = std::string(200'000, 'a') + "!";
    expectTrue(!Pattern::compile("(a+)+b")->containsMatch(nested, MatchLimits{.maximumBacktracks = 1}), "nested loops go straight to the automaton");
    expectTrue(!Pattern::compile("^(?:a|aa)*$")->matchesWhole(nested, MatchLimits{.maximumBacktracks = 1}), "a loop over an alternative too: no backtracking at all");
}
