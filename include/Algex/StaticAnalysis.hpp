#pragma once

#include "Algex/Base.hpp"
#include "Algex/CompileError.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace Algex {

struct CompiledPattern;

enum class DiagnosticSeverity : unsigned char {
    Warning,
    Note,
};

struct Diagnostic {
    DiagnosticSeverity severity = DiagnosticSeverity::Warning;
    ErrorSource source = ErrorSource::Pattern;
    std::size_t position = 0;
    std::string message;

    [[nodiscard]] std::string describe(std::string_view patternText, std::string_view conditionText) const;
};

struct LinearConstraint {
    std::vector<Integer> coefficients;
    Integer constant = 0;
    bool isEquality = false;
};

enum class Feasibility : unsigned char {
    Feasible,
    Infeasible,
    Unknown,
};

[[nodiscard]] Feasibility checkIntegerFeasibility(std::vector<LinearConstraint> system);

[[nodiscard]] std::vector<Diagnostic> analyzeConstraints(const CompiledPattern& pattern);

}
