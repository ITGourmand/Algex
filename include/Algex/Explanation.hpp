#pragma once

#include "Algex/Match.hpp"

#include <optional>
#include <string>
#include <vector>

namespace Algex {

struct CompiledPattern;
struct FailureReport;

struct ExplanationDetail {
    std::string reason;
    std::vector<std::string> variableLines;
};

class Explanation {
public:
    static Explanation ofSuccess(std::string_view subject, Match match);
    static Explanation ofFailure(std::string_view subject, const CompiledPattern& pattern, const FailureReport& report);

    [[nodiscard]] bool matched() const { return match.has_value(); }
    [[nodiscard]] const std::optional<Match>& matchFound() const { return match; }
    [[nodiscard]] std::size_t blockedPosition() const { return blockedAt; }
    [[nodiscard]] const std::vector<ExplanationDetail>& details() const { return reasons; }
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toText() const;

private:
    std::string subject;
    std::optional<Match> match;
    std::size_t blockedAt = 0;
    std::vector<ExplanationDetail> reasons;
};

}
