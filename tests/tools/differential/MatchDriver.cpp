#include "Algex/Algex.hpp"

#include <iostream>
#include <optional>
#include <string>

int main()
{
    std::string line;
    std::string currentPatternText;
    std::optional<Algex::Pattern> currentPattern;
    const Algex::MatchLimits limits{.maximumBacktracks = 2'000'000};
    while (std::getline(std::cin, line)) {
        const std::size_t tab = line.find('\t');
        const std::string patternText = line.substr(0, tab);
        const std::string subject = tab == std::string::npos ? std::string() : line.substr(tab + 1);
        if (patternText != currentPatternText) {
            currentPatternText = patternText;
            auto compiled = Algex::Pattern::compile(patternText);
            currentPattern = compiled ? std::optional<Algex::Pattern>(std::move(*compiled)) : std::nullopt;
        }
        if (!currentPattern) {
            std::cout << "error\n";
            continue;
        }
        try {
            const bool matchesWhole = currentPattern->matchesWhole(subject, limits);
            const auto first = currentPattern->findFirst(subject, 0, limits);
            std::cout << matchesWhole << ' ' << (first ? static_cast<long long>(first->start()) : -1LL) << ' ' << (first ? static_cast<long long>(first->end()) : -1LL) << '\n';
        } catch (const Algex::MatchBudgetExceeded&) {
            std::cout << "budget\n";
        }
    }
}
