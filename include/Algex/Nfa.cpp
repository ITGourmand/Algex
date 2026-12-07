#include "Algex/Nfa.hpp"

#include "Algex/CompiledPattern.hpp"

#include <algorithm>
#include <limits>
#include <map>
#include <memory>

namespace Algex {

namespace {

constexpr std::size_t maximumNfaStates = 10'000;
constexpr std::size_t maximumCachedCodePointAutomata = 64;

class NfaBuilder {
public:
    NfaBuilder(const CompiledPattern& pattern, NfaDirection direction)
        : pattern(pattern)
        , syntax(pattern.syntax)
        , direction(direction)
    {
        locateExtremeAnchors();
    }

    std::optional<Nfa> build()
    {
        try {
            const std::uint32_t match = add(NfaState{.kind = NfaStateKind::Match});
            nfa.start = buildNode(syntax.root, match);
        } catch (const TooLarge&) {
            return std::nullopt;
        }
        computeByteClasses();
        return std::move(nfa);
    }

    std::optional<Nfa> buildSequence(std::span<const NodeIndex> elements)
    {
        try {
            std::uint32_t chained = add(NfaState{.kind = NfaStateKind::Match});
            if (direction == NfaDirection::Forward) {
                for (std::size_t element = elements.size(); element-- > 0;) {
                    chained = buildNode(elements[element], chained);
                }
            } else {
                for (const NodeIndex element : elements) {
                    chained = buildNode(element, chained);
                }
            }
            nfa.start = chained;
        } catch (const TooLarge&) {
            return std::nullopt;
        }
        computeByteClasses();
        return std::move(nfa);
    }

private:
    struct TooLarge {
    };

    void locateExtremeAnchors()
    {
        const PatternNode& root = syntax.node(syntax.root);
        if (root.kind != PatternNodeKind::Sequence || root.children.empty()) {
            return;
        }
        const PatternNode& first = syntax.node(root.children.front());
        if (first.kind == PatternNodeKind::Anchor && first.anchor == AnchorKind::StartOfText) {
            leadingAnchor = root.children.front();
        }
        const PatternNode& last = syntax.node(root.children.back());
        if (last.kind == PatternNodeKind::Anchor && last.anchor == AnchorKind::EndOfText) {
            trailingAnchor = root.children.back();
        }
    }

    std::uint32_t add(NfaState state)
    {
        if (nfa.states.size() >= maximumNfaStates) {
            throw TooLarge{};
        }
        nfa.states.push_back(state);
        return static_cast<std::uint32_t>(nfa.states.size() - 1);
    }

    std::uint32_t consume(const ByteSet& set, std::uint32_t next)
    {
        return add(NfaState{.kind = NfaStateKind::ConsumeByte, .byteSet = internByteSet(set), .next = next});
    }

    std::uint32_t split(std::uint32_t first, std::uint32_t second)
    {
        return add(NfaState{.kind = NfaStateKind::Split, .next = first, .alternative = second});
    }

    std::uint32_t internByteSet(const ByteSet& set)
    {
        const auto existing = std::ranges::find(nfa.byteSets, set);
        if (existing != nfa.byteSets.end()) {
            return static_cast<std::uint32_t>(existing - nfa.byteSets.begin());
        }
        nfa.byteSets.push_back(set);
        return static_cast<std::uint32_t>(nfa.byteSets.size() - 1);
    }

    void relax()
    {
        nfa.exactForWholeMatch = false;
        nfa.exactForSearch = false;
    }

    std::uint32_t anyBytes(std::uint32_t next)
    {
        const std::uint32_t loop = split(0, next);
        nfa.states[loop].next = consume(ByteSet::everyByte(), loop);
        return loop;
    }

    std::uint32_t buildNode(NodeIndex index, std::uint32_t next)
    {
        const PatternNode& node = syntax.node(index);
        switch (node.kind) {
        case PatternNodeKind::Empty:
            return next;
        case PatternNodeKind::Literal:
            return buildLiteral(node, next);
        case PatternNodeKind::ByteClass:
            return consume(node.byteSet, next);
        case PatternNodeKind::CodePointClass:
            return buildCodePointClass(node.codePoints, next);
        case PatternNodeKind::Sequence:
            return buildSequence(node, next);
        case PatternNodeKind::Alternation: {
            std::uint32_t chained = buildNode(node.children.back(), next);
            for (std::size_t branch = node.children.size() - 1; branch-- > 0;) {
                chained = split(buildNode(node.children[branch], next), chained);
            }
            return chained;
        }
        case PatternNodeKind::Group:
            if (node.captureGroup != 0 && pattern.variables.variableOfCaptureGroup(node.captureGroup)) {
                relax();
            }
            return buildNode(node.children[0], next);
        case PatternNodeKind::AtomicGroup:
        case PatternNodeKind::ListPop:
            relax();
            return buildNode(node.children[0], next);
        case PatternNodeKind::Repetition:
            return buildRepetition(index, next);
        case PatternNodeKind::Anchor:
            if (index == leadingAnchor || index == trailingAnchor) {
                nfa.exactForSearch = false;
            } else {
                relax();
            }
            return next;
        case PatternNodeKind::LookAround:
        case PatternNodeKind::Condition:
            relax();
            return next;
        case PatternNodeKind::BackReference:
        case PatternNodeKind::ExpressionReference:
        case PatternNodeKind::SubroutineCall:
            relax();
            return anyBytes(next);
        }
        return next;
    }

    std::uint32_t buildLiteral(const PatternNode& node, std::uint32_t next)
    {
        const auto byteSetOf = [&](char character) {
            const ByteSet single = ByteSet::of(static_cast<unsigned char>(character));
            return node.caseInsensitive ? single.withBothLetterCases() : single;
        };
        std::uint32_t chained = next;
        if (direction == NfaDirection::Forward) {
            for (std::size_t position = node.literalBytes.size(); position-- > 0;) {
                chained = consume(byteSetOf(node.literalBytes[position]), chained);
            }
        } else {
            for (const char character : node.literalBytes) {
                chained = consume(byteSetOf(character), chained);
            }
        }
        return chained;
    }

    struct ByteRange {
        unsigned char first = 0;
        unsigned char last = 0;
    };

    struct Utf8TrieBuilder {
        NfaBuilder& builder;
        const std::vector<std::vector<ByteRange>>& paths;
        std::uint32_t accept;
        std::map<std::vector<ByteRangeTransition>, std::uint32_t> internedStates;

        std::uint32_t build(const std::vector<std::uint32_t>& members, std::size_t depth)
        {
            std::vector<unsigned> cuts;
            for (const std::uint32_t member : members) {
                cuts.push_back(paths[member][depth].first);
                cuts.push_back(paths[member][depth].last + 1u);
            }
            std::ranges::sort(cuts);
            cuts.erase(std::ranges::unique(cuts).begin(), cuts.end());
            std::vector<ByteRangeTransition> transitions;
            for (std::size_t cut = 0; cut + 1 < cuts.size(); ++cut) {
                std::vector<std::uint32_t> continuing;
                bool ends = false;
                for (const std::uint32_t member : members) {
                    const ByteRange range = paths[member][depth];
                    if (range.first > cuts[cut] || range.last < cuts[cut]) {
                        continue;
                    }
                    if (paths[member].size() == depth + 1) {
                        ends = true;
                    } else {
                        continuing.push_back(member);
                    }
                }
                if (!ends && continuing.empty()) {
                    continue;
                }
                std::uint32_t target = accept;
                if (!continuing.empty()) {
                    target = build(continuing, depth + 1);
                    if (ends) {
                        target = builder.split(accept, target);
                    }
                }
                const auto first = static_cast<unsigned char>(cuts[cut]);
                const auto last = static_cast<unsigned char>(cuts[cut + 1] - 1);
                if (!transitions.empty() && transitions.back().next == target && transitions.back().last + 1u == first) {
                    transitions.back().last = last;
                } else {
                    transitions.push_back(ByteRangeTransition{first, last, target});
                }
            }
            const auto [found, inserted] = internedStates.try_emplace(transitions, 0);
            if (inserted) {
                found->second = builder.consumeRanges(transitions);
            }
            return found->second;
        }
    };

    std::uint32_t consumeRanges(const std::vector<ByteRangeTransition>& transitions)
    {
        const auto firstTransition = static_cast<std::uint32_t>(nfa.rangeTransitions.size());
        nfa.rangeTransitions.insert(nfa.rangeTransitions.end(), transitions.begin(), transitions.end());
        return add(NfaState{.kind = NfaStateKind::ConsumeByteRanges, .firstRangeTransition = firstTransition, .rangeTransitionCount = static_cast<std::uint32_t>(transitions.size())});
    }

    struct CodePointAutomaton {
        std::vector<NfaState> states;
        std::vector<ByteRangeTransition> transitions;
        std::uint32_t start = 0;
    };

    static constexpr std::uint32_t acceptPlaceholder = std::numeric_limits<std::uint32_t>::max();

    std::uint32_t buildCodePointClass(const CodePointSet& codePoints, std::uint32_t next)
    {
        const std::shared_ptr<const CodePointAutomaton> shared = sharedCodePointAutomaton(codePoints);
        const CodePointAutomaton& automaton = *shared;
        const auto stateOffset = static_cast<std::uint32_t>(nfa.states.size());
        const auto transitionOffset = static_cast<std::uint32_t>(nfa.rangeTransitions.size());
        const auto relocated = [&](std::uint32_t target) { return target == acceptPlaceholder ? next : target + stateOffset; };
        for (NfaState state : automaton.states) {
            state.next = relocated(state.next);
            state.alternative = relocated(state.alternative);
            state.firstRangeTransition += transitionOffset;
            add(state);
        }
        for (ByteRangeTransition transition : automaton.transitions) {
            transition.next = relocated(transition.next);
            nfa.rangeTransitions.push_back(transition);
        }
        return relocated(automaton.start);
    }

    std::shared_ptr<const CodePointAutomaton> sharedCodePointAutomaton(const CodePointSet& codePoints)
    {
        thread_local std::map<std::pair<NfaDirection, std::vector<CodePointRange>>, std::shared_ptr<const CodePointAutomaton>> cache;
        auto key = std::pair{direction, codePoints.ranges()};
        if (const auto found = cache.find(key); found != cache.end()) {
            return found->second;
        }
        auto built = std::make_shared<const CodePointAutomaton>(buildCodePointAutomaton(codePoints));
        if (cache.size() < maximumCachedCodePointAutomata) {
            cache.emplace(std::move(key), built);
        }
        return built;
    }

    CodePointAutomaton buildCodePointAutomaton(const CodePointSet& codePoints)
    {
        std::vector<std::vector<ByteRange>> paths;
        for (const std::vector<ByteSet>& sequence : codePoints.utf8Sequences()) {
            std::vector<ByteRange> path;
            for (const ByteSet& bytes : sequence) {
                unsigned first = 0;
                while (!bytes.contains(static_cast<unsigned char>(first))) {
                    ++first;
                }
                unsigned last = first;
                while (last < 255 && bytes.contains(static_cast<unsigned char>(last + 1))) {
                    ++last;
                }
                path.push_back(ByteRange{static_cast<unsigned char>(first), static_cast<unsigned char>(last)});
            }
            if (direction == NfaDirection::Reverse) {
                std::ranges::reverse(path);
            }
            paths.push_back(std::move(path));
        }
        Nfa scratch;
        std::swap(scratch, nfa);
        std::uint32_t start = 0;
        if (paths.empty()) {
            start = consume(ByteSet{}, acceptPlaceholder);
        } else {
            std::vector<std::uint32_t> members(paths.size());
            for (std::uint32_t member = 0; member < members.size(); ++member) {
                members[member] = member;
            }
            Utf8TrieBuilder trie{*this, paths, acceptPlaceholder, {}};
            start = trie.build(members, 0);
        }
        std::swap(scratch, nfa);
        if (!scratch.byteSets.empty()) {
            for (NfaState& state : scratch.states) {
                if (state.kind == NfaStateKind::ConsumeByte) {
                    state.byteSet = internByteSet(scratch.byteSets[state.byteSet]);
                }
            }
        }
        return CodePointAutomaton{std::move(scratch.states), std::move(scratch.rangeTransitions), start};
    }

    std::uint32_t buildSequence(const PatternNode& node, std::uint32_t next)
    {
        std::uint32_t chained = next;
        if (direction == NfaDirection::Forward) {
            for (std::size_t element = node.children.size(); element-- > 0;) {
                chained = buildNode(node.children[element], chained);
            }
        } else {
            for (const NodeIndex child : node.children) {
                chained = buildNode(child, chained);
            }
        }
        return chained;
    }

    std::uint32_t buildRepetition(NodeIndex index, std::uint32_t next)
    {
        const PatternNode& node = syntax.node(index);
        const CountSpecification& count = pattern.program.counts[*pattern.annotations[index].countIndex];
        const bool constantCount = count.countVariable == noVariable && count.appendedList == noVariable && !count.computedWhenReached && !count.minimumExpression
            && !count.maximumExpression;
        if (!constantCount || node.repetition.mode == RepetitionMode::Possessive) {
            relax();
        }
        const Integer minimum = count.constantMinimum;
        const Integer maximum = count.constantMaximum;
        if (minimum > static_cast<Integer>(maximumNfaStates) || (maximum != unboundedCount && maximum > static_cast<Integer>(maximumNfaStates))) {
            throw TooLarge{};
        }
        const NodeIndex body = node.children[0];
        std::uint32_t chained = next;
        if (maximum == unboundedCount) {
            const std::uint32_t loop = split(0, next);
            nfa.states[loop].next = buildNode(body, loop);
            chained = loop;
        } else {
            for (Integer optional = minimum; optional < maximum; ++optional) {
                chained = split(buildNode(body, chained), chained);
            }
        }
        for (Integer mandatory = 0; mandatory < minimum; ++mandatory) {
            chained = buildNode(body, chained);
        }
        return chained;
    }

    void computeByteClasses()
    {
        std::array<std::uint16_t, 256> classOf{};
        std::uint16_t classCount = 1;
        const auto refine = [&](auto&& partOf) {
            std::uint16_t refinedCount = 0;
            std::array<std::uint16_t, 256> refinedClassOf{};
            std::vector<std::pair<std::uint32_t, std::uint16_t>> seen;
            for (unsigned byte = 0; byte < 256; ++byte) {
                const std::uint32_t key = (std::uint32_t{classOf[byte]} << 16) | partOf(static_cast<unsigned char>(byte));
                const auto known = std::ranges::find(seen, key, &std::pair<std::uint32_t, std::uint16_t>::first);
                if (known != seen.end()) {
                    refinedClassOf[byte] = known->second;
                    continue;
                }
                seen.emplace_back(key, refinedCount);
                refinedClassOf[byte] = refinedCount++;
            }
            classOf = refinedClassOf;
            classCount = refinedCount;
        };
        for (const ByteSet& set : nfa.byteSets) {
            refine([&](unsigned char byte) { return set.contains(byte) ? 1u : 0u; });
        }
        if (!nfa.rangeTransitions.empty()) {
            std::array<bool, 257> startsSegment{};
            for (const ByteRangeTransition& transition : nfa.rangeTransitions) {
                startsSegment[transition.first] = true;
                startsSegment[transition.last + 1u] = true;
            }
            std::array<std::uint16_t, 256> segmentOf{};
            std::uint16_t segment = 0;
            for (unsigned byte = 0; byte < 256; ++byte) {
                segment = static_cast<std::uint16_t>(segment + (startsSegment[byte] && byte > 0 ? 1 : 0));
                segmentOf[byte] = segment;
            }
            refine([&](unsigned char byte) { return std::uint32_t{segmentOf[byte]}; });
        }
        nfa.representativeOfClass.assign(classCount, 0);
        std::vector<bool> seenClass(classCount, false);
        for (unsigned byte = 0; byte < 256; ++byte) {
            nfa.byteClassOf[byte] = static_cast<std::uint8_t>(classOf[byte]);
            if (!seenClass[classOf[byte]]) {
                seenClass[classOf[byte]] = true;
                nfa.representativeOfClass[classOf[byte]] = static_cast<std::uint8_t>(byte);
            }
        }
    }

    const CompiledPattern& pattern;
    const PatternSyntax& syntax;
    NfaDirection direction;
    NodeIndex leadingAnchor = noNode;
    NodeIndex trailingAnchor = noNode;
    Nfa nfa;
};

}

std::optional<Nfa> buildNfa(const CompiledPattern& pattern, NfaDirection direction)
{
    return NfaBuilder(pattern, direction).build();
}

std::optional<Nfa> buildSequenceNfa(const CompiledPattern& pattern, std::span<const NodeIndex> elements, NfaDirection direction)
{
    return NfaBuilder(pattern, direction).buildSequence(elements);
}

}
