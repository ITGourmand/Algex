#pragma once

#include "Algex/BacktrackingMachine.hpp"
#include "Algex/CompiledPattern.hpp"
#include "Algex/VariableBindings.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace Algex {

struct GenerationOptions {
    std::size_t count = 10;
    std::size_t maximumLength = 24;
    std::uint64_t seed = 1;
    std::uint64_t maximumSteps = 2'000'000;
};

class ExampleGenerator {
public:
    ExampleGenerator(std::shared_ptr<const CompiledPattern> pattern, GenerationOptions options);

    [[nodiscard]] std::vector<std::string> generateExamples();
    [[nodiscard]] std::vector<std::string> generateCounterExamples();

private:
    enum class StepKind : unsigned char {
        Node,
        CloseCapture,
        RepeatIteration,
        AppendCount,
        PopList,
        ReturnFromCall,
    };

    struct CaptureSnapshot {
        std::vector<std::size_t> starts;
        std::vector<std::size_t> ends;
    };

    struct Continuation {
        StepKind kind = StepKind::Node;
        NodeIndex node = noNode;
        Integer remainingIterations = 0;
        std::size_t captureStart = 0;
        const Continuation* next = nullptr;
        const CaptureSnapshot* callerCaptures = nullptr;
    };

    std::vector<std::string> generate(bool wantMatchingStrings);
    void expand(const Continuation* step);
    void expandNode(NodeIndex index, const Continuation* next);
    void expandRepetition(NodeIndex index, const Continuation* next);
    void expandCaptureGroup(NodeIndex index, const Continuation* next);
    void expandExpressionReference(NodeIndex index, const Continuation* next);
    void expandSubroutineCall(NodeIndex index, const Continuation* next);
    void returnFromCall(const Continuation* step);
    void closeCapture(const Continuation* step);
    bool bindCapturedText(VariableIndex variable, std::size_t start);
    void appendThenExpand(std::string_view text, const Continuation* next);
    bool activateConstraintsOf(NodeIndex index);
    void offerCandidate();
    [[nodiscard]] std::uint64_t choiceFor(NodeIndex index) const;
    [[nodiscard]] unsigned char pickByte(const ByteSet& set, NodeIndex index) const;

    std::shared_ptr<const CompiledPattern> pattern;
    const PatternSyntax& syntax;
    GenerationOptions options;
    VariableBindings bindings;
    BacktrackingMachine verifier;
    std::string output;
    std::vector<std::size_t> captureStarts;
    std::vector<std::size_t> captureEnds;
    std::vector<VariableIndex> variableOfGroup;
    std::vector<NodeIndex> nodeOfGroup;
    std::size_t callDepth = 0;
    std::size_t targetLength = 0;
    std::uint64_t steps = 0;
    std::uint64_t roundSeed = 0;
    bool finished = false;
    bool wantMatching = true;
    std::unordered_set<std::string> alreadyOffered;
    std::vector<std::string> results;
};

}
