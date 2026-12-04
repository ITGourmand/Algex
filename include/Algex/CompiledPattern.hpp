#pragma once

#include "Algex/Base.hpp"
#include "Algex/ByteSet.hpp"
#include "Algex/CompileError.hpp"
#include "Algex/ConstraintCatalog.hpp"
#include "Algex/LiteralScanner.hpp"
#include "Algex/Nfa.hpp"
#include "Algex/PatternSyntax.hpp"
#include "Algex/Program.hpp"
#include "Algex/StaticAnalysis.hpp"
#include "Algex/VariableTable.hpp"

#include <expected>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

struct NodeAnnotation {
    std::optional<std::uint32_t> countIndex;
    std::optional<std::uint32_t> valueExpression;
    bool reachable = false;
    bool onMandatoryPath = false;
    std::vector<ConstraintIndex> activatedConstraints;
    std::size_t minimumLength = 0;
};

struct InnerLiteral {
    LiteralScanner literal;
    std::vector<NodeIndex> prefixElements;
    std::size_t prefixMinimumLength = 0;
};

struct PatternAnalysis {
    std::size_t minimumLength = 0;
    std::optional<std::size_t> maximumLength;
    std::optional<ByteSet> firstBytes;
    LiteralScanner requiredPrefix;
    LiteralScanner requiredLiteral;
    std::optional<InnerLiteral> innerLiteral;
    bool anchoredAtTextStart = false;
    bool hasAmbiguousLoops = false;
};

struct CompiledPattern {
    std::string patternText;
    std::string conditionText;
    PatternOptions options;
    PatternSyntax syntax;
    std::vector<NodeAnnotation> annotations;
    VariableTable variables;
    ConstraintCatalog constraints;
    Program program;
    PatternAnalysis analysis;
    std::vector<Diagnostic> diagnostics;

    [[nodiscard]] std::string_view textOf(NodeIndex node) const;
    [[nodiscard]] const Nfa* forwardNfa() const;
    [[nodiscard]] const Nfa* reverseNfa() const;
    [[nodiscard]] const Nfa* innerPrefixNfa() const;

private:
    void buildAutomata() const;

    mutable std::once_flag automataBuilt;
    mutable std::optional<Nfa> forwardAutomaton;
    mutable std::optional<Nfa> reverseAutomaton;
    mutable std::once_flag innerPrefixAutomatonBuilt;
    mutable std::optional<Nfa> innerPrefixAutomaton;
};

std::expected<std::shared_ptr<const CompiledPattern>, CompileError> compilePattern(std::string_view patternText, std::string_view conditionText, PatternOptions options);

}
