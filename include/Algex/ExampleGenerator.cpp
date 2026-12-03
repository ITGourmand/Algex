#include "Algex/ExampleGenerator.hpp"

#include <algorithm>

namespace Algex {

namespace {

std::uint64_t mixBits(std::uint64_t value)
{
    value += 0x9E3779B97F4A7C15ULL;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ULL;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBULL;
    return value ^ (value >> 31);
}

constexpr Integer maximumRepetitionsOfEmptyBody = 3;
constexpr std::uint64_t extraVariationRounds = 16;

}

ExampleGenerator::ExampleGenerator(std::shared_ptr<const CompiledPattern> compiledPattern, GenerationOptions generationOptions)
    : pattern(std::move(compiledPattern))
    , syntax(pattern->syntax)
    , options(generationOptions)
{
    bindings.prepare(pattern->constraints, pattern->variables.size());
    verifier.load(pattern, MatchLimits{.maximumBacktracks = 1'000'000});
    captureStarts.assign(syntax.captureGroupCount + 1, unsetPosition);
    captureEnds.assign(syntax.captureGroupCount + 1, unsetPosition);
}

std::vector<std::string> ExampleGenerator::generateExamples()
{
    return generate(true);
}

std::vector<std::string> ExampleGenerator::generateCounterExamples()
{
    return generate(false);
}

std::vector<std::string> ExampleGenerator::generate(bool wantMatchingStrings)
{
    wantMatching = wantMatchingStrings;
    bindings.setConstraintsEnforced(wantMatchingStrings);
    results.clear();
    alreadyOffered.clear();
    steps = 0;
    finished = options.count == 0;
    const std::uint64_t maximumRounds = static_cast<std::uint64_t>(options.count) + extraVariationRounds;
    for (std::uint64_t round = 0; round < maximumRounds && !finished; ++round) {
        roundSeed = mixBits(options.seed + round);
        const std::size_t resultsBeforeRound = results.size();
        for (targetLength = 0; targetLength <= options.maximumLength && !finished; ++targetLength) {
            bindings.reset();
            output.clear();
            std::ranges::fill(captureStarts, unsetPosition);
            std::ranges::fill(captureEnds, unsetPosition);
            const Continuation root{StepKind::Node, syntax.root};
            expand(&root);
        }
        if (results.size() == resultsBeforeRound) {
            break;
        }
    }
    return results;
}

void ExampleGenerator::expand(const Continuation* step)
{
    if (finished) {
        return;
    }
    if (++steps > options.maximumSteps) {
        finished = true;
        return;
    }
    if (step == nullptr) {
        if (output.size() == targetLength) {
            offerCandidate();
        }
        return;
    }
    switch (step->kind) {
    case StepKind::Node:
        expandNode(step->node, step->next);
        return;
    case StepKind::CloseCapture: {
        const std::uint32_t group = syntax.node(step->node).captureGroup;
        const std::size_t previousStart = captureStarts[group];
        const std::size_t previousEnd = captureEnds[group];
        captureStarts[group] = step->captureStart;
        captureEnds[group] = output.size();
        expand(step->next);
        captureStarts[group] = previousStart;
        captureEnds[group] = previousEnd;
        return;
    }
    case StepKind::RepeatIteration: {
        if (step->remainingIterations == 0) {
            expand(step->next);
            return;
        }
        const Continuation followingIterations{StepKind::RepeatIteration, step->node, step->remainingIterations - 1, 0, step->next};
        const Continuation body{StepKind::Node, syntax.node(step->node).children[0], 0, 0, &followingIterations};
        expand(&body);
        return;
    }
    }
}

void ExampleGenerator::expandNode(NodeIndex index, const Continuation* next)
{
    const PatternNode& node = syntax.node(index);
    switch (node.kind) {
    case PatternNodeKind::Empty:
    case PatternNodeKind::Anchor:
    case PatternNodeKind::LookAround:
        expand(next);
        return;
    case PatternNodeKind::Literal:
        if (output.size() + node.literalBytes.size() <= targetLength) {
            output += node.literalBytes;
            expand(next);
            output.resize(output.size() - node.literalBytes.size());
        }
        return;
    case PatternNodeKind::ByteClass:
        if (output.size() < targetLength && !node.byteSet.isEmpty()) {
            output.push_back(static_cast<char>(pickByte(node.byteSet, index)));
            expand(next);
            output.pop_back();
        }
        return;
    case PatternNodeKind::Sequence: {
        std::vector<Continuation> chain(node.children.size());
        for (std::size_t element = 0; element < chain.size(); ++element) {
            chain[element] = Continuation{StepKind::Node, node.children[element], 0, 0, element + 1 < chain.size() ? &chain[element + 1] : next};
        }
        expand(chain.empty() ? next : &chain.front());
        return;
    }
    case PatternNodeKind::Alternation:
        for (NodeIndex branch : node.children) {
            const Continuation alternative{StepKind::Node, branch, 0, 0, next};
            expand(&alternative);
        }
        return;
    case PatternNodeKind::Group:
    case PatternNodeKind::AtomicGroup: {
        if (node.captureGroup == 0) {
            const Continuation inner{StepKind::Node, node.children[0], 0, 0, next};
            expand(&inner);
            return;
        }
        const Continuation close{StepKind::CloseCapture, index, 0, output.size(), next};
        const Continuation inner{StepKind::Node, node.children[0], 0, 0, &close};
        expand(&inner);
        return;
    }
    case PatternNodeKind::BackReference: {
        const std::size_t groupStart = captureStarts[node.captureGroup];
        const std::size_t groupEnd = captureEnds[node.captureGroup];
        if (groupStart == unsetPosition || groupEnd == unsetPosition || output.size() + (groupEnd - groupStart) > targetLength) {
            return;
        }
        const std::string captured = output.substr(groupStart, groupEnd - groupStart);
        output += captured;
        expand(next);
        output.resize(output.size() - captured.size());
        return;
    }
    case PatternNodeKind::Condition: {
        const std::size_t mark = bindings.mark();
        if (activateConstraintsOf(index)) {
            expand(next);
        }
        bindings.undoTo(mark);
        return;
    }
    case PatternNodeKind::Repetition:
        expandRepetition(index, next);
        return;
    }
}

void ExampleGenerator::expandRepetition(NodeIndex index, const Continuation* next)
{
    const std::size_t entryMark = bindings.mark();
    if (!activateConstraintsOf(index)) {
        bindings.undoTo(entryMark);
        return;
    }
    const std::uint32_t countIndex = *pattern->annotations[index].countIndex;
    const CountSpecification& count = pattern->program.counts[countIndex];
    const CountWindow window = wantMatching ? pattern->program.resolveCountWindow(countIndex, bindings.boundVariables(), bindings.valueArray())
                                            : CountWindow{count.constantMinimum, count.constantMaximum};
    const std::size_t bodyMinimumLength = pattern->annotations[syntax.node(index).children[0]].minimumLength;
    const std::size_t remainingLength = targetLength - output.size();
    const Integer usefulMaximum = bodyMinimumLength > 0 ? static_cast<Integer>(remainingLength / bodyMinimumLength) : maximumRepetitionsOfEmptyBody;
    const Integer upper = std::min(window.maximum, usefulMaximum);
    const bool bindsVariable = wantMatching && count.countVariable != noVariable && !bindings.isBound(count.countVariable);
    for (Integer repetitions = window.minimum; repetitions <= upper && !finished; ++repetitions) {
        const std::size_t iterationMark = bindings.mark();
        if (!bindsVariable || bindings.bind(count.countVariable, repetitions)) {
            const Continuation iterations{StepKind::RepeatIteration, index, repetitions, 0, next};
            expand(&iterations);
        }
        bindings.undoTo(iterationMark);
    }
    bindings.undoTo(entryMark);
}

bool ExampleGenerator::activateConstraintsOf(NodeIndex index)
{
    for (ConstraintIndex constraint : pattern->annotations[index].activatedConstraints) {
        if (!bindings.activate(constraint)) {
            return false;
        }
    }
    return true;
}

void ExampleGenerator::offerCandidate()
{
    if (wantMatching && bindings.firstIncompleteActiveConstraint()) {
        return;
    }
    if (!alreadyOffered.insert(output).second) {
        return;
    }
    bool matches = false;
    try {
        matches = verifier.matchWhole(output);
    } catch (const MatchBudgetExceeded&) {
        return;
    }
    if (matches != wantMatching) {
        return;
    }
    results.push_back(output);
    if (results.size() >= options.count) {
        finished = true;
    }
}

unsigned char ExampleGenerator::pickByte(const ByteSet& set, NodeIndex index) const
{
    return set.pickPreferringPrintable(mixBits(roundSeed ^ mixBits((static_cast<std::uint64_t>(index) << 32) | output.size())));
}

}
