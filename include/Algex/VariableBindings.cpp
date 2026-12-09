#include "Algex/VariableBindings.hpp"

#include <algorithm>

namespace Algex {

void VariableBindings::prepare(const ConstraintCatalog& constraintCatalog, const VariableTable& variables)
{
    catalog = &constraintCatalog;
    const std::size_t variableCount = variables.size();
    integerValues.assign(variableCount, 0);
    textValues.assign(variableCount, std::string_view{});
    deducedTexts.assign(variableCount, std::string{});
    integerLists.assign(variableCount, {});
    textLists.assign(variableCount, {});
    deducedBy.assign(variableCount, noConstraint);
    naturalVariables = 0;
    textVariables = 0;
    for (VariableIndex variable = 0; variable < variableCount; ++variable) {
        if (variables.isNatural(variable)) {
            naturalVariables |= maskOf(variable);
        }
        if (variables.holdsText(variable)) {
            textVariables |= maskOf(variable);
        }
    }
    initialActiveFlags.assign(catalog->size(), 0);
    solvableFromStart.clear();
    for (ConstraintIndex index = 0; index < catalog->size(); ++index) {
        const Constraint& constraint = catalog->at(index);
        initialActiveFlags[index] = constraint.activeFromStart ? 1 : 0;
        const bool fixesItsOnlyVariable = std::has_single_bit(constraint.dependencies)
            && (constraint.equation || constraint.definitionOf(lowestVariableIn(constraint.dependencies)) != nullptr);
        if (constraint.activeFromStart && fixesItsOnlyVariable) {
            solvableFromStart.push_back(index);
        }
    }
    activeFlags = initialActiveFlags;
    reset();
}

void VariableBindings::reset()
{
    for (std::vector<BigInteger>& list : integerLists) {
        list.clear();
    }
    for (std::vector<std::string_view>& list : textLists) {
        list.clear();
    }
    poppedIntegers.clear();
    poppedTexts.clear();
    boundMask = 0;
    std::ranges::copy(initialActiveFlags, activeFlags.begin());
    trail.clear();
    pending.clear();
    failure.constraint = noConstraint;
    failure.reason = ConstraintFailureReason::EvaluatedFalse;
    failure.status = EvaluationStatus::Valid;
    failure.deducedVariable = noVariable;
}

bool VariableBindings::bind(VariableIndex variable, Integer value)
{
    if (isBound(variable)) {
        const BigInteger& bound = integerValues[variable];
        return bound.fitsInteger() && bound.integer() == value;
    }
    integerValues[variable] = value;
    recordBinding(variable, noConstraint);
    if (!constraintsEnforced) {
        pending.clear();
        return true;
    }
    return propagatePending();
}

bool VariableBindings::bind(VariableIndex variable, BigInteger value)
{
    if (value.fitsInteger()) {
        return bind(variable, value.integer());
    }
    if (isBound(variable)) {
        return integerValues[variable] == value;
    }
    assign(variable, std::move(value), noConstraint);
    if (!constraintsEnforced) {
        pending.clear();
        return true;
    }
    return propagatePending();
}

bool VariableBindings::bindText(VariableIndex variable, std::string_view text)
{
    if (isBound(variable)) {
        return textValues[variable] == text;
    }
    assignText(variable, text, noConstraint);
    if (!constraintsEnforced) {
        pending.clear();
        return true;
    }
    return propagatePending();
}

void VariableBindings::append(VariableIndex list, Integer value)
{
    integerLists[list].emplace_back(value);
    trail.push_back(UndoRecord{UndoKind::Append, list});
}

bool VariableBindings::appendUnlessFull(VariableIndex list, Integer value)
{
    std::vector<BigInteger>& values = integerLists[list];
    if (values.size() >= maximumListLength) {
        return false;
    }
    values.emplace_back(value);
    trail.push_back(UndoRecord{UndoKind::Append, list});
    return true;
}

void VariableBindings::append(VariableIndex list, BigInteger value)
{
    integerLists[list].push_back(std::move(value));
    trail.push_back(UndoRecord{UndoKind::Append, list});
}

void VariableBindings::appendText(VariableIndex list, std::string_view text)
{
    textLists[list].push_back(text);
    trail.push_back(UndoRecord{UndoKind::Append, list});
}

bool VariableBindings::pop(VariableIndex list)
{
    if ((textVariables & maskOf(list)) != 0) {
        std::vector<std::string_view>& texts = textLists[list];
        if (texts.empty()) {
            return false;
        }
        poppedTexts.push_back(texts.back());
        texts.pop_back();
    } else {
        std::vector<BigInteger>& integers = integerLists[list];
        if (integers.empty()) {
            return false;
        }
        poppedIntegers.push_back(std::move(integers.back()));
        integers.pop_back();
    }
    trail.push_back(UndoRecord{UndoKind::Pop, list});
    return true;
}

bool VariableBindings::activate(ConstraintIndex constraint)
{
    if (!constraintsEnforced) {
        return true;
    }
    if (activeFlags[constraint] == 0) {
        activeFlags[constraint] = 1;
        trail.push_back(UndoRecord{UndoKind::Activation, constraint});
    } else if (!catalog->at(constraint).readsLists()) {
        return true;
    }
    if (!settle(constraint)) {
        pending.clear();
        return false;
    }
    return propagatePending();
}

bool VariableBindings::settleEachConstraintSolvableFromStart()
{
    if (!constraintsEnforced) {
        return true;
    }
    for (const ConstraintIndex constraint : solvableFromStart) {
        if (!settle(constraint)) {
            pending.clear();
            return false;
        }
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
        switch (record.kind) {
        case UndoKind::Activation:
            activeFlags[record.index] = 0;
            break;
        case UndoKind::Binding:
            boundMask &= ~maskOf(record.index);
            break;
        case UndoKind::Append:
            if ((textVariables & maskOf(record.index)) != 0) {
                textLists[record.index].pop_back();
            } else {
                integerLists[record.index].pop_back();
            }
            break;
        case UndoKind::Pop:
            if ((textVariables & maskOf(record.index)) != 0) {
                textLists[record.index].push_back(poppedTexts.back());
                poppedTexts.pop_back();
            } else {
                integerLists[record.index].push_back(std::move(poppedIntegers.back()));
                poppedIntegers.pop_back();
            }
            break;
        }
    }
}

void VariableBindings::assign(VariableIndex variable, BigInteger value, ConstraintIndex deducingConstraint)
{
    integerValues[variable] = std::move(value);
    recordBinding(variable, deducingConstraint);
}

void VariableBindings::assignText(VariableIndex variable, std::string_view text, ConstraintIndex deducingConstraint)
{
    textValues[variable] = text;
    recordBinding(variable, deducingConstraint);
}


bool VariableBindings::settle(ConstraintIndex index)
{
    const Constraint& constraint = catalog->at(index);
    const VariableMask unbound = constraint.dependencies & ~boundMask;
    if (unbound == 0) {
        const EvaluationResult result = constraint.check(values());
        if (!result.isValid()) {
            return reject(index, ConstraintFailureReason::EvaluationError, result.status);
        }
        return !result.value.isZero() || reject(index, ConstraintFailureReason::EvaluatedFalse);
    }
    if (!std::has_single_bit(unbound)) {
        return true;
    }
    const VariableIndex unknown = lowestVariableIn(unbound);
    if (constraint.equation) {
        AffineSolution solution = constraint.equation->solveForZero(unknown, integerValues.data());
        if (solution.kind == AffineSolutionKind::Impossible) {
            return reject(index, ConstraintFailureReason::NoIntegerSolution);
        }
        if (solution.kind == AffineSolutionKind::Determined) {
            return deduceInteger(index, unknown, std::move(solution.value));
        }
    }
    if (const VariableDefinition* definition = constraint.definitionOf(unknown)) {
        return deduceFromDefinition(index, *definition);
    }
    return true;
}

bool VariableBindings::deduceInteger(ConstraintIndex constraint, VariableIndex unknown, BigInteger value)
{
    if (value.isNegative() && (naturalVariables & maskOf(unknown)) != 0) {
        reject(constraint, ConstraintFailureReason::NegativeSolution);
        failure.deducedVariable = unknown;
        failure.deducedValue = std::move(value);
        return false;
    }
    assign(unknown, std::move(value), constraint);
    return true;
}

bool VariableBindings::deduceFromDefinition(ConstraintIndex constraint, const VariableDefinition& definition)
{
    const VariableIndex unknown = definition.variable;
    if ((textVariables & maskOf(unknown)) == 0) {
        EvaluationResult evaluated = definition.value.evaluate(values());
        if (!evaluated.isValid()) {
            return reject(constraint, ConstraintFailureReason::EvaluationError, evaluated.status);
        }
        return deduceInteger(constraint, unknown, std::move(evaluated.value));
    }
    std::string& storage = deducedTexts[unknown];
    const EvaluationStatus status = definition.value.evaluateText(values(), storage);
    if (status != EvaluationStatus::Valid) {
        return reject(constraint, ConstraintFailureReason::EvaluationError, status);
    }
    assignText(unknown, storage, constraint);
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
    failure.constraint = constraint;
    failure.reason = reason;
    failure.status = status;
    failure.deducedVariable = noVariable;
    return false;
}

}
