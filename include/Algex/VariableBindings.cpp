#include "Algex/VariableBindings.hpp"

#include <algorithm>

namespace Algex {

void VariableBindings::prepare(const ConstraintCatalog& constraintCatalog, std::size_t variableCount)
{
    catalog = &constraintCatalog;
    values.assign(variableCount, 0);
    deducedBy.assign(variableCount, noConstraint);
    initialActiveFlags.assign(catalog->size(), 0);
    for (ConstraintIndex index = 0; index < catalog->size(); ++index) {
        initialActiveFlags[index] = catalog->at(index).activeFromStart ? 1 : 0;
    }
    activeFlags = initialActiveFlags;
    reset();
}

void VariableBindings::reset()
{
    boundMask = 0;
    std::ranges::copy(initialActiveFlags, activeFlags.begin());
    trail.clear();
    pending.clear();
    failure = ConstraintFailure{};
}

bool VariableBindings::bind(VariableIndex variable, Integer value)
{
    if (isBound(variable)) {
        return values[variable] == value;
    }
    assign(variable, value, noConstraint);
    if (!constraintsEnforced) {
        pending.clear();
        return true;
    }
    return propagatePending();
}

bool VariableBindings::activate(ConstraintIndex constraint)
{
    if (!constraintsEnforced || activeFlags[constraint] != 0) {
        return true;
    }
    activeFlags[constraint] = 1;
    trail.push_back(UndoRecord{true, constraint});
    if (!settle(constraint)) {
        pending.clear();
        return false;
    }
    return propagatePending();
}

std::optional<ConstraintIndex> VariableBindings::firstIncompleteActiveConstraint() const
{
    if (!constraintsEnforced) {
        return std::nullopt;
    }
    for (ConstraintIndex index = 0; index < activeFlags.size(); ++index) {
        if (activeFlags[index] != 0 && (catalog->at(index).dependencies & ~boundMask) != 0) {
            return index;
        }
    }
    return std::nullopt;
}

void VariableBindings::undoTo(std::size_t mark)
{
    while (trail.size() > mark) {
        const UndoRecord record = trail.back();
        trail.pop_back();
        if (record.isActivation) {
            activeFlags[record.index] = 0;
        } else {
            boundMask &= ~maskOf(record.index);
        }
    }
}

void VariableBindings::assign(VariableIndex variable, Integer value, ConstraintIndex deducingConstraint)
{
    values[variable] = value;
    deducedBy[variable] = deducingConstraint;
    boundMask |= maskOf(variable);
    trail.push_back(UndoRecord{false, variable});
    pending.push_back(variable);
}

bool VariableBindings::settle(ConstraintIndex index)
{
    const Constraint& constraint = catalog->at(index);
    const VariableMask unbound = constraint.dependencies & ~boundMask;
    if (unbound == 0) {
        const EvaluationResult result = constraint.check(values.data());
        if (!result.isValid()) {
            return reject(index, ConstraintFailureReason::EvaluationError, result.status);
        }
        return result.value != 0 || reject(index, ConstraintFailureReason::EvaluatedFalse);
    }
    if (!constraint.equation || !std::has_single_bit(unbound)) {
        return true;
    }
    const VariableIndex unknown = lowestVariableIn(unbound);
    const AffineSolution solution = constraint.equation->solveForZero(unknown, values.data());
    if (solution.kind == AffineSolutionKind::Undetermined) {
        return true;
    }
    if (solution.kind == AffineSolutionKind::Impossible) {
        return reject(index, ConstraintFailureReason::NoIntegerSolution);
    }
    if (solution.value < 0) {
        reject(index, ConstraintFailureReason::NegativeSolution);
        failure.deducedVariable = unknown;
        failure.deducedValue = solution.value;
        return false;
    }
    assign(unknown, solution.value, index);
    return true;
}

bool VariableBindings::propagatePending()
{
    while (!pending.empty()) {
        const VariableIndex changed = pending.back();
        pending.pop_back();
        for (ConstraintIndex dependent : catalog->dependentsOf(changed)) {
            if (activeFlags[dependent] != 0 && !settle(dependent)) {
                pending.clear();
                return false;
            }
        }
    }
    return true;
}

bool VariableBindings::reject(ConstraintIndex constraint, ConstraintFailureReason reason, EvaluationStatus status)
{
    failure = ConstraintFailure{constraint, reason, status, noVariable, 0};
    return false;
}

}
