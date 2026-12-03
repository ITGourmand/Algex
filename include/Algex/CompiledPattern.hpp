#pragma once

#include "Algex/Base.hpp"
#include "Algex/ByteSet.hpp"
#include "Algex/CompileError.hpp"
#include "Algex/ConstraintCatalog.hpp"
#include "Algex/PatternSyntax.hpp"
#include "Algex/Program.hpp"
#include "Algex/VariableTable.hpp"

#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

struct NodeAnnotation {
    std::optional<std::uint32_t> countIndex;
    std::vector<ConstraintIndex> activatedConstraints;
    std::size_t minimumLength = 0;
};

struct PatternAnalysis {
    std::size_t minimumLength = 0;
    std::optional<std::size_t> maximumLength;
    std::optional<ByteSet> firstBytes;
    std::string requiredPrefix;
    bool anchoredAtTextStart = false;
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

    [[nodiscard]] std::string_view textOf(NodeIndex node) const;
};

std::expected<std::shared_ptr<const CompiledPattern>, CompileError> compilePattern(std::string_view patternText, std::string_view conditionText, PatternOptions options);

}
