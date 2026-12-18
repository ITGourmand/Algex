#include "Algex/Algex.hpp"

#include <algorithm>
#include <cstddef>
#include <print>
#include <string>
#include <string_view>
#include <vector>

namespace {

struct Demonstration {
    std::string_view title;
    std::string_view patternSource;
    std::vector<std::string_view> words;
};

bool show(const Demonstration& demonstration)
{
    std::println("{}", demonstration.title);
    std::println("  pattern   {}", demonstration.patternSource);
    const auto pattern = Algex::Pattern::compile(demonstration.patternSource);
    if (!pattern) {
        for (const Algex::Diagnostic& diagnostic : pattern.error()) {
            std::println("{}", Algex::describeDiagnostic(diagnostic, demonstration.patternSource));
        }
        return false;
    }
    const std::string kernelDescription = pattern->describeKernel();
    std::string_view label = "kernel";
    std::string_view rulesLeftToPrint = kernelDescription;
    while (!rulesLeftToPrint.empty()) {
        const std::size_t ruleLength = std::min(rulesLeftToPrint.find('\n'), rulesLeftToPrint.size());
        std::println("  {:<9} {}", label, rulesLeftToPrint.substr(0, ruleLength));
        rulesLeftToPrint.remove_prefix(std::min(ruleLength + 1, rulesLeftToPrint.size()));
        label = "";
    }
    for (const std::string_view word : demonstration.words) {
        std::println("  {}  \"{}\"", pattern->accepts(word) ? "accepted" : "refused ", word);
    }
    std::println("");
    return true;
}

}

int main()
{
    const std::vector<Demonstration> demonstrations{
        {"Balanced parentheses", "S = '(' S ')' S | ''", {"", "(())()", "(()", ")("}},
        {"As many a, b and c, in blocks", "ABC = 'a'{n} 'b'{n} 'c'{n}", {"", "aabbcc", "aabbc", "abcabc"}},
        {"The last block is as long as the first two together", "SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m", {"aabaaa", "aaaa", "aaa", "abaaa"}},
        {"Crossed dependencies", "Crossed = 'a'{n} 'b'{m} 'c'{n} 'd'{m}", {"aabccd", "abbcdd", "aabcdd"}},
        {"Lines that each choose their own length", "Lines = Line*  Line = 'a'{n} 'b'{n} ';'", {"ab;aabb;", "ab;aab;"}},
    };
    std::println("Algex {}\n", Algex::libraryVersion());
    bool everyPatternCompiled = true;
    for (const Demonstration& demonstration : demonstrations) {
        everyPatternCompiled = show(demonstration) && everyPatternCompiled;
    }
    return everyPatternCompiled ? 0 : 1;
}
