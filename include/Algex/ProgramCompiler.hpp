#pragma once

#include "Algex/CompiledPattern.hpp"

#include <expected>
#include <optional>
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

    struct FirstBytes {
        ByteSet bytes;
        bool nullable = true;
    };

    struct RepeatableLiteral {
        std::string bytes;
        std::uint32_t captureGroup = 0;
    };

    void collectReachableNodes(NodeIndex index, bool mandatory);
    void declareVariables();
    VariableIndex declareHiddenVariable(NodeIndex owner);
    void buildConstraints();
    void buildRepetitionCount(NodeIndex index, bool mandatory);
    void resolveExactCount(NodeIndex index, const RepetitionBound& bound, CountSpecification& count, std::vector<Constraint>& created);
    void resolveRangeBound(NodeIndex index, const RepetitionBound& bound, bool isMinimum, CountSpecification& count, std::vector<Constraint>& created);
    void buildConditionConstraints(NodeIndex index, bool mandatory);
    void registerConstraint(NodeIndex owner, Constraint constraint, bool mandatory);
    CompiledExpression compileExpression(const ExpressionTree& tree, ExpressionNodeIndex root);
    Integer evaluateConstantCount(const ExpressionTree& tree);

    void emitNode(NodeIndex index);
    void emitLiteral(NodeIndex index);
    void emitByteSet(const ByteSet& set, NodeIndex source);
    void emitAlternation(NodeIndex index);
    void emitRepetition(NodeIndex index);
    void emitLoop(NodeIndex owner, NodeIndex body, std::uint32_t countIndex, RepetitionMode mode);
    void emitSubMatch(NodeIndex owner, SubMatchKind kind, NodeIndex body, std::uint32_t lookBehindWidth);
    void emitActivations(NodeIndex index);
    std::uint32_t emit(Instruction instruction, NodeIndex source);
    std::uint32_t here() const;
    std::uint32_t internByteSet(const ByteSet& set);
    std::uint32_t internLiteral(std::string literal);
    void assignMemoSlots();

    [[nodiscard]] std::optional<NodeIndex> optionalRepetitionWrapping(NodeIndex body) const;
    [[nodiscard]] std::optional<ByteSet> singleByteSetOf(NodeIndex index) const;
    [[nodiscard]] std::optional<RepeatableLiteral> repeatableLiteralOf(NodeIndex index) const;
    [[nodiscard]] bool isNullable(NodeIndex index) const;
    [[nodiscard]] std::size_t minimumLengthOf(NodeIndex index) const;
    [[nodiscard]] std::optional<std::size_t> maximumLengthOf(NodeIndex index) const;
    [[nodiscard]] FirstBytes firstBytesOf(NodeIndex index) const;
    void flattenLeadingElements(NodeIndex index, std::vector<NodeIndex>& elements) const;
    void analyze();

    [[noreturn]] void fail(ErrorSource source, std::size_t position, std::string message) const;

    CompiledPattern& output;
    const PatternSyntax& syntax;
    Program& program;
    std::vector<std::pair<NodeIndex, bool>> reachableNodes;
    std::vector<std::uint8_t> instructionIsMemoUnsafe;
    std::uint32_t memoUnsafeDepth = 0;
    std::vector<std::pair<NodeIndex, std::uint32_t>> countOverrides;
    bool usesVariables = false;
    bool usesBackReferences = false;
};

}
