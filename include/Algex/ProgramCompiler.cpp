#include "Algex/ProgramCompiler.hpp"

#include <algorithm>
#include <format>
#include <limits>

namespace Algex {

namespace {

constexpr std::size_t saturatedLength = std::numeric_limits<std::size_t>::max();

bool isBlank(std::string_view text)
{
    return std::ranges::all_of(text, [](char character) { return character == ' ' || character == '\t' || character == '\n' || character == '\r'; });
}

std::size_t saturatingAdd(std::size_t left, std::size_t right)
{
    std::size_t sum = 0;
    return __builtin_add_overflow(left, right, &sum) ? saturatedLength : sum;
}

std::size_t saturatingMultiply(std::size_t left, std::size_t right)
{
    std::size_t product = 0;
    return __builtin_mul_overflow(left, right, &product) ? saturatedLength : product;
}

std::optional<std::size_t> checkedAdd(std::optional<std::size_t> left, std::optional<std::size_t> right)
{
    std::size_t sum = 0;
    if (!left || !right || __builtin_add_overflow(*left, *right, &sum)) {
        return std::nullopt;
    }
    return sum;
}

std::string lowercased(std::string text)
{
    for (char& character : text) {
        character = static_cast<char>(toLowerAscii(static_cast<unsigned char>(character)));
    }
    return text;
}

bool isMemoPoint(Opcode opcode)
{
    return opcode == Opcode::SplitPreferNext || opcode == Opcode::SplitPreferTarget || opcode == Opcode::RepeatByteSet || opcode == Opcode::RepeatLiteral;
}

bool alwaysRunsBodyAtLeastOnce(const RepetitionSyntax& repetition)
{
    return repetition.minimum.kind == RepetitionBound::Kind::Constant && repetition.minimum.constant >= 1;
}

}

std::string_view CompiledPattern::textOf(NodeIndex node) const
{
    const PatternNode& described = syntax.node(node);
    return std::string_view(patternText).substr(described.sourceStart, described.sourceEnd - described.sourceStart);
}

std::expected<std::shared_ptr<const CompiledPattern>, CompileError> compilePattern(std::string_view patternText, std::string_view conditionText, PatternOptions options)
{
    auto compiled = std::make_shared<CompiledPattern>();
    compiled->patternText = std::string(patternText);
    compiled->conditionText = std::string(conditionText);
    compiled->options = options;
    auto syntax = PatternParser(compiled->patternText, options).parse();
    if (!syntax) {
        return std::unexpected(syntax.error());
    }
    compiled->syntax = std::move(*syntax);
    if (!isBlank(compiled->conditionText)) {
        const auto attached = PatternParser::attachExternalCondition(compiled->syntax, compiled->conditionText);
        if (!attached) {
            return std::unexpected(attached.error());
        }
    }
    ProgramCompiler compiler(*compiled);
    if (const auto compiledProgram = compiler.run(); !compiledProgram) {
        return std::unexpected(compiledProgram.error());
    }
    return std::shared_ptr<const CompiledPattern>(std::move(compiled));
}

ProgramCompiler::ProgramCompiler(CompiledPattern& output)
    : output(output)
    , syntax(output.syntax)
    , program(output.program)
{
}

std::expected<void, CompileError> ProgramCompiler::run()
{
    try {
        output.annotations.assign(syntax.nodes.size(), NodeAnnotation{});
        collectReachableNodes(syntax.root, true);
        declareVariables();
        buildConstraints();
        output.constraints.buildDependencyIndex(output.variables.size());
        emitNode(syntax.root);
        emit(Instruction{.opcode = Opcode::Accept}, syntax.root);
        program.captureSlotCount = 2 * (syntax.captureGroupCount + 1);
        assignMemoSlots();
        analyze();
        return {};
    } catch (const CompileFailure& failure) {
        return std::unexpected(failure.error);
    }
}

void ProgramCompiler::collectReachableNodes(NodeIndex index, bool mandatory)
{
    reachableNodes.emplace_back(index, mandatory);
    const PatternNode& node = syntax.node(index);
    switch (node.kind) {
    case PatternNodeKind::Sequence:
    case PatternNodeKind::Group:
    case PatternNodeKind::AtomicGroup:
        for (NodeIndex child : node.children) {
            collectReachableNodes(child, mandatory);
        }
        return;
    case PatternNodeKind::Alternation:
        for (NodeIndex child : node.children) {
            collectReachableNodes(child, false);
        }
        return;
    case PatternNodeKind::LookAround: {
        const bool positive = node.lookAround == LookAroundKind::PositiveLookAhead || node.lookAround == LookAroundKind::PositiveLookBehind;
        collectReachableNodes(node.children[0], mandatory && positive);
        return;
    }
    case PatternNodeKind::Repetition:
        collectReachableNodes(node.children[0], mandatory && alwaysRunsBodyAtLeastOnce(node.repetition));
        return;
    default:
        return;
    }
}

void ProgramCompiler::declareVariables()
{
    for (const auto& [index, mandatory] : reachableNodes) {
        const PatternNode& node = syntax.node(index);
        if (node.kind != PatternNodeKind::Repetition) {
            continue;
        }
        for (const RepetitionBound* bound : {&node.repetition.minimum, &node.repetition.maximum}) {
            if (bound->kind != RepetitionBound::Kind::Expression) {
                continue;
            }
            for (const std::string& name : bound->expression->variableNames()) {
                output.variables.declareNamed(name);
            }
        }
    }
    if (output.variables.size() > maximumVariableCount) {
        fail(ErrorSource::Pattern, 0, "too many variables: 64 at most");
    }
    for (const auto& [index, mandatory] : reachableNodes) {
        const PatternNode& node = syntax.node(index);
        if (node.kind == PatternNodeKind::BackReference) {
            usesBackReferences = true;
        }
        if (node.kind != PatternNodeKind::Condition) {
            continue;
        }
        usesVariables = true;
        const ExpressionTree& tree = syntax.conditions[node.conditionIndex];
        for (const ExpressionNode& expressionNode : tree.nodes) {
            if (expressionNode.kind == ExpressionNodeKind::Variable && !output.variables.find(expressionNode.variableName)) {
                fail(tree.source, expressionNode.sourceStart,
                    std::format("the variable `{0}` is not measured by any quantifier (for example a{{{0}}})", expressionNode.variableName));
            }
        }
    }
    usesVariables = usesVariables || output.variables.size() > 0;
}

VariableIndex ProgramCompiler::declareHiddenVariable(NodeIndex owner)
{
    if (output.variables.size() >= maximumVariableCount) {
        fail(ErrorSource::Pattern, syntax.node(owner).sourceStart, "too many variables: 64 at most (each quantifier with an expression uses one)");
    }
    return output.variables.declareHidden(std::string(output.textOf(owner)));
}

void ProgramCompiler::buildConstraints()
{
    for (const auto& [index, mandatory] : reachableNodes) {
        const PatternNodeKind kind = syntax.node(index).kind;
        if (kind == PatternNodeKind::Repetition) {
            buildRepetitionCount(index, mandatory);
        } else if (kind == PatternNodeKind::Condition) {
            buildConditionConstraints(index, mandatory);
        }
    }
}

void ProgramCompiler::buildRepetitionCount(NodeIndex index, bool mandatory)
{
    const PatternNode& node = syntax.node(index);
    CountSpecification count;
    std::vector<Constraint> created;
    if (node.repetition.exactForm) {
        resolveExactCount(index, node.repetition.minimum, count, created);
    } else {
        resolveRangeBound(index, node.repetition.minimum, true, count, created);
        resolveRangeBound(index, node.repetition.maximum, false, count, created);
    }
    if (count.constantMinimum > count.constantMaximum) {
        fail(ErrorSource::Pattern, node.sourceStart, "quantifier whose minimum is greater than its maximum");
    }
    output.annotations[index].countIndex = static_cast<std::uint32_t>(program.counts.size());
    program.counts.push_back(count);
    for (Constraint& constraint : created) {
        registerConstraint(index, std::move(constraint), mandatory);
    }
}

void ProgramCompiler::resolveExactCount(NodeIndex index, const RepetitionBound& bound, CountSpecification& count, std::vector<Constraint>& created)
{
    if (bound.kind == RepetitionBound::Kind::Constant) {
        count.constantMinimum = bound.constant;
        count.constantMaximum = bound.constant;
        return;
    }
    const ExpressionTree& tree = *bound.expression;
    if (tree.isConstant()) {
        const Integer value = evaluateConstantCount(tree);
        count.constantMinimum = value;
        count.constantMaximum = value;
        return;
    }
    if (tree.isSingleVariable()) {
        count.countVariable = *output.variables.find(tree.rootNode().variableName);
        return;
    }
    const VariableIndex hidden = declareHiddenVariable(index);
    count.countVariable = hidden;
    Constraint definition;
    definition.kind = ConstraintKind::CountDefinition;
    definition.expression = compileExpression(tree, tree.root);
    definition.countVariable = hidden;
    definition.equation = AffineForm::ofDefinition(hidden, tree, output.variables);
    definition.dependencies = definition.expression.dependencies() | maskOf(hidden);
    definition.description = tree.sourceText;
    created.push_back(std::move(definition));
}

void ProgramCompiler::resolveRangeBound(NodeIndex index, const RepetitionBound& bound, bool isMinimum, CountSpecification& count, std::vector<Constraint>& created)
{
    Integer& constantLimit = isMinimum ? count.constantMinimum : count.constantMaximum;
    if (bound.kind == RepetitionBound::Kind::Unbounded) {
        constantLimit = unboundedCount;
        return;
    }
    if (bound.kind == RepetitionBound::Kind::Constant) {
        constantLimit = bound.constant;
        return;
    }
    const ExpressionTree& tree = *bound.expression;
    if (tree.isConstant()) {
        constantLimit = evaluateConstantCount(tree);
        return;
    }
    if (count.countVariable == noVariable) {
        count.countVariable = declareHiddenVariable(index);
    }
    Constraint limit;
    limit.kind = isMinimum ? ConstraintKind::CountLowerBound : ConstraintKind::CountUpperBound;
    limit.expression = compileExpression(tree, tree.root);
    limit.countVariable = count.countVariable;
    limit.dependencies = limit.expression.dependencies() | maskOf(count.countVariable);
    limit.description = tree.sourceText;
    (isMinimum ? count.minimumExpression : count.maximumExpression) = static_cast<std::uint32_t>(program.boundExpressions.size());
    program.boundExpressions.push_back(limit.expression);
    created.push_back(std::move(limit));
}

void ProgramCompiler::buildConditionConstraints(NodeIndex index, bool mandatory)
{
    const ExpressionTree& tree = syntax.conditions[syntax.node(index).conditionIndex];
    for (ExpressionNodeIndex conjunct : tree.topLevelConjuncts()) {
        Constraint condition;
        condition.kind = ConstraintKind::Condition;
        condition.expression = compileExpression(tree, conjunct);
        condition.dependencies = condition.expression.dependencies();
        const ExpressionNode& conjunctNode = tree.node(conjunct);
        if (conjunctNode.kind == ExpressionNodeKind::Equal) {
            condition.equation = AffineForm::ofDifference(tree, conjunctNode.operands[0], conjunctNode.operands[1], output.variables);
        }
        condition.description = std::string(tree.textOf(conjunct));
        registerConstraint(index, std::move(condition), mandatory);
    }
}

void ProgramCompiler::registerConstraint(NodeIndex owner, Constraint constraint, bool mandatory)
{
    constraint.activeFromStart = mandatory && constraint.dependencies != 0;
    const bool activatedAtStart = constraint.activeFromStart;
    const ConstraintIndex added = output.constraints.add(std::move(constraint));
    if (!activatedAtStart) {
        output.annotations[owner].activatedConstraints.push_back(added);
    }
}

CompiledExpression ProgramCompiler::compileExpression(const ExpressionTree& tree, ExpressionNodeIndex root)
{
    auto compiled = CompiledExpression::compile(tree, root, output.variables);
    if (!compiled) {
        throw CompileFailure{compiled.error()};
    }
    return std::move(*compiled);
}

Integer ProgramCompiler::evaluateConstantCount(const ExpressionTree& tree)
{
    const EvaluationResult evaluated = compileExpression(tree, tree.root).evaluate(nullptr);
    if (!evaluated.isValid()) {
        fail(tree.source, tree.sourceOffset, std::format("repetition count cannot be computed: {}", Arithmetic::describe(evaluated.status)));
    }
    if (evaluated.value < 0) {
        fail(tree.source, tree.sourceOffset, "negative repetition count");
    }
    return evaluated.value;
}

void ProgramCompiler::emitNode(NodeIndex index)
{
    const PatternNode& node = syntax.node(index);
    switch (node.kind) {
    case PatternNodeKind::Empty:
        return;
    case PatternNodeKind::Literal:
        emitLiteral(index);
        return;
    case PatternNodeKind::ByteClass:
        emitByteSet(node.byteSet, index);
        return;
    case PatternNodeKind::Sequence:
        for (NodeIndex child : node.children) {
            emitNode(child);
        }
        return;
    case PatternNodeKind::Alternation:
        emitAlternation(index);
        return;
    case PatternNodeKind::Group:
        if (node.captureGroup != 0) {
            emit(Instruction{.opcode = Opcode::SaveCapture, .operand = 2 * node.captureGroup}, index);
        }
        emitNode(node.children[0]);
        if (node.captureGroup != 0) {
            emit(Instruction{.opcode = Opcode::SaveCapture, .operand = 2 * node.captureGroup + 1}, index);
        }
        return;
    case PatternNodeKind::Repetition:
        emitRepetition(index);
        return;
    case PatternNodeKind::BackReference:
        emit(Instruction{.opcode = Opcode::BackReference, .mode = static_cast<std::uint8_t>(node.caseInsensitive ? 1 : 0), .operand = node.captureGroup}, index);
        return;
    case PatternNodeKind::Anchor:
        emit(Instruction{.opcode = Opcode::AssertAnchor, .mode = static_cast<std::uint8_t>(node.anchor)}, index);
        return;
    case PatternNodeKind::LookAround: {
        const LookAroundKind kind = node.lookAround;
        const bool isLookBehind = kind == LookAroundKind::PositiveLookBehind || kind == LookAroundKind::NegativeLookBehind;
        std::uint32_t width = 0;
        if (isLookBehind) {
            const std::optional<std::size_t> maximum = maximumLengthOf(node.children[0]);
            if (!maximum || *maximum != minimumLengthOf(node.children[0]) || *maximum > std::numeric_limits<std::uint32_t>::max()) {
                fail(ErrorSource::Pattern, node.sourceStart, "a lookbehind (?<= or (?<! must have a fixed length");
            }
            width = static_cast<std::uint32_t>(*maximum);
        }
        emitSubMatch(index, static_cast<SubMatchKind>(kind), node.children[0], width);
        return;
    }
    case PatternNodeKind::AtomicGroup:
        emitSubMatch(index, SubMatchKind::Atomic, node.children[0], 0);
        return;
    case PatternNodeKind::Condition:
        emitActivations(index);
        return;
    }
}

void ProgramCompiler::emitLiteral(NodeIndex index)
{
    const PatternNode& node = syntax.node(index);
    const auto firstByte = static_cast<unsigned char>(node.literalBytes.front());
    if (node.literalBytes.size() == 1) {
        emitByteSet(node.caseInsensitive ? ByteSet::of(firstByte).withBothLetterCases() : ByteSet::of(firstByte), index);
        return;
    }
    if (node.caseInsensitive) {
        emit(Instruction{.opcode = Opcode::MatchLiteralIgnoringCase, .operand = internLiteral(lowercased(node.literalBytes))}, index);
        return;
    }
    emit(Instruction{.opcode = Opcode::MatchLiteral, .operand = internLiteral(node.literalBytes)}, index);
}

void ProgramCompiler::emitByteSet(const ByteSet& set, NodeIndex source)
{
    if (const auto single = set.onlyByte()) {
        emit(Instruction{.opcode = Opcode::MatchByte, .operand = *single}, source);
        return;
    }
    emit(Instruction{.opcode = Opcode::MatchByteSet, .operand = internByteSet(set)}, source);
}

void ProgramCompiler::emitAlternation(NodeIndex index)
{
    const PatternNode& node = syntax.node(index);
    ByteSet unitedBranches;
    const bool everyBranchIsSingleByte = std::ranges::all_of(node.children, [&](NodeIndex branch) {
        const auto branchSet = singleByteSetOf(branch);
        if (branchSet) {
            unitedBranches.addAll(*branchSet);
        }
        return branchSet.has_value();
    });
    if (everyBranchIsSingleByte) {
        emitByteSet(unitedBranches, index);
        return;
    }
    std::vector<std::uint32_t> jumpsToEnd;
    for (std::size_t branch = 0; branch < node.children.size(); ++branch) {
        const bool isLastBranch = branch + 1 == node.children.size();
        if (isLastBranch) {
            emitNode(node.children[branch]);
            break;
        }
        const std::uint32_t split = emit(Instruction{.opcode = Opcode::SplitPreferNext}, index);
        emitNode(node.children[branch]);
        jumpsToEnd.push_back(emit(Instruction{.opcode = Opcode::Jump}, index));
        program.instructions[split].target = here();
    }
    for (std::uint32_t jump : jumpsToEnd) {
        program.instructions[jump].target = here();
    }
}

void ProgramCompiler::emitRepetition(NodeIndex index)
{
    const PatternNode& node = syntax.node(index);
    emitActivations(index);
    const auto overridden = std::ranges::find(countOverrides, index, &std::pair<NodeIndex, std::uint32_t>::first);
    const std::uint32_t countIndex = overridden != countOverrides.end() ? overridden->second : *output.annotations[index].countIndex;
    const RepetitionMode mode = node.repetition.mode;
    const NodeIndex body = node.children[0];
    const auto modeFlag = static_cast<std::uint8_t>(mode);
    if (const auto set = singleByteSetOf(body)) {
        emit(Instruction{.opcode = Opcode::RepeatByteSet, .mode = modeFlag, .operand = internByteSet(*set), .countIndex = countIndex}, index);
        return;
    }
    if (auto literal = repeatableLiteralOf(body)) {
        emit(Instruction{.opcode = Opcode::RepeatLiteral,
                 .mode = modeFlag,
                 .operand = internLiteral(std::move(literal->bytes)),
                 .countIndex = countIndex,
                 .captureGroup = literal->captureGroup},
            index);
        return;
    }
    if (mode == RepetitionMode::Possessive) {
        const std::uint32_t begin = emit(Instruction{.opcode = Opcode::SubMatchBegin, .mode = static_cast<std::uint8_t>(SubMatchKind::Atomic)}, index);
        ++memoUnsafeDepth;
        emitLoop(index, body, countIndex, RepetitionMode::Greedy);
        emit(Instruction{.opcode = Opcode::SubMatchSucceed}, index);
        --memoUnsafeDepth;
        program.instructions[begin].target = here();
        return;
    }
    emitLoop(index, body, countIndex, mode);
}

void ProgramCompiler::emitLoop(NodeIndex owner, NodeIndex body, std::uint32_t countIndex, RepetitionMode mode)
{
    const CountSpecification count = program.counts[countIndex];
    const bool isClassic = count.countVariable == noVariable && !count.minimumExpression && !count.maximumExpression;
    const bool lazy = mode == RepetitionMode::Lazy;
    const bool rejectsEmptyIterations = isClassic && count.constantMinimum == 0;
    const std::optional<NodeIndex> tightenedRepetition = rejectsEmptyIterations && isNullable(body) ? optionalRepetitionWrapping(body) : std::nullopt;
    if (tightenedRepetition) {
        CountSpecification atLeastOnce = program.counts[*output.annotations[*tightenedRepetition].countIndex];
        atLeastOnce.constantMinimum = 1;
        countOverrides.emplace_back(*tightenedRepetition, static_cast<std::uint32_t>(program.counts.size()));
        program.counts.push_back(atLeastOnce);
    }
    const bool bodyIsNullable = isNullable(body) && !tightenedRepetition;
    if (isClassic && count.constantMinimum == 0 && count.constantMaximum == 1) {
        const std::uint32_t split = emit(Instruction{.opcode = lazy ? Opcode::SplitPreferTarget : Opcode::SplitPreferNext}, owner);
        if (bodyIsNullable) {
            const std::uint32_t progressRegister = program.progressRegisterCount++;
            ++memoUnsafeDepth;
            emit(Instruction{.opcode = Opcode::ProgressMark, .operand = progressRegister}, owner);
            emitNode(body);
            emit(Instruction{.opcode = Opcode::ProgressCheck, .operand = progressRegister}, owner);
            --memoUnsafeDepth;
        } else {
            emitNode(body);
        }
        program.instructions[split].target = here();
        return;
    }
    if (isClassic && count.constantMinimum == 0 && count.constantMaximum == unboundedCount) {
        const std::uint32_t head = emit(Instruction{.opcode = lazy ? Opcode::SplitPreferTarget : Opcode::SplitPreferNext}, owner);
        if (bodyIsNullable) {
            const std::uint32_t progressRegister = program.progressRegisterCount++;
            ++memoUnsafeDepth;
            emit(Instruction{.opcode = Opcode::ProgressMark, .operand = progressRegister}, owner);
            emitNode(body);
            emit(Instruction{.opcode = Opcode::ProgressCheck, .operand = progressRegister}, owner);
            --memoUnsafeDepth;
        } else {
            emitNode(body);
        }
        emit(Instruction{.opcode = Opcode::Jump, .target = head}, owner);
        program.instructions[head].target = here();
        return;
    }
    if (isClassic && count.constantMinimum == 1 && count.constantMaximum == unboundedCount && !bodyIsNullable) {
        const std::uint32_t head = here();
        emitNode(body);
        emit(Instruction{.opcode = lazy ? Opcode::SplitPreferNext : Opcode::SplitPreferTarget, .target = head}, owner);
        return;
    }
    const std::uint32_t loop = program.loopCount++;
    const auto modeFlag = static_cast<std::uint8_t>(mode);
    emit(Instruction{.opcode = Opcode::LoopStart, .operand = loop}, owner);
    const std::uint32_t check = emit(Instruction{.opcode = Opcode::LoopCheck, .mode = modeFlag, .operand = loop, .countIndex = countIndex}, owner);
    ++memoUnsafeDepth;
    emit(Instruction{.opcode = Opcode::LoopIterationBegin, .operand = loop}, owner);
    emitNode(body);
    emit(Instruction{.opcode = Opcode::LoopIterationEnd, .operand = loop, .countIndex = countIndex, .target = check}, owner);
    --memoUnsafeDepth;
    program.instructions[check].target = here();
    emit(Instruction{.opcode = Opcode::LoopExit, .operand = loop, .countIndex = countIndex}, owner);
}

void ProgramCompiler::emitSubMatch(NodeIndex owner, SubMatchKind kind, NodeIndex body, std::uint32_t lookBehindWidth)
{
    const std::uint32_t begin = emit(Instruction{.opcode = Opcode::SubMatchBegin, .mode = static_cast<std::uint8_t>(kind), .countIndex = lookBehindWidth}, owner);
    ++memoUnsafeDepth;
    emitNode(body);
    emit(Instruction{.opcode = Opcode::SubMatchSucceed}, owner);
    --memoUnsafeDepth;
    program.instructions[begin].target = here();
}

void ProgramCompiler::emitActivations(NodeIndex index)
{
    const std::vector<ConstraintIndex>& activated = output.annotations[index].activatedConstraints;
    if (activated.empty()) {
        return;
    }
    const auto offset = static_cast<std::uint32_t>(program.activations.size());
    program.activations.insert(program.activations.end(), activated.begin(), activated.end());
    emit(Instruction{.opcode = Opcode::ActivateConstraints, .operand = offset, .countIndex = static_cast<std::uint32_t>(activated.size())}, index);
}

std::uint32_t ProgramCompiler::emit(Instruction instruction, NodeIndex source)
{
    program.instructions.push_back(instruction);
    program.sourceNodes.push_back(source);
    instructionIsMemoUnsafe.push_back(memoUnsafeDepth > 0 ? 1 : 0);
    return static_cast<std::uint32_t>(program.instructions.size() - 1);
}

std::uint32_t ProgramCompiler::here() const
{
    return static_cast<std::uint32_t>(program.instructions.size());
}

std::uint32_t ProgramCompiler::internByteSet(const ByteSet& set)
{
    const auto existing = std::ranges::find(program.byteSets, set);
    if (existing != program.byteSets.end()) {
        return static_cast<std::uint32_t>(existing - program.byteSets.begin());
    }
    program.byteSets.push_back(set);
    return static_cast<std::uint32_t>(program.byteSets.size() - 1);
}

std::uint32_t ProgramCompiler::internLiteral(std::string literal)
{
    const auto existing = std::ranges::find(program.literals, literal);
    if (existing != program.literals.end()) {
        return static_cast<std::uint32_t>(existing - program.literals.begin());
    }
    program.literals.push_back(std::move(literal));
    return static_cast<std::uint32_t>(program.literals.size() - 1);
}

void ProgramCompiler::assignMemoSlots()
{
    program.memoSlots.assign(program.instructions.size(), noMemoSlot);
    program.memoizationAllowed = !usesVariables && !usesBackReferences;
    if (!program.memoizationAllowed) {
        return;
    }
    for (std::size_t pc = 0; pc < program.instructions.size(); ++pc) {
        const Opcode opcode = program.instructions[pc].opcode;
        if (!isMemoPoint(opcode) || instructionIsMemoUnsafe[pc] != 0) {
            continue;
        }
        program.memoSlots[pc] = program.memoSlotCount;
        const bool tracksContinuations = opcode == Opcode::RepeatByteSet || opcode == Opcode::RepeatLiteral;
        program.memoSlotCount += tracksContinuations ? 2 : 1;
    }
    program.memoizationAllowed = program.memoSlotCount > 0;
}

std::optional<NodeIndex> ProgramCompiler::optionalRepetitionWrapping(NodeIndex body) const
{
    NodeIndex current = body;
    while (syntax.node(current).kind == PatternNodeKind::Group) {
        current = syntax.node(current).children[0];
    }
    const PatternNode& node = syntax.node(current);
    if (node.kind != PatternNodeKind::Repetition) {
        return std::nullopt;
    }
    const CountSpecification& count = program.counts[*output.annotations[current].countIndex];
    const bool classicFromZero = count.countVariable == noVariable && !count.minimumExpression && !count.maximumExpression && count.constantMinimum == 0
        && count.constantMaximum > 0;
    if (!classicFromZero || isNullable(node.children[0])) {
        return std::nullopt;
    }
    return current;
}

std::optional<ByteSet> ProgramCompiler::singleByteSetOf(NodeIndex index) const
{
    const PatternNode& node = syntax.node(index);
    switch (node.kind) {
    case PatternNodeKind::ByteClass:
        return node.byteSet;
    case PatternNodeKind::Literal:
        if (node.literalBytes.size() != 1) {
            return std::nullopt;
        }
        return node.caseInsensitive ? ByteSet::of(static_cast<unsigned char>(node.literalBytes[0])).withBothLetterCases()
                                    : ByteSet::of(static_cast<unsigned char>(node.literalBytes[0]));
    case PatternNodeKind::Group:
        return node.captureGroup == 0 ? singleByteSetOf(node.children[0]) : std::nullopt;
    default:
        return std::nullopt;
    }
}

std::optional<ProgramCompiler::RepeatableLiteral> ProgramCompiler::repeatableLiteralOf(NodeIndex index) const
{
    const PatternNode& node = syntax.node(index);
    if (node.kind == PatternNodeKind::Literal && !node.caseInsensitive) {
        return RepeatableLiteral{node.literalBytes, 0};
    }
    if (node.kind != PatternNodeKind::Group) {
        return std::nullopt;
    }
    const PatternNode& inner = syntax.node(node.children[0]);
    if (inner.kind != PatternNodeKind::Literal || inner.caseInsensitive) {
        return std::nullopt;
    }
    return RepeatableLiteral{inner.literalBytes, node.captureGroup};
}

bool ProgramCompiler::isNullable(NodeIndex index) const
{
    return minimumLengthOf(index) == 0;
}

std::size_t ProgramCompiler::minimumLengthOf(NodeIndex index) const
{
    const PatternNode& node = syntax.node(index);
    switch (node.kind) {
    case PatternNodeKind::Literal:
        return node.literalBytes.size();
    case PatternNodeKind::ByteClass:
        return 1;
    case PatternNodeKind::Sequence: {
        std::size_t total = 0;
        for (NodeIndex child : node.children) {
            total = saturatingAdd(total, minimumLengthOf(child));
        }
        return total;
    }
    case PatternNodeKind::Alternation: {
        std::size_t shortest = saturatedLength;
        for (NodeIndex child : node.children) {
            shortest = std::min(shortest, minimumLengthOf(child));
        }
        return shortest;
    }
    case PatternNodeKind::Group:
    case PatternNodeKind::AtomicGroup:
        return minimumLengthOf(node.children[0]);
    case PatternNodeKind::Repetition: {
        const CountSpecification& count = program.counts[*output.annotations[index].countIndex];
        return saturatingMultiply(static_cast<std::size_t>(count.constantMinimum), minimumLengthOf(node.children[0]));
    }
    default:
        return 0;
    }
}

std::optional<std::size_t> ProgramCompiler::maximumLengthOf(NodeIndex index) const
{
    const PatternNode& node = syntax.node(index);
    switch (node.kind) {
    case PatternNodeKind::Literal:
        return node.literalBytes.size();
    case PatternNodeKind::ByteClass:
        return 1;
    case PatternNodeKind::Sequence: {
        std::optional<std::size_t> total = 0;
        for (NodeIndex child : node.children) {
            total = checkedAdd(total, maximumLengthOf(child));
        }
        return total;
    }
    case PatternNodeKind::Alternation: {
        std::size_t longest = 0;
        for (NodeIndex child : node.children) {
            const auto childMaximum = maximumLengthOf(child);
            if (!childMaximum) {
                return std::nullopt;
            }
            longest = std::max(longest, *childMaximum);
        }
        return longest;
    }
    case PatternNodeKind::Group:
    case PatternNodeKind::AtomicGroup:
        return maximumLengthOf(node.children[0]);
    case PatternNodeKind::Repetition: {
        const CountSpecification& count = program.counts[*output.annotations[index].countIndex];
        const auto bodyMaximum = maximumLengthOf(node.children[0]);
        if (count.countVariable != noVariable || count.constantMaximum == unboundedCount || !bodyMaximum) {
            return std::nullopt;
        }
        std::size_t product = 0;
        if (__builtin_mul_overflow(static_cast<std::size_t>(count.constantMaximum), *bodyMaximum, &product)) {
            return std::nullopt;
        }
        return product;
    }
    case PatternNodeKind::BackReference:
        return std::nullopt;
    default:
        return 0;
    }
}

ProgramCompiler::FirstBytes ProgramCompiler::firstBytesOf(NodeIndex index) const
{
    const PatternNode& node = syntax.node(index);
    switch (node.kind) {
    case PatternNodeKind::Literal: {
        const auto first = static_cast<unsigned char>(node.literalBytes.front());
        return FirstBytes{node.caseInsensitive ? ByteSet::of(first).withBothLetterCases() : ByteSet::of(first), false};
    }
    case PatternNodeKind::ByteClass:
        return FirstBytes{node.byteSet, false};
    case PatternNodeKind::Sequence: {
        FirstBytes accumulated{ByteSet{}, true};
        for (NodeIndex child : node.children) {
            const FirstBytes childFirst = firstBytesOf(child);
            accumulated.bytes.addAll(childFirst.bytes);
            if (!childFirst.nullable) {
                accumulated.nullable = false;
                break;
            }
        }
        return accumulated;
    }
    case PatternNodeKind::Alternation: {
        FirstBytes accumulated{ByteSet{}, false};
        for (NodeIndex child : node.children) {
            const FirstBytes childFirst = firstBytesOf(child);
            accumulated.bytes.addAll(childFirst.bytes);
            accumulated.nullable = accumulated.nullable || childFirst.nullable;
        }
        return accumulated;
    }
    case PatternNodeKind::Group:
    case PatternNodeKind::AtomicGroup:
        return firstBytesOf(node.children[0]);
    case PatternNodeKind::Repetition: {
        FirstBytes bodyFirst = firstBytesOf(node.children[0]);
        bodyFirst.nullable = bodyFirst.nullable || isNullable(index);
        return bodyFirst;
    }
    case PatternNodeKind::BackReference:
        return FirstBytes{ByteSet::everyByte(), true};
    default:
        return FirstBytes{ByteSet{}, true};
    }
}

void ProgramCompiler::flattenLeadingElements(NodeIndex index, std::vector<NodeIndex>& elements) const
{
    const PatternNode& node = syntax.node(index);
    if (node.kind == PatternNodeKind::Sequence) {
        for (NodeIndex child : node.children) {
            flattenLeadingElements(child, elements);
        }
        return;
    }
    if (node.kind == PatternNodeKind::Group) {
        flattenLeadingElements(node.children[0], elements);
        return;
    }
    elements.push_back(index);
}

void ProgramCompiler::analyze()
{
    for (const auto& [index, mandatory] : reachableNodes) {
        output.annotations[index].minimumLength = minimumLengthOf(index);
    }
    PatternAnalysis& analysis = output.analysis;
    analysis.minimumLength = minimumLengthOf(syntax.root);
    analysis.maximumLength = maximumLengthOf(syntax.root);
    const FirstBytes first = firstBytesOf(syntax.root);
    if (!first.nullable && !first.bytes.isEveryByte()) {
        analysis.firstBytes = first.bytes;
    }
    std::vector<NodeIndex> leading;
    flattenLeadingElements(syntax.root, leading);
    std::size_t cursor = 0;
    const auto skipZeroWidthConditions = [&] {
        while (cursor < leading.size() && (syntax.node(leading[cursor]).kind == PatternNodeKind::Condition || syntax.node(leading[cursor]).kind == PatternNodeKind::Empty)) {
            ++cursor;
        }
    };
    skipZeroWidthConditions();
    if (cursor < leading.size() && syntax.node(leading[cursor]).kind == PatternNodeKind::Anchor
        && syntax.node(leading[cursor]).anchor == AnchorKind::StartOfText) {
        analysis.anchoredAtTextStart = true;
        ++cursor;
        skipZeroWidthConditions();
    }
    if (cursor < leading.size()) {
        const PatternNode& firstElement = syntax.node(leading[cursor]);
        if (firstElement.kind == PatternNodeKind::Literal && !firstElement.caseInsensitive) {
            analysis.requiredPrefix = firstElement.literalBytes;
        }
    }
}

void ProgramCompiler::fail(ErrorSource source, std::size_t position, std::string message) const
{
    throw CompileFailure{CompileError(source, position, std::move(message))};
}

}
