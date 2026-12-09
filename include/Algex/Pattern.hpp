#pragma once

#include "Algex/Base.hpp"
#include "Algex/CompileError.hpp"
#include "Algex/ExampleGenerator.hpp"
#include "Algex/Explanation.hpp"
#include "Algex/Match.hpp"
#include "Algex/StaticAnalysis.hpp"

#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Algex {

struct CompiledPattern;

enum class EmptyMatchContinuation : unsigned char {
    NextCharacter,
    SamePositionNonEmpty,
};

class MatchCursor {
public:
    [[nodiscard]] std::optional<Match> next();

private:
    friend class Pattern;
    MatchCursor(std::shared_ptr<const CompiledPattern> compiledPattern, std::string_view text, std::size_t from, MatchLimits limits, EmptyMatchContinuation emptyMatchContinuation);

    std::shared_ptr<const CompiledPattern> compiled;
    std::string_view subject;
    std::size_t position = 0;
    std::size_t emptyMatchForbiddenAt = unsetPosition;
    MatchLimits limits;
    EmptyMatchContinuation continuation = EmptyMatchContinuation::NextCharacter;
    bool started = false;
};

class Pattern {
public:
    static std::expected<Pattern, CompileError> compile(std::string_view patternText, std::string_view conditionText = {}, PatternOptions options = {});

    [[nodiscard]] bool matchesWhole(std::string_view text, MatchLimits limits = {}) const;
    [[nodiscard]] bool containsMatch(std::string_view text, MatchLimits limits = {}) const;
    [[nodiscard]] std::optional<Match> matchWhole(std::string_view text, MatchLimits limits = {}) const;
    [[nodiscard]] std::optional<Match> matchPrefix(std::string_view text, std::size_t from = 0, MatchLimits limits = {}) const;
    [[nodiscard]] std::optional<Match> findFirst(std::string_view text, std::size_t from = 0, MatchLimits limits = {}) const;
    [[nodiscard]] std::vector<Match> findAll(std::string_view text, MatchLimits limits = {}, EmptyMatchContinuation continuation = EmptyMatchContinuation::NextCharacter) const;
    [[nodiscard]] MatchCursor findEach(std::string_view text, std::size_t from = 0, MatchLimits limits = {}, EmptyMatchContinuation continuation = EmptyMatchContinuation::NextCharacter) const;

    [[nodiscard]] Explanation explain(std::string_view text, MatchLimits limits = {}) const;
    [[nodiscard]] std::vector<std::string> generateExamples(GenerationOptions options = {}) const;
    [[nodiscard]] std::vector<std::string> generateCounterExamples(GenerationOptions options = {}) const;

    [[nodiscard]] std::string_view patternText() const;
    [[nodiscard]] std::string_view conditionText() const;
    [[nodiscard]] std::vector<std::string> variableNames() const;
    [[nodiscard]] std::size_t captureGroupCount() const;
    [[nodiscard]] const std::vector<std::string>& captureGroupNames() const;
    [[nodiscard]] PatternOptions options() const;
    [[nodiscard]] const std::vector<Diagnostic>& diagnostics() const;
    [[nodiscard]] std::string disassemble() const;

private:
    explicit Pattern(std::shared_ptr<const CompiledPattern> compiledPattern);

    std::shared_ptr<const CompiledPattern> compiled;
};

}
