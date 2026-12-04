#include "Algex/Nfa.hpp"

#include "Algex/CompiledPattern.hpp"

#include <algorithm>

namespace Algex {

namespace {

constexpr std::size_t maximumNfaStates = 10'000;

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
        for (const ByteSet& set : nfa.byteSets) {
            std::array<std::int32_t, 512> refined;
            refined.fill(-1);
            std::uint16_t refinedCount = 0;
            for (unsigned byte = 0; byte < 256; ++byte) {
                const std::size_t key = classOf[byte] * 2 + (set.contains(static_cast<unsigned char>(byte)) ? 1 : 0);
                if (refined[key] < 0) {
                    refined[key] = refinedCount++;
                }
                classOf[byte] = static_cast<std::uint16_t>(refined[key]);
            }
            classCount = refinedCount;
        }
        nfa.representativeOfClass.assign(classCount, 0);
        std::vector<bool> seen(classCount, false);
        for (unsigned byte = 0; byte < 256; ++byte) {
            nfa.byteClassOf[byte] = static_cast<std::uint8_t>(classOf[byte]);
            if (!seen[classOf[byte]]) {
                seen[classOf[byte]] = true;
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

}
