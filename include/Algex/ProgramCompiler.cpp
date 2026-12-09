#include "Algex/ProgramCompiler.hpp"

#include "Algex/ExpressionTypeChecker.hpp"

#include <algorithm>
#include <ranges>
#include <format>
#include <limits>

namespace Algex {

namespace {

constexpr std::size_t saturatedLength = std::numeric_limits<std::size_t>::max();
constexpr std::uint8_t minimumInnerLiteralRarity = 30;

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

bool isRunRepetition(Opcode opcode)
{
    return opcode == Opcode::RepeatByteSet || opcode == Opcode::RepeatCodePointSet || opcode == Opcode::RepeatLiteral;
}

bool isMemoPoint(Opcode opcode)
{
    return opcode == Opcode::SplitPreferNext || opcode == Opcode::SplitPreferTarget || isRunRepetition(opcode) || opcode == Opcode::LoopCheck;
}

bool alwaysRunsBodyAtLeastOnce(const RepetitionSyntax& repetition)
{
    return repetition.minimum.kind == RepetitionBound::Kind::Constant && repetition.minimum.constant >= 1;
}

}

const Nfa* CompiledPattern::forwardNfa() const
{
    std::call_once(automataBuilt, [this] { buildAutomata(); });
    return forwardAutomaton ? &*forwardAutomaton : nullptr;
}

const Nfa* CompiledPattern::reverseNfa() const
{
    std::call_once(automataBuilt, [this] { buildAutomata(); });
    return reverseAutomaton ? &*reverseAutomaton : nullptr;
}

const Nfa* CompiledPattern::innerPrefixNfa() const
{
    std::call_once(innerPrefixAutomatonBuilt, [this] {
        if (analysis.innerLiteral) {
            innerPrefixAutomaton = buildSequenceNfa(*this, analysis.innerLiteral->prefixElements, NfaDirection::Reverse);
        }
    });
    return innerPrefixAutomaton ? &*innerPrefixAutomaton : nullptr;
}

void CompiledPattern::buildAutomata() const
{
    forwardAutomaton = buildNfa(*this, NfaDirection::Forward);
    if (forwardAutomaton) {
        reverseAutomaton = buildNfa(*this, NfaDirection::Reverse);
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
    compiled->diagnostics = analyzeConstraints(*compiled);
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
        checkExpressionTypes();
        buildConstraints();
        output.constraints.buildDependencyIndex(output.variables.size());
        computeSubroutineMinimumLengths();
        followingBytes.assign(syntax.nodes.size(), std::nullopt);
        assignFollowingBytes(syntax.root, calledGroups[0] != 0 ? FirstBytes{ByteSet::everyByte(), true} : FirstBytes{ByteSet{}, true});
        emitNode(syntax.root);
        emit(Instruction{.opcode = Opcode::Accept}, syntax.root);
        resolveSubroutineTargets();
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
    output.annotations[index].reachable = true;
    output.annotations[index].onMandatoryPath = mandatory;
    const PatternNode& node = syntax.node(index);
    switch (node.kind) {
    case PatternNodeKind::Sequence:
    case PatternNodeKind::Group:
    case PatternNodeKind::AtomicGroup:
    case PatternNodeKind::ListPop:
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

std::vector<std::uint32_t> ProgramCompiler::expressionsOf(NodeIndex index) const
{
    const PatternNode& node = syntax.node(index);
    switch (node.kind) {
    case PatternNodeKind::Condition:
    case PatternNodeKind::ExpressionReference:
        return {node.expressionIndex};
    case PatternNodeKind::Repetition: {
        std::vector<std::uint32_t> bounds;
        for (const RepetitionBound* bound : {&node.repetition.minimum, &node.repetition.maximum}) {
            if (bound->kind == RepetitionBound::Kind::Expression && std::ranges::find(bounds, bound->expressionIndex) == bounds.end()) {
                bounds.push_back(bound->expressionIndex);
            }
        }
        return bounds;
    }
    default:
        return {};
    }
}

void ProgramCompiler::declareVariables()
{
    std::vector<std::string> referencedNames;
    std::vector<std::string> quantifierNames;
    for (const auto& [index, mandatory] : reachableNodes) {
        const PatternNodeKind kind = syntax.node(index).kind;
        if (kind == PatternNodeKind::BackReference) {
            usesBackReferences = true;
        }
        if (kind == PatternNodeKind::SubroutineCall) {
            usesRecursion = true;
        }
        if (kind == PatternNodeKind::Condition || kind == PatternNodeKind::ExpressionReference) {
            usesVariables = true;
        }
        for (const std::uint32_t expression : expressionsOf(index)) {
            for (std::string& name : expressionTree(expression).variableNames()) {
                if (kind == PatternNodeKind::Repetition && std::ranges::find(quantifierNames, name) == quantifierNames.end()) {
                    quantifierNames.push_back(name);
                }
                if (std::ranges::find(referencedNames, name) == referencedNames.end()) {
                    referencedNames.push_back(std::move(name));
                }
            }
        }
    }
    const std::vector<std::string> listNames = collectListNames();
    declareCaptureVariables(referencedNames, listNames);
    for (const std::string& name : quantifierNames) {
        if (!output.variables.find(name)) {
            const bool isList = std::ranges::find(listNames, name) != listNames.end();
            output.variables.declareCount(name, isList ? VariableShape::List : VariableShape::Single);
        }
    }
    if (output.variables.size() > maximumVariableCount) {
        fail(ErrorSource::Pattern, 0, "too many variables: 64 at most");
    }
    requireDeclaredVariables();
    requirePoppedLists();
    usesVariables = usesVariables || output.variables.size() > 0;
}

void ProgramCompiler::requirePoppedLists()
{
    for (const auto& [index, mandatory] : reachableNodes) {
        const PatternNode& node = syntax.node(index);
        if (node.kind != PatternNodeKind::ListPop) {
            continue;
        }
        const std::string& name = node.referencedGroupName;
        const auto variable = output.variables.find(name);
        if (variable && output.variables.isList(*variable)) {
            continue;
        }
        const bool namesSingleValue = variable.has_value() || std::ranges::find(syntax.captureGroupNames, name) != syntax.captureGroupNames.end();
        fail(ErrorSource::Pattern, node.sourceStart,
            namesSingleValue ? std::format("(?<-{0}>...) pops a list, but `{0}` holds a single value: write (?<{0}[]>...) or a{{{0}[]}} to collect it", name)
                             : std::format("(?<-{0}>...) pops the list `{0}`, which nothing collects: write (?<{0}[]>...) or a{{{0}[]}}", name));
    }
}

std::vector<std::string> ProgramCompiler::collectListNames() const
{
    std::vector<std::string> listNames;
    const auto addName = [&](const std::string& name) {
        if (std::ranges::find(listNames, name) == listNames.end()) {
            listNames.push_back(name);
        }
    };
    for (const auto& [index, mandatory] : reachableNodes) {
        const PatternNode& node = syntax.node(index);
        if (node.kind == PatternNodeKind::Group && node.capturesIntoList) {
            addName(syntax.captureGroupNames[node.captureGroup]);
        }
        if (node.kind != PatternNodeKind::Repetition) {
            continue;
        }
        for (const RepetitionBound* bound : {&node.repetition.minimum, &node.repetition.maximum}) {
            if (bound->kind == RepetitionBound::Kind::Expression && expressionTree(bound->expressionIndex).isListDeclaration()) {
                if (!node.repetition.exactForm) {
                    fail(ErrorSource::Pattern, expressionTree(bound->expressionIndex).sourceOffset, "a list count must be written alone, in the exact form {c[]}");
                }
                addName(expressionTree(bound->expressionIndex).rootNode().variableName);
            }
        }
    }
    return listNames;
}

void ProgramCompiler::declareCaptureVariables(const std::vector<std::string>& referencedNames, const std::vector<std::string>& listNames)
{
    std::vector<NodeIndex> groupNodes(syntax.captureGroupCount + 1, noNode);
    for (const auto& [index, mandatory] : reachableNodes) {
        const PatternNode& node = syntax.node(index);
        if (node.kind == PatternNodeKind::Group && node.captureGroup != 0) {
            groupNodes[node.captureGroup] = index;
        }
    }
    for (std::uint32_t group = 1; group <= syntax.captureGroupCount; ++group) {
        const std::string& name = syntax.captureGroupNames[group];
        if (name.empty() || groupNodes[group] == noNode) {
            continue;
        }
        const PatternNode& groupNode = syntax.node(groupNodes[group]);
        const bool isList = std::ranges::find(listNames, name) != listNames.end();
        if (isList && !groupNode.capturesIntoList) {
            fail(ErrorSource::Pattern, groupNode.sourceStart, std::format("`{0}` is a list (declared with {0}[]): write this group (?<{0}[]>...)", name));
        }
        if (!isList && !groupNode.declaredConversion && std::ranges::find(referencedNames, name) == referencedNames.end()) {
            continue;
        }
        const CaptureConversion conversion = groupNode.declaredConversion ? *groupNode.declaredConversion : inferConversion(groupNodes[group]);
        output.variables.declareCapture(name, group, conversion, isList ? VariableShape::List : VariableShape::Single);
    }
}

void ProgramCompiler::requireDeclaredVariables()
{
    for (const auto& [index, mandatory] : reachableNodes) {
        for (const std::uint32_t expression : expressionsOf(index)) {
            const ExpressionTree& tree = expressionTree(expression);
            for (const ExpressionNode& expressionNode : tree.nodes) {
                const bool namesVariable = expressionNode.kind == ExpressionNodeKind::Variable || expressionNode.kind == ExpressionNodeKind::ListElement;
                if (namesVariable && !output.variables.find(expressionNode.variableName)) {
                    fail(tree.source, expressionNode.sourceStart,
                        std::format("the variable `{0}` is measured by no quantifier (such as a{{{0}}}) and read by no named group (such as (?<{0}>\\d+))",
                            expressionNode.variableName));
                }
            }
        }
    }
}

void ProgramCompiler::checkExpressionTypes()
{
    const ExpressionTypeChecker::VariableKindLookup lookup = [this](std::string_view name) -> std::optional<VariableTyping> {
        const auto variable = output.variables.find(name);
        if (!variable) {
            return std::nullopt;
        }
        return VariableTyping{output.variables.kindOf(*variable), output.variables.isList(*variable)};
    };
    for (const auto& [index, mandatory] : reachableNodes) {
        for (const std::uint32_t expression : expressionsOf(index)) {
            EmbeddedExpression& embedded = output.syntax.expressions[expression];
            if (embedded.role == ExpressionRole::RepetitionBound && embedded.tree.isListDeclaration()) {
                continue;
            }
            ExpectedValue expected = ExpectedValue::Condition;
            if (embedded.role == ExpressionRole::RepetitionBound) {
                expected = ExpectedValue::Integer;
            } else if (embedded.role == ExpressionRole::MatchedValue) {
                expected = ExpectedValue::IntegerOrText;
            }
            if (const auto checked = ExpressionTypeChecker::check(embedded.tree, expected, lookup); !checked) {
                throw CompileFailure{checked.error()};
            }
        }
    }
}

CaptureConversion ProgramCompiler::inferConversion(NodeIndex group) const
{
    const std::optional<ByteSet> consumed = consumableBytesOf(syntax.node(group).children[0]);
    if (!consumed || consumed->isEmpty()) {
        return CaptureConversion::Text;
    }
    const bool onlyDigits = !consumed->intersects(ByteSet::digits().complemented());
    return onlyDigits ? CaptureConversion::Decimal : CaptureConversion::Text;
}

std::optional<ByteSet> ProgramCompiler::consumableBytesOf(NodeIndex index) const
{
    const PatternNode& node = syntax.node(index);
    switch (node.kind) {
    case PatternNodeKind::Literal: {
        ByteSet bytes;
        for (const char character : node.literalBytes) {
            bytes.add(static_cast<unsigned char>(character));
        }
        return node.caseInsensitive ? bytes.withBothLetterCases() : bytes;
    }
    case PatternNodeKind::ByteClass:
        return node.byteSet;
    case PatternNodeKind::CodePointClass:
        return node.codePoints.encodedBytes();
    case PatternNodeKind::Sequence:
    case PatternNodeKind::Alternation:
    case PatternNodeKind::Group:
    case PatternNodeKind::AtomicGroup:
    case PatternNodeKind::ListPop:
    case PatternNodeKind::Repetition: {
        ByteSet united;
        for (NodeIndex child : node.children) {
            const auto childBytes = consumableBytesOf(child);
            if (!childBytes) {
                return std::nullopt;
            }
            united.addAll(*childBytes);
        }
        return united;
    }
    case PatternNodeKind::BackReference:
    case PatternNodeKind::ExpressionReference:
    case PatternNodeKind::SubroutineCall:
        return std::nullopt;
    default:
        return ByteSet{};
    }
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
    const RepetitionBound& minimum = node.repetition.minimum;
    if (node.repetition.exactForm && minimum.kind == RepetitionBound::Kind::Expression && expressionTree(minimum.expressionIndex).isListDeclaration()) {
        const ExpressionTree& declaration = expressionTree(minimum.expressionIndex);
        const std::string& name = declaration.rootNode().variableName;
        count.appendedList = *output.variables.find(name);
        if (output.variables.holdsText(count.appendedList)) {
            fail(ErrorSource::Pattern, declaration.sourceOffset,
                std::format("`{{{0}[]}}` appends a count, but the list `{0}` holds texts (its group does not read a number): use another list for the counts", name));
        }
    } else if (boundReadsLists(node.repetition.minimum) || boundReadsLists(node.repetition.maximum)) {
        resolveComputedBounds(node, count);
    } else if (node.repetition.exactForm) {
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

bool ProgramCompiler::boundReadsLists(const RepetitionBound& bound) const
{
    if (bound.kind != RepetitionBound::Kind::Expression) {
        return false;
    }
    return std::ranges::any_of(expressionTree(bound.expressionIndex).variableNames(), [this](const std::string& name) {
        const auto variable = output.variables.find(name);
        return variable && output.variables.isList(*variable);
    });
}

void ProgramCompiler::resolveComputedBounds(const PatternNode& node, CountSpecification& count)
{
    count.computedWhenReached = true;
    const auto resolve = [&](const RepetitionBound& bound, Integer& constantLimit, std::optional<std::uint32_t>& expressionSlot) {
        switch (bound.kind) {
        case RepetitionBound::Kind::Unbounded:
            constantLimit = unboundedCount;
            return;
        case RepetitionBound::Kind::Constant:
            constantLimit = bound.constant;
            return;
        case RepetitionBound::Kind::Expression: {
            const ExpressionTree& tree = expressionTree(bound.expressionIndex);
            expressionSlot = static_cast<std::uint32_t>(program.boundExpressions.size());
            program.boundExpressions.push_back(compileExpression(tree, tree.root));
            return;
        }
        }
    };
    resolve(node.repetition.minimum, count.constantMinimum, count.minimumExpression);
    if (node.repetition.exactForm) {
        count.maximumExpression = count.minimumExpression;
        count.constantMaximum = node.repetition.minimum.kind == RepetitionBound::Kind::Constant ? count.constantMinimum : unboundedCount;
        return;
    }
    resolve(node.repetition.maximum, count.constantMaximum, count.maximumExpression);
}

void ProgramCompiler::resolveExactCount(NodeIndex index, const RepetitionBound& bound, CountSpecification& count, std::vector<Constraint>& created)
{
    if (bound.kind == RepetitionBound::Kind::Constant) {
        count.constantMinimum = bound.constant;
        count.constantMaximum = bound.constant;
        return;
    }
    const ExpressionTree& tree = expressionTree(bound.expressionIndex);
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
    definition.definitions.push_back(VariableDefinition{hidden, definition.expression});
    definition.dependencies = definition.expression.dependencies() | maskOf(hidden);
    definition.description = tree.sourceText;
    if (definition.equation) {
        definition.linearFact = LinearFact{*definition.equation, LinearRelation::EqualToZero};
    }
    definition.position = syntax.node(index).sourceStart;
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
    const ExpressionTree& tree = expressionTree(bound.expressionIndex);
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
    limit.position = syntax.node(index).sourceStart;
    if (const auto expressionMinusCount = AffineForm::ofDefinition(count.countVariable, tree, output.variables)) {
        const auto oriented = isMinimum ? expressionMinusCount->negated() : std::optional<AffineForm>(*expressionMinusCount);
        if (oriented) {
            limit.linearFact = LinearFact{*oriented, LinearRelation::AtLeastZero};
        }
    }
    (isMinimum ? count.minimumExpression : count.maximumExpression) = static_cast<std::uint32_t>(program.boundExpressions.size());
    program.boundExpressions.push_back(limit.expression);
    created.push_back(std::move(limit));
}

void ProgramCompiler::buildConditionConstraints(NodeIndex index, bool mandatory)
{
    const ExpressionTree& tree = expressionTree(syntax.node(index).expressionIndex);
    for (ExpressionNodeIndex conjunct : tree.topLevelConjuncts()) {
        Constraint condition;
        condition.kind = ConstraintKind::Condition;
        condition.expression = compileExpression(tree, conjunct);
        condition.dependencies = condition.expression.dependencies();
        condition.listDependencies = condition.expression.listDependencies();
        const ExpressionNode& conjunctNode = tree.node(conjunct);
        if (conjunctNode.kind == ExpressionNodeKind::Equal) {
            condition.equation = AffineForm::ofDifference(tree, conjunctNode.operands[0], conjunctNode.operands[1], output.variables);
            addDefinitionIfSolvable(condition, tree, conjunctNode.operands[0], conjunctNode.operands[1]);
            addDefinitionIfSolvable(condition, tree, conjunctNode.operands[1], conjunctNode.operands[0]);
        }
        condition.description = std::string(tree.textOf(conjunct));
        condition.source = tree.source;
        condition.position = conjunctNode.sourceStart;
        if (!condition.readsLists()) {
            condition.linearFact = linearFactOf(tree, conjunct);
        }
        registerConstraint(index, std::move(condition), mandatory);
    }
}

std::optional<LinearFact> ProgramCompiler::linearFactOf(const ExpressionTree& tree, ExpressionNodeIndex conjunct) const
{
    const ExpressionNode& comparison = tree.node(conjunct);
    if (comparison.operands.size() != 2) {
        return std::nullopt;
    }
    const ExpressionNodeIndex left = comparison.operands[0];
    const ExpressionNodeIndex right = comparison.operands[1];
    const auto difference = [&](ExpressionNodeIndex minuend, ExpressionNodeIndex subtrahend, Integer shift) -> std::optional<AffineForm> {
        const auto form = AffineForm::ofDifference(tree, minuend, subtrahend, output.variables);
        return form ? form->shifted(shift) : std::nullopt;
    };
    std::optional<AffineForm> form;
    LinearRelation relation = LinearRelation::AtLeastZero;
    switch (comparison.kind) {
    case ExpressionNodeKind::Equal:
        form = difference(left, right, 0);
        relation = LinearRelation::EqualToZero;
        break;
    case ExpressionNodeKind::NotEqual:
        form = difference(left, right, 0);
        relation = LinearRelation::DifferentFromZero;
        break;
    case ExpressionNodeKind::Less:
        form = difference(right, left, -1);
        break;
    case ExpressionNodeKind::LessOrEqual:
        form = difference(right, left, 0);
        break;
    case ExpressionNodeKind::Greater:
        form = difference(left, right, -1);
        break;
    case ExpressionNodeKind::GreaterOrEqual:
        form = difference(left, right, 0);
        break;
    default:
        return std::nullopt;
    }
    if (!form) {
        return std::nullopt;
    }
    return LinearFact{*form, relation};
}

void ProgramCompiler::addDefinitionIfSolvable(Constraint& condition, const ExpressionTree& tree, ExpressionNodeIndex defined, ExpressionNodeIndex value)
{
    const ExpressionNode& definedNode = tree.node(defined);
    if (definedNode.kind != ExpressionNodeKind::Variable) {
        return;
    }
    const VariableIndex variable = *output.variables.find(definedNode.variableName);
    if (output.variables.isList(variable)) {
        return;
    }
    CompiledExpression definition = compileExpression(tree, value);
    if ((definition.dependencies() & maskOf(variable)) != 0 || condition.definitionOf(variable) != nullptr) {
        return;
    }
    condition.definitions.push_back(VariableDefinition{variable, std::move(definition)});
}

void ProgramCompiler::registerConstraint(NodeIndex owner, Constraint constraint, bool mandatory)
{
    constraint.activeFromStart = mandatory && constraint.dependencies != 0 && !constraint.readsLists();
    constraint.owner = owner;
    constraint.onMandatoryPath = mandatory;
    const bool activatedAtStart = constraint.activeFromStart;
    const ConstraintIndex added = output.constraints.add(std::move(constraint));
    if (!activatedAtStart) {
        output.annotations[owner].activatedConstraints.push_back(added);
    }
}

CompiledExpression ProgramCompiler::compileExpression(const ExpressionTree& tree, ExpressionNodeIndex root)
{
    auto compiled = CompiledExpression::compile(tree, root, output.variables, syntax.textInCodePoints);
    if (!compiled) {
        throw CompileFailure{compiled.error()};
    }
    return std::move(*compiled);
}

Integer ProgramCompiler::evaluateConstantCount(const ExpressionTree& tree)
{
    const EvaluationResult evaluated = compileExpression(tree, tree.root).evaluate(VariableValues{});
    if (!evaluated.isValid()) {
        fail(tree.source, tree.sourceOffset, std::format("repetition count cannot be computed: {}", Arithmetic::describe(evaluated.status)));
    }
    if (evaluated.value.isNegative()) {
        fail(tree.source, tree.sourceOffset, "negative repetition count");
    }
    return evaluated.value.saturatedInteger();
}

void ProgramCompiler::computeSubroutineMinimumLengths()
{
    calledGroups.assign(syntax.captureGroupCount + 1, 0);
    groupStartPcs.assign(syntax.captureGroupCount + 1, 0);
    subroutineMinimumLengths.assign(syntax.captureGroupCount + 1, saturatedLength);
    std::vector<NodeIndex> calledNodes(syntax.captureGroupCount + 1, noNode);
    calledNodes[0] = syntax.patternRoot;
    for (const auto& [index, mandatory] : reachableNodes) {
        const PatternNode& node = syntax.node(index);
        if (node.kind == PatternNodeKind::SubroutineCall) {
            calledGroups[node.captureGroup] = 1;
        } else if (node.kind == PatternNodeKind::Group && node.captureGroup != 0) {
            calledNodes[node.captureGroup] = index;
        }
    }
    for (std::uint32_t round = 0; round <= syntax.captureGroupCount + 1; ++round) {
        bool lowered = false;
        for (std::uint32_t group = 0; group <= syntax.captureGroupCount; ++group) {
            if (calledGroups[group] == 0) {
                continue;
            }
            const std::size_t length = minimumLengthOf(calledNodes[group]);
            if (length < subroutineMinimumLengths[group]) {
                subroutineMinimumLengths[group] = length;
                lowered = true;
            }
        }
        if (!lowered) {
            return;
        }
    }
}

void ProgramCompiler::emitNode(NodeIndex index)
{
    if (index == syntax.patternRoot && calledGroups[0] != 0 && !patternRootStarted) {
        patternRootStarted = true;
        groupStartPcs[0] = here();
        emitNode(index);
        emit(Instruction{.opcode = Opcode::ReturnIfCalled, .operand = 0}, index);
        return;
    }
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
    case PatternNodeKind::CodePointClass:
        emit(Instruction{.opcode = Opcode::MatchCodePointSet, .operand = internCodePointMatcher(node.codePoints)}, index);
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
        emitGroup(index);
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
        std::uint32_t lookBehindIndex = 0;
        if (isLookBehind) {
            const NodeIndex body = node.children[0];
            const std::optional<std::size_t> maximum = maximumLengthOf(body);
            if (!maximum) {
                fail(ErrorSource::Pattern, node.sourceStart, "a lookbehind (?<= or (?<! needs a bounded length: no *, + or {n,} inside");
            }
            const FirstBytes first = firstBytesOf(body);
            program.lookBehinds.push_back(LookBehindSpecification{minimumLengthOf(body), *maximum, first.nullable ? std::nullopt : std::optional<ByteSet>(first.bytes)});
            lookBehindIndex = static_cast<std::uint32_t>(program.lookBehinds.size() - 1);
        }
        emitSubMatch(index, static_cast<SubMatchKind>(kind), node.children[0], lookBehindIndex);
        return;
    }
    case PatternNodeKind::AtomicGroup:
        emitSubMatch(index, SubMatchKind::Atomic, node.children[0], 0);
        return;
    case PatternNodeKind::Condition:
        emitActivations(index);
        return;
    case PatternNodeKind::ExpressionReference:
        emitExpressionReference(index);
        return;
    case PatternNodeKind::SubroutineCall:
        emitSubroutineCall(index);
        return;
    case PatternNodeKind::ListPop:
        emitNode(node.children[0]);
        emit(Instruction{.opcode = Opcode::PopList, .target = *output.variables.find(node.referencedGroupName)}, index);
        return;
    }
}

void ProgramCompiler::emitSubroutineCall(NodeIndex index)
{
    subroutineCallPcs.push_back(emit(Instruction{.opcode = Opcode::CallSubroutine, .operand = syntax.node(index).captureGroup}, index));
}

void ProgramCompiler::resolveSubroutineTargets()
{
    for (const std::uint32_t pc : subroutineCallPcs) {
        Instruction& call = program.instructions[pc];
        call.target = groupStartPcs[call.operand];
    }
}

void ProgramCompiler::emitGroup(NodeIndex index)
{
    const PatternNode& node = syntax.node(index);
    if (node.captureGroup == 0) {
        emitNode(node.children[0]);
        return;
    }
    groupStartPcs[node.captureGroup] = here();
    emit(Instruction{.opcode = Opcode::SaveCapture, .operand = 2 * node.captureGroup}, index);
    emitNode(node.children[0]);
    emit(Instruction{.opcode = Opcode::SaveCapture, .operand = 2 * node.captureGroup + 1}, index);
    if (const auto variable = output.variables.variableOfCaptureGroup(node.captureGroup)) {
        emit(Instruction{.opcode = output.variables.isList(*variable) ? Opcode::AppendCapture : Opcode::BindCapture,
                 .mode = static_cast<std::uint8_t>(output.variables.conversionOf(*variable)),
                 .operand = node.captureGroup,
                 .target = *variable},
            index);
    }
    if (calledGroups[node.captureGroup] != 0) {
        emit(Instruction{.opcode = Opcode::ReturnIfCalled, .operand = node.captureGroup}, index);
    }
}

void ProgramCompiler::emitExpressionReference(NodeIndex index)
{
    const PatternNode& node = syntax.node(index);
    const ExpressionTree& tree = expressionTree(node.expressionIndex);
    program.valueExpressions.push_back(compileExpression(tree, tree.root));
    program.valueExpressionTexts.push_back(tree.sourceText);
    output.annotations[index].valueExpression = static_cast<std::uint32_t>(program.valueExpressions.size() - 1);
    emit(Instruction{.opcode = Opcode::MatchExpression,
             .mode = static_cast<std::uint8_t>(node.caseInsensitive ? 1 : 0),
             .operand = static_cast<std::uint32_t>(program.valueExpressions.size() - 1)},
        index);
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
        const auto runMode = static_cast<std::uint8_t>(continuationCannotStartWithin(index, *set) ? RepetitionMode::Possessive : mode);
        emit(Instruction{.opcode = Opcode::RepeatByteSet, .mode = runMode, .followingByte = onlyFollowingByte(index, false), .operand = internByteSet(*set), .countIndex = countIndex}, index);
        return;
    }
    if (const CodePointSet* codePoints = singleCodePointSetOf(body)) {
        const auto runMode = static_cast<std::uint8_t>(continuationCannotStartWithin(index, codePoints->leadBytes()) ? RepetitionMode::Possessive : mode);
        emit(Instruction{.opcode = Opcode::RepeatCodePointSet, .mode = runMode, .followingByte = onlyFollowingByte(index, true), .operand = internCodePointMatcher(*codePoints), .countIndex = countIndex}, index);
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

void ProgramCompiler::assignFollowingBytes(NodeIndex index, FirstBytes following)
{
    followingBytes[index] = following;
    const PatternNode& node = syntax.node(index);
    const FirstBytes unknown{ByteSet::everyByte(), true};
    switch (node.kind) {
    case PatternNodeKind::Sequence: {
        FirstBytes after = following;
        for (std::size_t child = node.children.size(); child-- > 0;) {
            assignFollowingBytes(node.children[child], after);
            const FirstBytes childFirst = firstBytesOf(node.children[child]);
            if (childFirst.nullable) {
                after.bytes.addAll(childFirst.bytes);
            } else {
                after = childFirst;
            }
        }
        return;
    }
    case PatternNodeKind::Alternation:
        for (const NodeIndex child : node.children) {
            assignFollowingBytes(child, following);
        }
        return;
    case PatternNodeKind::Group:
        assignFollowingBytes(node.children[0], node.captureGroup != 0 && calledGroups[node.captureGroup] != 0 ? unknown : following);
        return;
    case PatternNodeKind::AtomicGroup:
    case PatternNodeKind::ListPop:
        assignFollowingBytes(node.children[0], following);
        return;
    case PatternNodeKind::Repetition: {
        FirstBytes afterIteration = following;
        afterIteration.bytes.addAll(firstBytesOf(node.children[0]).bytes);
        assignFollowingBytes(node.children[0], afterIteration);
        return;
    }
    case PatternNodeKind::LookAround:
        assignFollowingBytes(node.children[0], unknown);
        return;
    default:
        return;
    }
}

std::int16_t ProgramCompiler::onlyFollowingByte(NodeIndex repetition, bool runOfCodePoints) const
{
    const std::optional<FirstBytes>& following = followingBytes[repetition];
    if (!following || following->nullable) {
        return -1;
    }
    const std::optional<unsigned char> only = following->bytes.onlyByte();
    if (!only || (runOfCodePoints && isUtf8ContinuationByte(*only))) {
        return -1;
    }
    return *only;
}

bool ProgramCompiler::continuationCannotStartWithin(NodeIndex repetition, const ByteSet& runStartBytes) const
{
    const std::optional<FirstBytes>& following = followingBytes[repetition];
    return following && !following->nullable && !following->bytes.intersects(runStartBytes);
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
            memoContextStack.push_back(MemoContextElement{MemoContextKind::MarkProgress, progressRegister});
            emit(Instruction{.opcode = Opcode::ProgressMark, .operand = progressRegister}, owner);
            emitNode(body);
            emit(Instruction{.opcode = Opcode::ProgressCheck, .operand = progressRegister}, owner);
            memoContextStack.pop_back();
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
            memoContextStack.push_back(MemoContextElement{MemoContextKind::MarkProgress, progressRegister});
            emit(Instruction{.opcode = Opcode::ProgressMark, .operand = progressRegister}, owner);
            emitNode(body);
            emit(Instruction{.opcode = Opcode::ProgressCheck, .operand = progressRegister}, owner);
            memoContextStack.pop_back();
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
    const std::uint32_t start = emit(Instruction{.opcode = Opcode::LoopStart, .operand = loop}, owner);
    const Integer counterSaturation = count.constantMaximum == unboundedCount ? count.constantMinimum : unboundedCount;
    memoContextStack.push_back(MemoContextElement{MemoContextKind::LoopCounter, loop, counterSaturation});
    const std::uint32_t check = emit(Instruction{.opcode = Opcode::LoopCheck, .mode = modeFlag, .operand = loop, .countIndex = countIndex}, owner);
    memoContextStack.push_back(MemoContextElement{MemoContextKind::IterationProgress, loop});
    emit(Instruction{.opcode = Opcode::LoopIterationBegin, .operand = loop}, owner);
    const std::uint32_t bodyStart = here();
    emitNode(body);
    const bool canOweEmptyIterations = bodyIsNullable && !rejectsEmptyIterations;
    const IdleIterationProfile idleIterations = canOweEmptyIterations ? idleIterationProfileOf(bodyStart, here()) : IdleIterationProfile{};
    const auto tracksIdleIterations = static_cast<std::uint8_t>(idleIterations.tracked ? 1 : 0);
    program.idleIterationProfiles.resize(program.loopCount);
    program.idleIterationProfiles[loop] = idleIterations;
    program.instructions[start].mode = tracksIdleIterations;
    emit(Instruction{.opcode = Opcode::LoopIterationEnd, .mode = tracksIdleIterations, .operand = loop, .countIndex = countIndex, .target = check}, owner);
    memoContextStack.pop_back();
    memoContextStack.pop_back();
    program.instructions[check].target = here();
    emit(Instruction{.opcode = Opcode::LoopExit, .operand = loop, .countIndex = countIndex}, owner);
}

IdleIterationProfile ProgramCompiler::idleIterationProfileOf(std::uint32_t bodyStart, std::uint32_t bodyEnd) const
{
    IdleIterationProfile profile{.tracked = true, .outcomesAreBounded = true};
    std::uint32_t firstGroup = std::numeric_limits<std::uint32_t>::max();
    std::uint32_t lastGroup = 0;
    const auto coverGroup = [&](std::uint32_t group) {
        firstGroup = std::min(firstGroup, group);
        lastGroup = std::max(lastGroup, group);
    };
    for (std::uint32_t pc = bodyStart; pc < bodyEnd; ++pc) {
        const Instruction& instruction = program.instructions[pc];
        switch (instruction.opcode) {
        case Opcode::SaveCapture:
            coverGroup(instruction.operand / 2);
            break;
        case Opcode::CallSubroutine:
        case Opcode::AppendCapture:
        case Opcode::PopList:
        case Opcode::BackReference:
            profile.outcomesAreBounded = false;
            break;
        case Opcode::RepeatByteSet:
        case Opcode::RepeatCodePointSet:
        case Opcode::RepeatLiteral:
        case Opcode::LoopExit:
            if (instruction.captureGroup != 0) {
                coverGroup(instruction.captureGroup);
            }
            if (program.counts[instruction.countIndex].appendedList != noVariable) {
                profile.outcomesAreBounded = false;
            }
            break;
        default:
            break;
        }
    }
    if (firstGroup <= lastGroup) {
        profile.firstCaptureSlot = 2 * firstGroup;
        profile.captureSlotCount = 2 * (lastGroup - firstGroup + 1);
    }
    return profile;
}

void ProgramCompiler::emitSubMatch(NodeIndex owner, SubMatchKind kind, NodeIndex body, std::uint32_t lookBehindIndex)
{
    const std::uint32_t begin = emit(Instruction{.opcode = Opcode::SubMatchBegin, .mode = static_cast<std::uint8_t>(kind), .operand = lookBehindIndex}, owner);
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
    program.memoContextOfInstruction.push_back(internMemoContext());
    return static_cast<std::uint32_t>(program.instructions.size() - 1);
}

std::uint32_t ProgramCompiler::internMemoContext()
{
    const auto existing = std::ranges::find(program.memoContexts, memoContextStack);
    if (existing != program.memoContexts.end()) {
        return static_cast<std::uint32_t>(existing - program.memoContexts.begin());
    }
    program.memoContexts.push_back(memoContextStack);
    return static_cast<std::uint32_t>(program.memoContexts.size() - 1);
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

std::uint32_t ProgramCompiler::internCodePointMatcher(const CodePointSet& set)
{
    const auto existing = std::ranges::find(program.codePointMatchers, set, &CodePointMatcher::members);
    if (existing != program.codePointMatchers.end()) {
        return static_cast<std::uint32_t>(existing - program.codePointMatchers.begin());
    }
    program.codePointMatchers.emplace_back(set);
    return static_cast<std::uint32_t>(program.codePointMatchers.size() - 1);
}

std::uint32_t ProgramCompiler::internLiteral(std::string literal)
{
    const auto [existing, inserted] = literalIndices.try_emplace(literal, static_cast<std::uint32_t>(program.literals.size()));
    if (inserted) {
        program.literals.push_back(std::move(literal));
    }
    return existing->second;
}

void ProgramCompiler::assignMemoSlots()
{
    program.memoSlots.assign(program.instructions.size(), noMemoSlot);
    program.memoizationAllowed = !usesVariables && !usesBackReferences && !usesRecursion;
    if (!program.memoizationAllowed) {
        return;
    }
    for (std::size_t pc = 0; pc < program.instructions.size(); ++pc) {
        const Opcode opcode = program.instructions[pc].opcode;
        if (!isMemoPoint(opcode) || instructionIsMemoUnsafe[pc] != 0) {
            continue;
        }
        const bool tracksContinuations = isRunRepetition(opcode);
        std::uint32_t& slotCount = program.memoContextOfInstruction[pc] == 0 ? program.memoSlotCount : program.contextualMemoSlotCount;
        program.memoSlots[pc] = slotCount;
        slotCount += tracksContinuations ? 2 : 1;
    }
    program.memoizationAllowed = program.memoSlotCount + program.contextualMemoSlotCount > 0;
}

std::optional<NodeIndex> ProgramCompiler::optionalRepetitionWrapping(NodeIndex body) const
{
    NodeIndex current = body;
    while (syntax.node(current).kind == PatternNodeKind::Group) {
        const std::uint32_t group = syntax.node(current).captureGroup;
        if (group != 0 && calledGroups[group] != 0) {
            return std::nullopt;
        }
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

const CodePointSet* ProgramCompiler::singleCodePointSetOf(NodeIndex index) const
{
    const PatternNode& node = syntax.node(index);
    if (node.kind == PatternNodeKind::CodePointClass) {
        return &node.codePoints;
    }
    if (node.kind == PatternNodeKind::Group && node.captureGroup == 0) {
        return singleCodePointSetOf(node.children[0]);
    }
    return nullptr;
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
    const bool groupHasSideEffects = node.captureGroup != 0
        && (output.variables.variableOfCaptureGroup(node.captureGroup).has_value() || (!calledGroups.empty() && calledGroups[node.captureGroup] != 0));
    if (groupHasSideEffects) {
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
    case PatternNodeKind::CodePointClass:
        return node.codePoints.shortestEncoding();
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
    case PatternNodeKind::ListPop:
        return minimumLengthOf(node.children[0]);
    case PatternNodeKind::Repetition: {
        const CountSpecification& count = program.counts[*output.annotations[index].countIndex];
        return saturatingMultiply(static_cast<std::size_t>(count.constantMinimum), minimumLengthOf(node.children[0]));
    }
    case PatternNodeKind::SubroutineCall:
        return subroutineMinimumLengths.empty() ? 0 : subroutineMinimumLengths[node.captureGroup];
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
    case PatternNodeKind::CodePointClass:
        return node.codePoints.longestEncoding();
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
    case PatternNodeKind::ListPop:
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
    case PatternNodeKind::ExpressionReference:
    case PatternNodeKind::SubroutineCall:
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
    case PatternNodeKind::CodePointClass:
        return FirstBytes{node.codePoints.leadBytes(), false};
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
    case PatternNodeKind::ListPop:
        return firstBytesOf(node.children[0]);
    case PatternNodeKind::Repetition: {
        FirstBytes bodyFirst = firstBytesOf(node.children[0]);
        bodyFirst.nullable = bodyFirst.nullable || isNullable(index);
        return bodyFirst;
    }
    case PatternNodeKind::BackReference:
    case PatternNodeKind::ExpressionReference:
    case PatternNodeKind::SubroutineCall:
        return FirstBytes{ByteSet::everyByte(), true};
    case PatternNodeKind::LookAround:
        if (node.lookAround == LookAroundKind::PositiveLookAhead) {
            if (const FirstBytes ahead = firstBytesOf(node.children[0]); !ahead.nullable) {
                return ahead;
            }
        }
        return FirstBytes{ByteSet{}, true};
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

bool ProgramCompiler::canRepeatMoreThanOnce(NodeIndex repetition) const
{
    const CountSpecification& count = program.counts[*output.annotations[repetition].countIndex];
    return count.constantMaximum > 1;
}

bool ProgramCompiler::containsChoice(NodeIndex index) const
{
    const PatternNode& node = syntax.node(index);
    if (node.kind == PatternNodeKind::Repetition || node.kind == PatternNodeKind::Alternation) {
        return true;
    }
    return std::ranges::any_of(node.children, [this](NodeIndex child) { return containsChoice(child); });
}

void ProgramCompiler::analyze()
{
    for (const auto& [index, mandatory] : reachableNodes) {
        output.annotations[index].minimumLength = minimumLengthOf(index);
        const PatternNode& node = syntax.node(index);
        if (node.kind == PatternNodeKind::Repetition && canRepeatMoreThanOnce(index) && containsChoice(node.children[0])) {
            output.analysis.hasAmbiguousLoops = true;
        }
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
        if (firstElement.kind == PatternNodeKind::Literal) {
            analysis.requiredPrefix = LiteralScanner(firstElement.literalBytes, firstElement.caseInsensitive);
        }
    }
    const LiteralFacts facts = literalFactsOf(syntax.root);
    if (facts.required.size() > analysis.requiredPrefix.size()) {
        analysis.requiredLiteral = LiteralScanner(facts.required, facts.ignoresCase);
    }
    if (analysis.requiredPrefix.isEmpty() && !analysis.anchoredAtTextStart) {
        analysis.innerLiteral = innerLiteralOf(leading);
    }
}

std::optional<InnerLiteral> ProgramCompiler::innerLiteralOf(const std::vector<NodeIndex>& elements) const
{
    std::optional<InnerLiteral> best;
    ByteSet prefixBytes;
    for (std::size_t index = 0; index < elements.size(); ++index) {
        const PatternNode& element = syntax.node(elements[index]);
        if (index > 0 && element.kind == PatternNodeKind::Literal) {
            LiteralScanner literal(element.literalBytes, element.caseInsensitive);
            const bool rareEnough = literal.rarity() >= minimumInnerLiteralRarity;
            if (rareEnough && !prefixBytes.intersects(literal.firstBytes()) && (!best || literal.rarity() > best->literal.rarity())) {
                std::size_t prefixMinimumLength = 0;
                for (std::size_t prefix = 0; prefix < index; ++prefix) {
                    prefixMinimumLength = saturatingAdd(prefixMinimumLength, minimumLengthOf(elements[prefix]));
                }
                best = InnerLiteral{std::move(literal), std::vector<NodeIndex>(elements.begin(), elements.begin() + static_cast<std::ptrdiff_t>(index)), prefixMinimumLength};
            }
        }
        const std::optional<ByteSet> consumed = consumableBytesOf(elements[index]);
        if (!consumed || element.kind == PatternNodeKind::LookAround) {
            break;
        }
        prefixBytes.addAll(*consumed);
    }
    return best;
}

namespace {

constexpr std::size_t longestTrackedLiteral = 64;

std::string firstBytesOfText(std::string_view text)
{
    return std::string(text.substr(0, longestTrackedLiteral));
}

std::string lastBytesOfText(std::string_view text)
{
    return std::string(text.substr(text.size() > longestTrackedLiteral ? text.size() - longestTrackedLiteral : 0));
}

std::string rarestOf(std::initializer_list<std::string_view> candidates, bool ignoresCase)
{
    std::string_view best;
    std::uint8_t bestRarity = 0;
    for (const std::string_view candidate : candidates) {
        if (candidate.empty()) {
            continue;
        }
        const std::uint8_t rarity = LiteralScanner(std::string(candidate), ignoresCase).rarity();
        if (best.empty() || rarity > bestRarity || (rarity == bestRarity && candidate.size() > best.size())) {
            best = candidate;
            bestRarity = rarity;
        }
    }
    return firstBytesOfText(best);
}

}

ProgramCompiler::LiteralFacts ProgramCompiler::foldedFacts(LiteralFacts facts)
{
    if (!facts.ignoresCase) {
        facts.ignoresCase = true;
        for (std::string* text : {&facts.text, &facts.prefix, &facts.suffix, &facts.required}) {
            *text = lowercased(std::move(*text));
        }
    }
    return facts;
}

ProgramCompiler::LiteralFacts ProgramCompiler::exactLiteralFacts(std::string text, bool ignoresCase)
{
    if (text.size() > longestTrackedLiteral) {
        return LiteralFacts{.ignoresCase = ignoresCase, .prefix = firstBytesOfText(text), .suffix = lastBytesOfText(text), .required = firstBytesOfText(text)};
    }
    return LiteralFacts{.exact = true, .ignoresCase = ignoresCase, .text = text, .prefix = text, .suffix = text, .required = text};
}

ProgramCompiler::LiteralFacts ProgramCompiler::literalFactsOf(NodeIndex index) const
{
    const PatternNode& node = syntax.node(index);
    switch (node.kind) {
    case PatternNodeKind::Group:
    case PatternNodeKind::AtomicGroup:
    case PatternNodeKind::ListPop:
        return literalFactsOf(node.children[0]);
    case PatternNodeKind::LookAround:
        return lookAroundLiteralFactsOf(node);
    case PatternNodeKind::Sequence:
        return sequenceLiteralFactsOf(node);
    case PatternNodeKind::Alternation:
        return alternationLiteralFactsOf(node);
    case PatternNodeKind::Repetition:
        return repetitionLiteralFactsOf(node);
    default:
        return leafLiteralFactsOf(node);
    }
}

ProgramCompiler::LiteralFacts ProgramCompiler::leafLiteralFactsOf(const PatternNode& node) const
{
    switch (node.kind) {
    case PatternNodeKind::Empty:
    case PatternNodeKind::Anchor:
    case PatternNodeKind::Condition:
        return exactLiteralFacts({});
    case PatternNodeKind::Literal:
        return node.caseInsensitive ? exactLiteralFacts(lowercased(node.literalBytes), true) : exactLiteralFacts(node.literalBytes);
    case PatternNodeKind::ByteClass:
        if (const auto only = node.byteSet.onlyByte()) {
            return exactLiteralFacts(std::string(1, static_cast<char>(*only)));
        }
        return {};
    case PatternNodeKind::CodePointClass:
        if (const auto only = node.codePoints.onlyCodePoint()) {
            return exactLiteralFacts(encodeUtf8(*only));
        }
        return {};
    default:
        return {};
    }
}

ProgramCompiler::LiteralFacts ProgramCompiler::lookAroundLiteralFactsOf(const PatternNode& node) const
{
    if (node.lookAround != LookAroundKind::PositiveLookAhead) {
        return exactLiteralFacts({});
    }
    const LiteralFacts inner = literalFactsOf(node.children[0]);
    return LiteralFacts{.ignoresCase = inner.ignoresCase, .required = inner.required};
}

ProgramCompiler::LiteralFacts ProgramCompiler::sequenceLiteralFactsOf(const PatternNode& node) const
{
    LiteralFacts combined = exactLiteralFacts({});
    for (const NodeIndex child : node.children) {
        LiteralFacts next = literalFactsOf(child);
        if (combined.ignoresCase != next.ignoresCase) {
            combined = foldedFacts(std::move(combined));
            next = foldedFacts(std::move(next));
        }
        const bool ignoresCase = combined.ignoresCase;
        if (combined.exact && next.exact) {
            combined = exactLiteralFacts(combined.text + next.text, ignoresCase);
            continue;
        }
        LiteralFacts joined{.ignoresCase = ignoresCase};
        joined.prefix = combined.exact ? firstBytesOfText(combined.text + next.prefix) : combined.prefix;
        joined.suffix = next.exact ? lastBytesOfText(combined.suffix + next.text) : next.suffix;
        joined.required = rarestOf({combined.required, next.required, combined.suffix + next.prefix, joined.prefix, joined.suffix}, ignoresCase);
        combined = std::move(joined);
    }
    return combined;
}

ProgramCompiler::LiteralFacts ProgramCompiler::alternationLiteralFactsOf(const PatternNode& node) const
{
    std::vector<LiteralFacts> branches;
    bool anyIgnoresCase = false;
    for (const NodeIndex child : node.children) {
        branches.push_back(literalFactsOf(child));
        anyIgnoresCase = anyIgnoresCase || branches.back().ignoresCase;
    }
    if (anyIgnoresCase) {
        for (LiteralFacts& branch : branches) {
            branch = foldedFacts(std::move(branch));
        }
    }
    if (std::ranges::all_of(branches, [&](const LiteralFacts& branch) { return branch.exact && branch.text == branches.front().text; })) {
        return branches.front();
    }
    LiteralFacts common{.ignoresCase = anyIgnoresCase, .prefix = branches.front().prefix, .suffix = branches.front().suffix};
    for (const LiteralFacts& branch : branches) {
        common.prefix.resize(static_cast<std::size_t>(std::ranges::mismatch(common.prefix, branch.prefix).in1 - common.prefix.begin()));
        const auto suffixMismatch = std::ranges::mismatch(common.suffix | std::views::reverse, branch.suffix | std::views::reverse).in1;
        common.suffix.erase(0, common.suffix.size() - static_cast<std::size_t>(suffixMismatch - (common.suffix | std::views::reverse).begin()));
    }
    common.required = rarestOf({common.prefix, common.suffix}, anyIgnoresCase);
    return common;
}

ProgramCompiler::LiteralFacts ProgramCompiler::repetitionLiteralFactsOf(const PatternNode& node) const
{
    const RepetitionSyntax& repetition = node.repetition;
    if (repetition.minimum.kind != RepetitionBound::Kind::Constant || repetition.minimum.constant < 1) {
        return {};
    }
    const LiteralFacts body = literalFactsOf(node.children[0]);
    const auto minimum = static_cast<std::size_t>(std::min<Integer>(repetition.minimum.constant, longestTrackedLiteral + 1));
    if (body.exact) {
        std::string repeated;
        for (std::size_t copy = 0; copy < minimum && repeated.size() <= longestTrackedLiteral; ++copy) {
            repeated += body.text;
        }
        const bool fixedCount = repetition.maximum.kind == RepetitionBound::Kind::Constant && repetition.maximum.constant == repetition.minimum.constant;
        if (fixedCount && repetition.minimum.constant <= static_cast<Integer>(longestTrackedLiteral)) {
            return exactLiteralFacts(repeated, body.ignoresCase);
        }
        return LiteralFacts{.ignoresCase = body.ignoresCase, .prefix = firstBytesOfText(repeated), .suffix = lastBytesOfText(repeated), .required = firstBytesOfText(repeated)};
    }
    return LiteralFacts{.ignoresCase = body.ignoresCase,
        .prefix = body.prefix,
        .suffix = body.suffix,
        .required = rarestOf({body.required, minimum >= 2 ? body.suffix + body.prefix : std::string()}, body.ignoresCase)};
}

void ProgramCompiler::fail(ErrorSource source, std::size_t position, std::string message) const
{
    throw CompileFailure{CompileError(source, position, std::move(message))};
}

}
