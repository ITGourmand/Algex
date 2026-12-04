#include "Algex/ConstraintCatalog.hpp"

#include <algorithm>

namespace Algex {

EvaluationResult Constraint::check(VariableValues values) const
{
    const Integer* variableValues = values.integers;
    const EvaluationResult evaluated = expression.evaluate(values);
    if (!evaluated.isValid()) {
        return evaluated;
    }
    bool holds = false;
    switch (kind) {
    case ConstraintKind::Condition:
        holds = evaluated.value != 0;
        break;
    case ConstraintKind::CountDefinition:
        holds = variableValues[countVariable] == evaluated.value;
        break;
    case ConstraintKind::CountLowerBound:
        holds = variableValues[countVariable] >= evaluated.value;
        break;
    case ConstraintKind::CountUpperBound:
        holds = variableValues[countVariable] <= evaluated.value;
        break;
    }
    return EvaluationResult{EvaluationStatus::Valid, holds ? 1 : 0};
}

const VariableDefinition* Constraint::definitionOf(VariableIndex variable) const
{
    const auto found = std::ranges::find(definitions, variable, &VariableDefinition::variable);
    return found == definitions.end() ? nullptr : &*found;
}

ConstraintIndex ConstraintCatalog::add(Constraint constraint)
{
    constraints.push_back(std::move(constraint));
    return static_cast<ConstraintIndex>(constraints.size() - 1);
}

void ConstraintCatalog::buildDependencyIndex(std::size_t variableCount)
{
    dependentOffsets.assign(variableCount + 1, 0);
    for (const Constraint& constraint : constraints) {
        for (VariableIndex variable = 0; variable < variableCount; ++variable) {
            if (constraint.dependencies & maskOf(variable)) {
                ++dependentOffsets[variable + 1];
            }
        }
    }
    for (std::size_t variable = 0; variable < variableCount; ++variable) {
        dependentOffsets[variable + 1] += dependentOffsets[variable];
    }
    dependentConstraints.assign(dependentOffsets.back(), 0);
    std::vector<std::uint32_t> fillCursor(dependentOffsets.begin(), dependentOffsets.end() - 1);
    for (ConstraintIndex index = 0; index < constraints.size(); ++index) {
        for (VariableIndex variable = 0; variable < variableCount; ++variable) {
            if (constraints[index].dependencies & maskOf(variable)) {
                dependentConstraints[fillCursor[variable]++] = index;
            }
        }
    }
}

std::span<const ConstraintIndex> ConstraintCatalog::dependentsOf(VariableIndex variable) const
{
    return std::span<const ConstraintIndex>(dependentConstraints).subspan(dependentOffsets[variable], dependentOffsets[variable + 1] - dependentOffsets[variable]);
}

}
