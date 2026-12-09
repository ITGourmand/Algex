#pragma once

#include "Algex/CompileError.hpp"
#include "Algex/ExpressionSyntax.hpp"

#include <expected>
#include <functional>
#include <optional>
#include <string_view>

namespace Algex {

enum class ExpectedValue : unsigned char {
    Integer,
    Condition,
    IntegerOrText,
};

struct VariableTyping {
    ValueKind elementKind = ValueKind::Integer;
    bool isList = false;
};

class ExpressionTypeChecker {
public:
    using VariableKindLookup = std::function<std::optional<VariableTyping>(std::string_view)>;

    static std::expected<ValueKind, CompileError> check(ExpressionTree& tree, ExpectedValue expected, const VariableKindLookup& lookup);

private:
    struct TypeFailure {
        CompileError error;
    };

    ExpressionTypeChecker(ExpressionTree& tree, const VariableKindLookup& lookup);

    ValueKind kindOf(ExpressionNodeIndex index);
    [[gnu::noinline]] ValueKind kindOfFunctionCall(const ExpressionNode& call);
    [[gnu::noinline]] std::optional<ValueKind> kindOfListAggregate(const ExpressionNode& call);
    [[gnu::noinline]] VariableTyping typingOf(const ExpressionNode& variable) const;
    void require(ExpressionNodeIndex operand, ValueKind expected, std::string_view context);
    [[noreturn, gnu::noinline, gnu::cold]] void failRequirement(ExpressionNodeIndex operand, ValueKind expected, std::string_view context) const;
    [[noreturn, gnu::noinline, gnu::cold]] void failAt(std::size_t at, std::string_view message) const;
    [[noreturn, gnu::noinline, gnu::cold]] void failNotAList(const ExpressionNode& node) const;
    [[noreturn, gnu::noinline, gnu::cold]] void failMisplacedListDeclaration(const ExpressionNode& node) const;
    [[noreturn, gnu::noinline, gnu::cold]] void failMismatchedEquality(ExpressionNodeIndex rightOperand, ValueKind leftKind) const;
    [[noreturn, gnu::noinline, gnu::cold]] void fail(std::size_t at, std::string message) const;

    ExpressionTree& tree;
    const VariableKindLookup& lookup;
};

std::string_view describeKind(ValueKind kind);

}
