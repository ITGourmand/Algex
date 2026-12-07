#include "Algex/StaticAnalysis.hpp"

#include "Algex/Arithmetic.hpp"
#include "Algex/CompiledPattern.hpp"

#include <algorithm>
#include <format>
#include <numeric>

namespace Algex {

namespace {

constexpr std::size_t maximumSystemSize = 2000;
constexpr std::size_t maximumAnalyzedFacts = 160;
constexpr std::size_t maximumSolverCalls = 400;

struct SolverAbort {
};

Integer multiplied(Integer left, Integer right)
{
    Integer product = 0;
    if (!Arithmetic::multiplyWithoutOverflow(left, right, product)) {
        throw SolverAbort{};
    }
    return product;
}

Integer added(Integer left, Integer right)
{
    Integer sum = 0;
    if (!Arithmetic::addWithoutOverflow(left, right, sum)) {
        throw SolverAbort{};
    }
    return sum;
}

Integer magnitude(Integer value)
{
    Integer result = 0;
    if (Arithmetic::absolute(value, result) != EvaluationStatus::Valid) {
        throw SolverAbort{};
    }
    return result;
}

enum class ConstraintState : unsigned char {
    Open,
    AlwaysTrue,
    Violated,
};

ConstraintState normalize(LinearConstraint& constraint)
{
    Integer divisor = 0;
    for (const Integer coefficient : constraint.coefficients) {
        divisor = std::gcd(divisor, magnitude(coefficient));
    }
    if (divisor == 0) {
        const bool holds = constraint.isEquality ? constraint.constant == 0 : constraint.constant >= 0;
        return holds ? ConstraintState::AlwaysTrue : ConstraintState::Violated;
    }
    if (constraint.isEquality) {
        if (constraint.constant % divisor != 0) {
            return ConstraintState::Violated;
        }
        constraint.constant /= divisor;
    } else {
        Arithmetic::floorDivide(constraint.constant, divisor, constraint.constant);
    }
    for (Integer& coefficient : constraint.coefficients) {
        coefficient /= divisor;
    }
    return ConstraintState::Open;
}

LinearConstraint linearCombination(const LinearConstraint& first, Integer firstFactor, const LinearConstraint& second, Integer secondFactor, bool isEquality)
{
    LinearConstraint combined;
    combined.isEquality = isEquality;
    combined.coefficients.resize(first.coefficients.size());
    for (std::size_t variable = 0; variable < combined.coefficients.size(); ++variable) {
        combined.coefficients[variable] = added(multiplied(first.coefficients[variable], firstFactor), multiplied(second.coefficients[variable], secondFactor));
    }
    combined.constant = added(multiplied(first.constant, firstFactor), multiplied(second.constant, secondFactor));
    return combined;
}

bool eliminateOneEquality(std::vector<LinearConstraint>& system)
{
    std::size_t chosenEquality = system.size();
    std::size_t chosenVariable = 0;
    Integer smallestCoefficient = 0;
    for (std::size_t index = 0; index < system.size(); ++index) {
        if (!system[index].isEquality) {
            continue;
        }
        for (std::size_t variable = 0; variable < system[index].coefficients.size(); ++variable) {
            const Integer coefficient = magnitude(system[index].coefficients[variable]);
            if (coefficient != 0 && (smallestCoefficient == 0 || coefficient < smallestCoefficient)) {
                smallestCoefficient = coefficient;
                chosenEquality = index;
                chosenVariable = variable;
            }
        }
    }
    if (chosenEquality == system.size()) {
        return false;
    }
    const LinearConstraint equality = system[chosenEquality];
    system.erase(system.begin() + static_cast<std::ptrdiff_t>(chosenEquality));
    const Integer pivot = equality.coefficients[chosenVariable];
    const Integer pivotSign = pivot > 0 ? 1 : -1;
    for (LinearConstraint& constraint : system) {
        const Integer coefficient = constraint.coefficients[chosenVariable];
        if (coefficient == 0) {
            continue;
        }
        constraint = linearCombination(constraint, magnitude(pivot), equality, -multiplied(coefficient, pivotSign), constraint.isEquality);
    }
    return true;
}

bool eliminateOneVariable(std::vector<LinearConstraint>& system)
{
    const std::size_t variableCount = system.front().coefficients.size();
    std::size_t chosenVariable = variableCount;
    std::size_t cheapestProduct = 0;
    for (std::size_t variable = 0; variable < variableCount; ++variable) {
        std::size_t lower = 0;
        std::size_t upper = 0;
        for (const LinearConstraint& constraint : system) {
            lower += constraint.coefficients[variable] > 0 ? 1 : 0;
            upper += constraint.coefficients[variable] < 0 ? 1 : 0;
        }
        if (lower + upper == 0) {
            continue;
        }
        const std::size_t product = lower * upper;
        if (chosenVariable == variableCount || product < cheapestProduct) {
            chosenVariable = variable;
            cheapestProduct = product;
        }
    }
    if (chosenVariable == variableCount) {
        return false;
    }
    std::vector<LinearConstraint> lowerBounds;
    std::vector<LinearConstraint> upperBounds;
    std::vector<LinearConstraint> remaining;
    for (LinearConstraint& constraint : system) {
        const Integer coefficient = constraint.coefficients[chosenVariable];
        if (coefficient > 0) {
            lowerBounds.push_back(std::move(constraint));
        } else if (coefficient < 0) {
            upperBounds.push_back(std::move(constraint));
        } else {
            remaining.push_back(std::move(constraint));
        }
    }
    for (const LinearConstraint& lower : lowerBounds) {
        for (const LinearConstraint& upper : upperBounds) {
            remaining.push_back(linearCombination(lower, magnitude(upper.coefficients[chosenVariable]), upper, lower.coefficients[chosenVariable], false));
            if (remaining.size() > maximumSystemSize) {
                throw SolverAbort{};
            }
        }
    }
    system = std::move(remaining);
    return true;
}

}

Feasibility checkIntegerFeasibility(std::vector<LinearConstraint> system)
{
    try {
        for (;;) {
            std::vector<LinearConstraint> open;
            for (LinearConstraint& constraint : system) {
                switch (normalize(constraint)) {
                case ConstraintState::Violated:
                    return Feasibility::Infeasible;
                case ConstraintState::AlwaysTrue:
                    break;
                case ConstraintState::Open:
                    open.push_back(std::move(constraint));
                    break;
                }
            }
            system = std::move(open);
            if (system.empty()) {
                return Feasibility::Feasible;
            }
            if (eliminateOneEquality(system)) {
                continue;
            }
            if (!eliminateOneVariable(system)) {
                return Feasibility::Feasible;
            }
        }
    } catch (const SolverAbort&) {
        return Feasibility::Unknown;
    }
}

std::string Diagnostic::describe(std::string_view patternText, std::string_view conditionText) const
{
    return describeAtPosition(severity == DiagnosticSeverity::Warning ? "Warning" : "Note", source, position, message, patternText, conditionText);
}

namespace {

enum class FactOrigin : unsigned char {
    Condition,
    RepetitionRule,
    NaturalNumber,
};

struct Fact {
    LinearConstraint constraint;
    FactOrigin origin = FactOrigin::Condition;
    LinearRelation relation = LinearRelation::AtLeastZero;
    ConstraintIndex constraintIndex = noConstraint;
    VariableIndex naturalVariable = noVariable;
    NodeIndex owner = noNode;
    bool mandatory = false;
    ErrorSource source = ErrorSource::Pattern;
    std::size_t position = 0;
};

struct MeasurementSite {
    VariableIndex variable = noVariable;
    NodeIndex node = noNode;
    bool mandatory = false;
};

struct NodeContext {
    bool insideNegativeLookAround = false;
    std::vector<NodeIndex> enclosingLoops;
};

class ConstraintAnalyzer {
public:
    explicit ConstraintAnalyzer(const CompiledPattern& pattern)
        : pattern(pattern)
        , variableCount(pattern.variables.size())
        , contexts(pattern.syntax.nodes.size())
    {
    }

    std::vector<Diagnostic> run()
    {
        walk(pattern.syntax.root, NodeContext{});
        collectFacts();
        collectMeasurementSites();
        if (facts.size() <= maximumAnalyzedFacts) {
            const bool globallyFeasible = reportGlobalContradiction();
            if (globallyFeasible) {
                reportImpossibleParts();
                reportRedundantConditions();
            }
        }
        reportUnmeasuredVariables();
        reportValuesReadTooLate();
        std::ranges::stable_sort(diagnostics, [](const Diagnostic& left, const Diagnostic& right) {
            return std::pair{left.source, left.position} < std::pair{right.source, right.position};
        });
        return std::move(diagnostics);
    }

private:
    void walk(NodeIndex index, NodeContext context)
    {
        contexts[index] = context;
        const PatternNode& node = pattern.syntax.node(index);
        if (node.kind == PatternNodeKind::SubroutineCall) {
            usesRecursion = true;
        }
        if (node.kind == PatternNodeKind::LookAround
            && (node.lookAround == LookAroundKind::NegativeLookAhead || node.lookAround == LookAroundKind::NegativeLookBehind)) {
            context.insideNegativeLookAround = true;
        }
        if (node.kind == PatternNodeKind::Repetition && canRepeat(index)) {
            context.enclosingLoops.push_back(index);
        }
        for (NodeIndex child : node.children) {
            walk(child, context);
        }
    }

    [[nodiscard]] bool canRepeat(NodeIndex repetition) const
    {
        const CountSpecification& count = countOf(repetition);
        return count.constantMaximum > 1 || count.countVariable != noVariable || count.computedWhenReached || count.appendedList != noVariable;
    }

    [[nodiscard]] const CountSpecification& countOf(NodeIndex repetition) const
    {
        return pattern.program.counts[*pattern.annotations[repetition].countIndex];
    }

    LinearConstraint denseConstraint(const AffineForm& form, bool isEquality) const
    {
        LinearConstraint constraint;
        constraint.coefficients.assign(variableCount, 0);
        for (const AffineForm::Term& term : form.terms()) {
            constraint.coefficients[term.variable] = term.coefficient;
        }
        constraint.constant = form.constantTerm();
        constraint.isEquality = isEquality;
        return constraint;
    }

    void collectFacts()
    {
        for (ConstraintIndex index = 0; index < pattern.constraints.size(); ++index) {
            const Constraint& constraint = pattern.constraints.at(index);
            if (!constraint.linearFact || constraint.readsLists()) {
                continue;
            }
            Fact fact;
            fact.constraint = denseConstraint(constraint.linearFact->form, constraint.linearFact->relation == LinearRelation::EqualToZero);
            fact.origin = constraint.kind == ConstraintKind::Condition ? FactOrigin::Condition : FactOrigin::RepetitionRule;
            fact.relation = constraint.linearFact->relation;
            fact.constraintIndex = index;
            fact.owner = constraint.owner;
            fact.mandatory = constraint.onMandatoryPath;
            fact.source = constraint.source;
            fact.position = constraint.position;
            facts.push_back(std::move(fact));
        }
        for (const auto& [repetition, countIndex] : repetitionCounts()) {
            const CountSpecification& count = pattern.program.counts[countIndex];
            if (count.countVariable == noVariable) {
                continue;
            }
            const auto addWindow = [&](Integer coefficient, Integer constant) {
                Fact window;
                window.constraint.coefficients.assign(variableCount, 0);
                window.constraint.coefficients[count.countVariable] = coefficient;
                window.constraint.constant = constant;
                window.origin = FactOrigin::RepetitionRule;
                window.owner = repetition;
                window.mandatory = pattern.annotations[repetition].onMandatoryPath;
                window.position = pattern.syntax.node(repetition).sourceStart;
                facts.push_back(std::move(window));
            };
            if (count.constantMinimum > 0) {
                addWindow(1, -count.constantMinimum);
            }
            if (count.constantMaximum != unboundedCount) {
                addWindow(-1, count.constantMaximum);
            }
        }
        for (VariableIndex variable = 0; variable < variableCount; ++variable) {
            if (!pattern.variables.isNatural(variable) || pattern.variables.isList(variable)) {
                continue;
            }
            Fact natural;
            natural.constraint.coefficients.assign(variableCount, 0);
            natural.constraint.coefficients[variable] = 1;
            natural.origin = FactOrigin::NaturalNumber;
            natural.naturalVariable = variable;
            natural.mandatory = true;
            facts.push_back(std::move(natural));
        }
    }

    [[nodiscard]] std::vector<std::pair<NodeIndex, std::uint32_t>> repetitionCounts() const
    {
        std::vector<std::pair<NodeIndex, std::uint32_t>> counts;
        for (NodeIndex index = 0; index < pattern.syntax.nodes.size(); ++index) {
            const NodeAnnotation& annotation = pattern.annotations[index];
            if (annotation.reachable && annotation.countIndex && pattern.syntax.node(index).kind == PatternNodeKind::Repetition) {
                counts.emplace_back(index, *annotation.countIndex);
            }
        }
        return counts;
    }

    void collectMeasurementSites()
    {
        for (NodeIndex index = 0; index < pattern.syntax.nodes.size(); ++index) {
            const NodeAnnotation& annotation = pattern.annotations[index];
            if (!annotation.reachable || contexts[index].insideNegativeLookAround) {
                continue;
            }
            const PatternNode& node = pattern.syntax.node(index);
            if (node.kind == PatternNodeKind::Repetition && countOf(index).countVariable != noVariable) {
                sites.push_back(MeasurementSite{countOf(index).countVariable, index, annotation.onMandatoryPath});
            }
            if (node.kind == PatternNodeKind::Group && node.captureGroup != 0) {
                const auto variable = pattern.variables.variableOfCaptureGroup(node.captureGroup);
                if (variable && !pattern.variables.isList(*variable)) {
                    sites.push_back(MeasurementSite{*variable, index, annotation.onMandatoryPath});
                }
            }
        }
        for (ConstraintIndex index = 0; index < pattern.constraints.size(); ++index) {
            const Constraint& constraint = pattern.constraints.at(index);
            if (constraint.kind != ConstraintKind::CountDefinition || constraint.owner == noNode || contexts[constraint.owner].insideNegativeLookAround) {
                continue;
            }
            for (VariableIndex variable = 0; variable < variableCount; ++variable) {
                const bool deducedHere = (constraint.equation && constraint.equation->mentions(variable)) || constraint.definitionOf(variable) != nullptr;
                if (deducedHere && !pattern.variables.isHidden(variable)) {
                    sites.push_back(MeasurementSite{variable, constraint.owner, constraint.onMandatoryPath});
                }
            }
        }
    }

    [[nodiscard]] Feasibility feasibilityOf(const std::vector<std::size_t>& indices, const std::vector<LinearConstraint>& extra = {}) const
    {
        if (++solverCalls > maximumSolverCalls) {
            return Feasibility::Unknown;
        }
        std::vector<LinearConstraint> system;
        for (const std::size_t index : indices) {
            system.push_back(facts[index].constraint);
        }
        system.insert(system.end(), extra.begin(), extra.end());
        return checkIntegerFeasibility(std::move(system));
    }

    [[nodiscard]] std::vector<std::size_t> minimalContradiction(std::vector<std::size_t> indices, const std::vector<LinearConstraint>& extra = {}) const
    {
        for (std::size_t position = 0; position < indices.size();) {
            std::vector<std::size_t> without = indices;
            without.erase(without.begin() + static_cast<std::ptrdiff_t>(position));
            if (feasibilityOf(without, extra) == Feasibility::Infeasible) {
                indices = std::move(without);
            } else {
                ++position;
            }
        }
        return indices;
    }

    [[nodiscard]] std::vector<std::size_t> mandatoryFacts(std::size_t excluded = static_cast<std::size_t>(-1)) const
    {
        std::vector<std::size_t> indices;
        for (std::size_t index = 0; index < facts.size(); ++index) {
            if (facts[index].mandatory && facts[index].relation != LinearRelation::DifferentFromZero && index != excluded) {
                indices.push_back(index);
            }
        }
        return indices;
    }

    [[nodiscard]] std::string labelOf(const Fact& fact) const
    {
        if (fact.origin == FactOrigin::Condition) {
            return std::format("`{}`", pattern.constraints.at(fact.constraintIndex).description);
        }
        return std::format("`{}`", pattern.textOf(fact.owner));
    }

    [[nodiscard]] static std::string joinedList(const std::vector<std::string>& items)
    {
        std::string joined;
        for (std::size_t index = 0; index < items.size(); ++index) {
            joined += index == 0 ? "" : (index + 1 == items.size() ? " and " : ", ");
            joined += items[index];
        }
        return joined;
    }

    [[nodiscard]] std::string naturalNumbersNote(const std::vector<std::size_t>& core) const
    {
        std::vector<std::string> names;
        for (const std::size_t index : core) {
            if (facts[index].origin == FactOrigin::NaturalNumber && !pattern.variables.isHidden(facts[index].naturalVariable)) {
                names.push_back(pattern.variables.nameOf(facts[index].naturalVariable));
            }
        }
        if (names.empty()) {
            return {};
        }
        return std::format("{} {} natural number{}", joinedList(names), names.size() == 1 ? "is a" : "are", names.size() == 1 ? "" : "s");
    }

    [[nodiscard]] std::vector<std::string> labelsOf(const std::vector<std::size_t>& core) const
    {
        std::vector<std::string> labels;
        for (const std::size_t index : core) {
            if (facts[index].origin == FactOrigin::NaturalNumber) {
                continue;
            }
            const std::string label = labelOf(facts[index]);
            if (std::ranges::find(labels, label) == labels.end()) {
                labels.push_back(label);
            }
        }
        return labels;
    }

    [[nodiscard]] std::string describeContradiction(const std::vector<std::size_t>& core) const
    {
        const std::vector<std::string> labels = labelsOf(core);
        const std::string natural = naturalNumbersNote(core);
        const std::string claim = labels.size() == 1 ? std::format("{} can never hold", labels.front()) : std::format("{} contradict each other", joinedList(labels));
        return natural.empty() ? claim : std::format("{} ({})", claim, natural);
    }

    [[nodiscard]] const Fact& firstLabelledFact(const std::vector<std::size_t>& core) const
    {
        const Fact* first = nullptr;
        for (const std::size_t index : core) {
            const Fact& fact = facts[index];
            if (fact.origin == FactOrigin::NaturalNumber) {
                continue;
            }
            if (first == nullptr || std::pair{fact.source, fact.position} < std::pair{first->source, first->position}) {
                first = &fact;
            }
        }
        return first != nullptr ? *first : facts[core.front()];
    }

    void warn(ErrorSource source, std::size_t position, std::string message)
    {
        diagnostics.push_back(Diagnostic{DiagnosticSeverity::Warning, source, position, std::move(message)});
    }

    bool reportGlobalContradiction()
    {
        for (const Fact& fact : facts) {
            const bool constantDifference = fact.relation == LinearRelation::DifferentFromZero && fact.mandatory
                && std::ranges::all_of(fact.constraint.coefficients, [](Integer coefficient) { return coefficient == 0; });
            if (constantDifference && fact.constraint.constant == 0) {
                warn(fact.source, fact.position, std::format("{} can never hold: no text can match", labelOf(fact)));
                return false;
            }
        }
        const std::vector<std::size_t> mandatory = mandatoryFacts();
        if (feasibilityOf(mandatory) != Feasibility::Infeasible) {
            return true;
        }
        const std::vector<std::size_t> core = minimalContradiction(mandatory);
        const Fact& anchor = firstLabelledFact(core);
        warn(anchor.source, anchor.position, std::format("{}: no text can match", describeContradiction(core)));
        return false;
    }

    void reportImpossibleParts()
    {
        const std::vector<std::size_t> mandatory = mandatoryFacts();
        std::vector<NodeIndex> owners;
        for (const Fact& fact : facts) {
            if (!fact.mandatory && fact.relation != LinearRelation::DifferentFromZero && std::ranges::find(owners, fact.owner) == owners.end()) {
                owners.push_back(fact.owner);
            }
        }
        for (const NodeIndex owner : owners) {
            std::vector<std::size_t> indices = mandatory;
            for (std::size_t index = 0; index < facts.size(); ++index) {
                if (!facts[index].mandatory && facts[index].owner == owner && facts[index].relation != LinearRelation::DifferentFromZero) {
                    indices.push_back(index);
                }
            }
            if (feasibilityOf(indices) != Feasibility::Infeasible) {
                continue;
            }
            const std::vector<std::size_t> core = minimalContradiction(indices);
            const Fact& anchor = firstLabelledFact(core);
            warn(anchor.source, anchor.position, std::format("{}: this part of the pattern can never match", describeContradiction(core)));
        }
    }

    [[nodiscard]] std::vector<std::vector<LinearConstraint>> negationsOf(const Fact& fact) const
    {
        LinearConstraint negated = fact.constraint;
        for (Integer& coefficient : negated.coefficients) {
            coefficient = -coefficient;
        }
        negated.constant = -fact.constraint.constant;
        negated.isEquality = false;
        switch (fact.relation) {
        case LinearRelation::AtLeastZero:
            negated.constant -= 1;
            return {{negated}};
        case LinearRelation::EqualToZero: {
            LinearConstraint above = fact.constraint;
            above.isEquality = false;
            above.constant -= 1;
            negated.constant -= 1;
            return {{above}, {negated}};
        }
        case LinearRelation::DifferentFromZero: {
            LinearConstraint equal = fact.constraint;
            equal.isEquality = true;
            return {{equal}};
        }
        }
        return {};
    }

    void reportRedundantConditions()
    {
        std::vector<std::size_t> conditions;
        for (std::size_t index = 0; index < facts.size(); ++index) {
            if (facts[index].origin == FactOrigin::Condition && facts[index].mandatory) {
                conditions.push_back(index);
            }
        }
        std::ranges::sort(conditions, [this](std::size_t left, std::size_t right) {
            return std::pair{facts[left].source, facts[left].position} > std::pair{facts[right].source, facts[right].position};
        });
        std::vector<std::size_t> redundant;
        const VariableMask known = variablesKnownOnEveryPath();
        for (const std::size_t index : conditions) {
            const Fact& fact = facts[index];
            if ((pattern.constraints.at(fact.constraintIndex).dependencies & ~known) != 0) {
                continue;
            }
            std::vector<std::size_t> others = mandatoryFacts(index);
            std::erase_if(others, [&](std::size_t other) { return std::ranges::find(redundant, other) != redundant.end(); });
            std::vector<std::size_t> reasons;
            bool implied = true;
            for (const std::vector<LinearConstraint>& negation : negationsOf(fact)) {
                if (feasibilityOf(others, negation) != Feasibility::Infeasible) {
                    implied = false;
                    break;
                }
                for (const std::size_t reason : minimalContradiction(others, negation)) {
                    if (std::ranges::find(reasons, reason) == reasons.end()) {
                        reasons.push_back(reason);
                    }
                }
            }
            if (!implied) {
                continue;
            }
            redundant.push_back(index);
            const std::vector<std::string> labels = labelsOf(reasons);
            const std::string natural = naturalNumbersNote(reasons);
            std::string reason;
            if (!labels.empty()) {
                reason = std::format(" given {}", joinedList(labels));
            }
            if (!natural.empty()) {
                reason += std::format(" ({})", natural);
            }
            diagnostics.push_back(Diagnostic{DiagnosticSeverity::Note, fact.source, fact.position, std::format("{} always holds{}", labelOf(fact), reason)});
        }
    }

    [[nodiscard]] VariableMask measuredOnEveryPath(NodeIndex index) const
    {
        const PatternNode& node = pattern.syntax.node(index);
        VariableMask measured = 0;
        switch (node.kind) {
        case PatternNodeKind::Sequence:
        case PatternNodeKind::AtomicGroup:
        case PatternNodeKind::ListPop:
            for (NodeIndex child : node.children) {
                measured |= measuredOnEveryPath(child);
            }
            return measured;
        case PatternNodeKind::Group: {
            measured = measuredOnEveryPath(node.children[0]);
            const auto variable = node.captureGroup != 0 ? pattern.variables.variableOfCaptureGroup(node.captureGroup) : std::nullopt;
            if (variable && !pattern.variables.isList(*variable)) {
                measured |= maskOf(*variable);
            }
            return measured;
        }
        case PatternNodeKind::Alternation:
            measured = ~VariableMask{0};
            for (NodeIndex child : node.children) {
                measured &= measuredOnEveryPath(child);
            }
            return measured;
        case PatternNodeKind::Repetition: {
            const CountSpecification& count = countOf(index);
            if (count.countVariable != noVariable) {
                measured |= maskOf(count.countVariable);
            }
            const bool bodyAlwaysRuns = node.repetition.minimum.kind == RepetitionBound::Kind::Constant && node.repetition.minimum.constant >= 1;
            return bodyAlwaysRuns ? measured | measuredOnEveryPath(node.children[0]) : measured;
        }
        case PatternNodeKind::LookAround: {
            const bool positive = node.lookAround == LookAroundKind::PositiveLookAhead || node.lookAround == LookAroundKind::PositiveLookBehind;
            return positive ? measuredOnEveryPath(node.children[0]) : 0;
        }
        default:
            return 0;
        }
    }

    [[nodiscard]] VariableMask variablesKnownOnEveryPath() const
    {
        VariableMask known = usesRecursion ? 0 : measuredOnEveryPath(pattern.syntax.root);
        for (const MeasurementSite& site : sites) {
            if (site.mandatory) {
                known |= maskOf(site.variable);
            }
        }
        return closedUnderDeduction(known, true);
    }

    [[nodiscard]] VariableMask variablesKnownOnSomePath() const
    {
        VariableMask known = 0;
        for (const MeasurementSite& site : sites) {
            known |= maskOf(site.variable);
        }
        return closedUnderDeduction(known, false);
    }

    [[nodiscard]] VariableMask closedUnderDeduction(VariableMask known, bool onlyMandatoryConstraints) const
    {
        for (bool grew = true; grew;) {
            grew = false;
            for (ConstraintIndex index = 0; index < pattern.constraints.size(); ++index) {
                const Constraint& constraint = pattern.constraints.at(index);
                const VariableMask unknown = constraint.dependencies & ~known;
                if ((onlyMandatoryConstraints && !constraint.onMandatoryPath) || constraint.readsLists() || !std::has_single_bit(unknown)) {
                    continue;
                }
                const VariableIndex variable = lowestVariableIn(unknown);
                const bool solvable = (constraint.linearFact && constraint.linearFact->relation == LinearRelation::EqualToZero && constraint.linearFact->form.mentions(variable))
                    || constraint.definitionOf(variable) != nullptr;
                if (solvable) {
                    known |= unknown;
                    grew = true;
                }
            }
        }
        return known;
    }

    [[nodiscard]] std::vector<std::string> siteLabelsOf(VariableIndex variable) const
    {
        std::vector<std::string> labels;
        for (const MeasurementSite& site : sites) {
            if (site.variable == variable) {
                labels.push_back(std::format("`{}`", pattern.textOf(site.node)));
            }
        }
        return labels;
    }

    void reportUnmeasuredVariables()
    {
        struct UnmeasuredUse {
            std::string label;
            ErrorSource source = ErrorSource::Pattern;
            std::size_t position = 0;
            VariableMask missing = 0;
        };
        const VariableMask known = variablesKnownOnEveryPath();
        const VariableMask obtainable = variablesKnownOnSomePath();
        std::vector<UnmeasuredUse> uses;
        for (ConstraintIndex index = 0; index < pattern.constraints.size(); ++index) {
            const Constraint& constraint = pattern.constraints.at(index);
            VariableMask missing = constraint.dependencies & ~known;
            for (VariableIndex variable = 0; variable < variableCount; ++variable) {
                if (pattern.variables.isHidden(variable)) {
                    missing &= ~maskOf(variable);
                }
            }
            if (!constraint.onMandatoryPath || missing == 0) {
                continue;
            }
            const std::string label = constraint.kind == ConstraintKind::Condition ? constraint.description : std::string(pattern.textOf(constraint.owner));
            const auto existing = std::ranges::find_if(uses, [&](const UnmeasuredUse& use) { return use.label == label && use.position == constraint.position && use.source == constraint.source; });
            if (existing != uses.end()) {
                existing->missing |= missing;
            } else {
                uses.push_back(UnmeasuredUse{label, constraint.source, constraint.position, missing});
            }
        }
        for (NodeIndex index = 0; index < pattern.syntax.nodes.size(); ++index) {
            if (!pattern.annotations[index].onMandatoryPath || usesRecursion) {
                continue;
            }
            VariableMask missing = valueDependenciesOf(index) & ~known;
            for (VariableIndex variable = 0; variable < variableCount; ++variable) {
                const bool readBefore = std::ranges::any_of(sites, [&](const MeasurementSite& site) {
                    return site.variable == variable && pattern.syntax.node(site.node).sourceStart < pattern.syntax.node(index).sourceStart;
                });
                if (!readBefore && !canBeDeduced(variable)) {
                    missing &= ~maskOf(variable);
                }
            }
            if (missing != 0) {
                uses.push_back(UnmeasuredUse{std::string(pattern.textOf(index)), ErrorSource::Pattern, pattern.syntax.node(index).sourceStart, missing});
            }
        }
        for (const UnmeasuredUse& use : uses) {
            std::vector<std::string> names;
            std::vector<std::string> neverKnown;
            std::vector<std::string> places;
            for (VariableIndex variable = 0; variable < variableCount; ++variable) {
                if ((use.missing & maskOf(variable)) == 0) {
                    continue;
                }
                names.push_back(pattern.variables.nameOf(variable));
                if ((obtainable & maskOf(variable)) == 0) {
                    neverKnown.push_back(pattern.variables.nameOf(variable));
                }
                const std::vector<std::string> labels = siteLabelsOf(variable);
                places.insert(places.end(), labels.begin(), labels.end());
            }
            if (!neverKnown.empty()) {
                warn(use.source, use.position,
                    std::format("`{}` uses {}, which no reachable part of the pattern measures, reads or deduces: no text can match", use.label, joinedList(neverKnown)));
                continue;
            }
            const std::string where = places.empty() ? std::string() : std::format(" (measured only in {})", joinedList(places));
            warn(use.source, use.position,
                std::format("`{}` uses {}, which {} not known on every path{}: on the other paths the pattern fails", use.label, joinedList(names), names.size() == 1 ? "is" : "are", where));
        }
    }

    [[nodiscard]] VariableMask valueDependenciesOf(NodeIndex index) const
    {
        const PatternNode& node = pattern.syntax.node(index);
        const NodeAnnotation& annotation = pattern.annotations[index];
        if (!annotation.reachable) {
            return 0;
        }
        if (node.kind == PatternNodeKind::ExpressionReference && annotation.valueExpression) {
            return pattern.program.valueExpressions[*annotation.valueExpression].dependencies();
        }
        VariableMask dependencies = 0;
        if (node.kind == PatternNodeKind::Repetition && countOf(index).computedWhenReached) {
            for (const auto& expression : {countOf(index).minimumExpression, countOf(index).maximumExpression}) {
                if (expression) {
                    dependencies |= pattern.program.boundExpressions[*expression].dependencies();
                }
            }
        }
        return dependencies;
    }

    [[nodiscard]] bool canBeDeduced(VariableIndex variable) const
    {
        for (ConstraintIndex index = 0; index < pattern.constraints.size(); ++index) {
            const Constraint& constraint = pattern.constraints.at(index);
            const bool equation = constraint.linearFact && constraint.linearFact->relation == LinearRelation::EqualToZero && constraint.linearFact->form.mentions(variable);
            if (equation || constraint.definitionOf(variable) != nullptr || (constraint.equation && constraint.equation->mentions(variable))) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool shareLoop(NodeIndex first, NodeIndex second) const
    {
        return std::ranges::any_of(contexts[first].enclosingLoops, [&](NodeIndex loop) { return std::ranges::find(contexts[second].enclosingLoops, loop) != contexts[second].enclosingLoops.end(); });
    }

    void reportValuesReadTooLate()
    {
        if (usesRecursion) {
            return;
        }
        for (NodeIndex index = 0; index < pattern.syntax.nodes.size(); ++index) {
            const NodeAnnotation& annotation = pattern.annotations[index];
            if (!annotation.reachable) {
                continue;
            }
            const PatternNode& node = pattern.syntax.node(index);
            const VariableMask dependencies = valueDependenciesOf(index);
            if (dependencies == 0) {
                continue;
            }
            for (VariableIndex variable = 0; variable < variableCount; ++variable) {
                if ((dependencies & maskOf(variable)) == 0 || canBeDeduced(variable)) {
                    continue;
                }
                std::vector<std::string> laterSites;
                bool readBefore = false;
                for (const MeasurementSite& site : sites) {
                    if (site.variable != variable) {
                        continue;
                    }
                    const bool after = pattern.syntax.node(site.node).sourceStart > node.sourceStart;
                    readBefore = readBefore || !after || shareLoop(index, site.node);
                    laterSites.push_back(std::format("`{}`", pattern.textOf(site.node)));
                }
                if (readBefore || laterSites.empty()) {
                    continue;
                }
                warn(ErrorSource::Pattern, node.sourceStart,
                    std::format("`{}` uses {}, which is only measured or read later ({}): it can never match", pattern.textOf(index), pattern.variables.nameOf(variable), joinedList(laterSites)));
            }
        }
    }

    const CompiledPattern& pattern;
    std::size_t variableCount;
    std::vector<NodeContext> contexts;
    std::vector<Fact> facts;
    std::vector<MeasurementSite> sites;
    std::vector<Diagnostic> diagnostics;
    bool usesRecursion = false;
    mutable std::size_t solverCalls = 0;
};

}

std::vector<Diagnostic> analyzeConstraints(const CompiledPattern& pattern)
{
    return ConstraintAnalyzer(pattern).run();
}

}
