#pragma once

#include "Algex/CharacterSet.hpp"
#include "Algex/Integer.hpp"
#include "Algex/SourceSpan.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

// The pattern as it is written, sugar included: what the parser builds and the translator turns into the kernel.

namespace Algex {

using SyntaxIndex = std::uint32_t;

// ─── What a rule matches ─────────────────────────────────────────────────────

struct QuotedTextSyntax {
    std::u32string characters;
};

struct CharacterSetSyntax {
    CharacterSet characters;
};

struct RuleCallSyntax {
    std::string ruleName;
};

struct SequenceSyntax {
    std::vector<SyntaxIndex> items;
};

struct ChoiceSyntax {
    std::vector<SyntaxIndex> branches;
};

struct StarSyntax {
    SyntaxIndex body = 0;
};

struct PlusSyntax {
    SyntaxIndex body = 0;
};

struct OptionalSyntax {
    SyntaxIndex body = 0;
};

// body{count}   body{least,}   body{,most}   body{least,most}
struct CountedRepetitionSyntax {
    SyntaxIndex body = 0;
    std::optional<SyntaxIndex> leastCount;
    std::optional<SyntaxIndex> mostCount;
    bool isExactCount = false;
};

// ( body where condition )
struct ScopeSyntax {
    SyntaxIndex body = 0;
    SyntaxIndex condition = 0;
};

// ─── Counts and conditions ───────────────────────────────────────────────────

struct IntegerSyntax {
    Integer value = 0;
};

struct VariableSyntax {
    std::string name;
};

enum class ArithmeticOperation : unsigned char {
    Sum,
    Difference,
    Product,
    Remainder,
};

struct ArithmeticSyntax {
    ArithmeticOperation operation = ArithmeticOperation::Sum;
    SyntaxIndex left = 0;
    SyntaxIndex right = 0;
};

struct OppositeSyntax {
    SyntaxIndex operand = 0;
};

enum class Comparator : unsigned char {
    Equal,
    NotEqual,
    Less,
    LessOrEqual,
    Greater,
    GreaterOrEqual,
};

// terms[0] comparators[0] terms[1] comparators[1] terms[2] …, as in  0 <= n < m
struct ComparisonSyntax {
    std::vector<SyntaxIndex> terms;
    std::vector<Comparator> comparators;
};

struct AllOfSyntax {
    std::vector<SyntaxIndex> operands;
};

struct AnyOfSyntax {
    std::vector<SyntaxIndex> operands;
};

struct NotSyntax {
    SyntaxIndex operand = 0;
};

struct SyntaxNode {
    std::variant<QuotedTextSyntax, CharacterSetSyntax, RuleCallSyntax, SequenceSyntax, ChoiceSyntax, StarSyntax, PlusSyntax, OptionalSyntax, CountedRepetitionSyntax,
        ScopeSyntax, IntegerSyntax, VariableSyntax, ArithmeticSyntax, OppositeSyntax, ComparisonSyntax, AllOfSyntax, AnyOfSyntax, NotSyntax>
        content;
    SourceSpan span;
};

struct RuleSyntax {
    std::string name;
    SourceSpan nameSpan;
    SyntaxIndex body = 0;
    std::optional<SyntaxIndex> condition;
};

struct PatternSyntax {
    std::vector<SyntaxNode> nodes;
    std::vector<RuleSyntax> rules;
};

}
