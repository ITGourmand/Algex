#pragma once

#include "Algex/CharacterSet.hpp"
#include "Algex/Integer.hpp"
#include "Algex/RuleSource.hpp"
#include "Algex/SourceSpan.hpp"

#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// The rules as they are written, sugar included: what the parser builds and the translator turns into the kernel.

namespace Algex {

using SyntaxIndex = std::uint32_t;

// ─── What a rule matches ─────────────────────────────────────────────────────

// A character that stands for itself.
struct LiteralCharacterSyntax {
    char32_t character = U'\0';
};

// ( )
struct EmptyWordSyntax {};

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

// What a node holds: a piece of an expression, of a count or of a condition.
using SyntaxContent = std::variant<LiteralCharacterSyntax, EmptyWordSyntax, CharacterSetSyntax, RuleCallSyntax, SequenceSyntax, ChoiceSyntax, StarSyntax, PlusSyntax,
    OptionalSyntax, CountedRepetitionSyntax, IntegerSyntax, VariableSyntax, ArithmeticSyntax, OppositeSyntax, ComparisonSyntax, AllOfSyntax, AnyOfSyntax, NotSyntax>;

struct SyntaxNode {
    SyntaxContent content;
    SourceSpan span;
};

// Letters, digits and "_" that follow each other in an expression without escape: what a call written without its
// angle brackets looks like.
struct BareWordSyntax {
    std::string word;
    SourceSpan span;
};

// The invisible characters that an expression holds as themselves: the first one, where it stands, and their number.
struct InvisibleCharactersSyntax {
    char32_t first = U'\0';
    SourceSpan placeOfTheFirst;
    std::size_t count = 0;
};

struct RuleSyntax {
    // The name that calls the rule, and the one that tells it apart from every other rule read with it: the full name
    // is the name itself unless another rule bears it too.
    std::string name;
    std::string fullName;
    SourceSpan nameSpan;
    SyntaxIndex body = 0;
    std::optional<SyntaxIndex> condition;
    std::vector<std::uint32_t> callableRules;
    bool canBeGivenRules = false;
    // What the expression holds, in the order it is written: the nodes of its calls, and its bare words.
    std::vector<SyntaxIndex> calls;
    std::vector<BareWordSyntax> bareWords;
    InvisibleCharactersSyntax invisibleCharacters;
};

// How a message names the rule: its full name, after the word that is asked for.
[[nodiscard]] inline std::string nameInAMessage(const RuleSyntax& rule, std::string_view wordBeforeTheName = {})
{
    return rule.fullName.empty() ? "the rule without a name" : std::format("{}{}", wordBeforeTheName, rule.fullName);
}

struct PatternSyntax {
    std::vector<SyntaxNode> nodes;
    std::vector<RuleSyntax> rules;
};

}
