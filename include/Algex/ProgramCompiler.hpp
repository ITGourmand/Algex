#pragma once

#include "Algex/CompiledPattern.hpp"

#include <expected>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Algex {

class ProgramCompiler {
public:
    explicit ProgramCompiler(CompiledPattern& output);

    [[nodiscard]] std::expected<void, CompileError> run();

private:
    struct CompileFailure {
        CompileError error;
    };

    struct LiteralFacts {
        bool exact = false;
        bool ignoresCase = false;
        std::string text = {};
        std::string prefix = {};
        std::string suffix = {};
        std::string required = {};
    };

    struct FirstBytes {
        ByteSet bytes;
        bool nullable = true;
    };

    struct RepeatableLiteral {
        std::string bytes;
        std::uint32_t captureGroup = 0;
    };

    void collectReachableNodes(NodeIndex index, bool mandatory);
    [[nodiscard]] std::vector<std::uint32_t> expressionsOf(NodeIndex index) const;
    void declareVariables();
    [[nodiscard]] std::vector<std::string> collectListNames() const;
    void declareCaptureVariables(const std::vector<std::string>& referencedNames, const std::vector<std::string>& listNames);
    void requireDeclaredVariables();
    void requirePoppedLists();
    void checkExpressionTypes();
    [[nodiscard]] CaptureConversion inferConversion(NodeIndex group) const;
    [[nodiscard]] std::optional<ByteSet> consumableBytesOf(NodeIndex index) const;
    VariableIndex declareHiddenVariable(NodeIndex owner);
    void buildConstraints();
    void buildRepetitionCount(NodeIndex index, bool mandatory);
    void resolveExactCount(NodeIndex index, const RepetitionBound& bound, CountSpecification& count, std::vector<Constraint>& created);
    void resolveRangeBound(NodeIndex index, const RepetitionBound& bound, bool isMinimum, CountSpecification& count, std::vector<Constraint>& created);
    [[nodiscard]] bool boundReadsLists(const RepetitionBound& bound) const;
    void resolveComputedBounds(const PatternNode& node, CountSpecification& count);
    void computeSubroutineMinimumLengths();
    void buildConditionConstraints(NodeIndex index, bool mandatory);
    [[nodiscard]] std::optional<LinearFact> linearFactOf(const ExpressionTree& tree, ExpressionNodeIndex conjunct) const;
    void addDefinitionIfSolvable(Constraint& condition, const ExpressionTree& tree, ExpressionNodeIndex defined, ExpressionNodeIndex value);
    void registerConstraint(NodeIndex owner, Constraint constraint, bool mandatory);
    [[nodiscard]] const ExpressionTree& expressionTree(std::uint32_t expressionIndex) const { return syntax.expressions[expressionIndex].tree; }
    CompiledExpression compileExpression(const ExpressionTree& tree, ExpressionNodeIndex root);
    Integer evaluateConstantCount(const ExpressionTree& tree);

    void emitNode(NodeIndex index);
    void emitLiteral(NodeIndex index);
    void emitGroup(NodeIndex index);
    void emitExpressionReference(NodeIndex index);
    void emitSubroutineCall(NodeIndex index);
    void resolveSubroutineTargets();
    void emitByteSet(const ByteSet& set, NodeIndex source);
    void emitAlternation(NodeIndex index);
    void emitRepetition(NodeIndex index);
    void assignFollowingBytes(NodeIndex index, FirstBytes following);
    [[nodiscard]] bool continuationCannotStartWithin(NodeIndex repetition, const ByteSet& runStartBytes) const;
    [[nodiscard]] std::int16_t onlyFollowingByte(NodeIndex repetition, bool runOfCodePoints) const;
    void emitLoop(NodeIndex owner, NodeIndex body, std::uint32_t countIndex, RepetitionMode mode);
    [[nodiscard]] IdleIterationProfile idleIterationProfileOf(std::uint32_t bodyStart, std::uint32_t bodyEnd) const;
    void emitSubMatch(NodeIndex owner, SubMatchKind kind, NodeIndex body, std::uint32_t lookBehindIndex);
    void emitActivations(NodeIndex index);
    std::uint32_t emit(Instruction instruction, NodeIndex source);
    std::uint32_t here() const;
    std::uint32_t internByteSet(const ByteSet& set);
    std::uint32_t internCodePointMatcher(const CodePointSet& set);
    std::uint32_t internLiteral(std::string literal);
    void assignMemoSlots();

    [[nodiscard]] std::optional<NodeIndex> optionalRepetitionWrapping(NodeIndex body) const;
    [[nodiscard]] std::optional<ByteSet> singleByteSetOf(NodeIndex index) const;
    [[nodiscard]] const CodePointSet* singleCodePointSetOf(NodeIndex index) const;
    [[nodiscard]] std::optional<RepeatableLiteral> repeatableLiteralOf(NodeIndex index) const;
    [[nodiscard]] bool isNullable(NodeIndex index) const;
    [[nodiscard]] std::size_t minimumLengthOf(NodeIndex index) const;
    [[nodiscard]] std::optional<std::size_t> maximumLengthOf(NodeIndex index) const;
    [[nodiscard]] FirstBytes firstBytesOf(NodeIndex index) const;
    [[nodiscard]] LiteralFacts literalFactsOf(NodeIndex index) const;
    [[nodiscard]] static LiteralFacts exactLiteralFacts(std::string text, bool ignoresCase = false);
    [[gnu::noinline]] LiteralFacts leafLiteralFactsOf(const PatternNode& node) const;
    [[gnu::noinline]] LiteralFacts lookAroundLiteralFactsOf(const PatternNode& node) const;
    [[gnu::noinline]] LiteralFacts sequenceLiteralFactsOf(const PatternNode& node) const;
    [[gnu::noinline]] LiteralFacts alternationLiteralFactsOf(const PatternNode& node) const;
    [[gnu::noinline]] LiteralFacts repetitionLiteralFactsOf(const PatternNode& node) const;
    [[nodiscard]] static LiteralFacts foldedFacts(LiteralFacts facts);
    [[nodiscard]] std::optional<InnerLiteral> innerLiteralOf(const std::vector<NodeIndex>& elements) const;
    void flattenLeadingElements(NodeIndex index, std::vector<NodeIndex>& elements) const;
    void analyze();
    [[nodiscard]] bool containsChoice(NodeIndex index) const;
    [[nodiscard]] bool canRepeatMoreThanOnce(NodeIndex repetition) const;

    [[noreturn]] void fail(ErrorSource source, std::size_t position, std::string message) const;

    CompiledPattern& output;
    const PatternSyntax& syntax;
    Program& program;
    std::unordered_map<std::string, std::uint32_t> literalIndices;
    std::vector<std::pair<NodeIndex, bool>> reachableNodes;
    std::vector<std::uint8_t> instructionIsMemoUnsafe;
    std::uint32_t memoUnsafeDepth = 0;
    std::vector<MemoContextElement> memoContextStack;
    std::uint32_t internMemoContext();
    std::vector<std::pair<NodeIndex, std::uint32_t>> countOverrides;
    bool usesVariables = false;
    bool usesBackReferences = false;
    bool usesRecursion = false;
    bool patternRootStarted = false;
    std::vector<std::uint8_t> calledGroups;
    std::vector<std::uint32_t> groupStartPcs;
    std::vector<std::uint32_t> subroutineCallPcs;
    std::vector<std::size_t> subroutineMinimumLengths;
    std::vector<std::optional<FirstBytes>> followingBytes;
};

}
