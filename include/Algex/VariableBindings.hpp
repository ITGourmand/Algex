#pragma once

#include "Algex/Arithmetic.hpp"
#include "Algex/Base.hpp"
#include "Algex/ConstraintCatalog.hpp"

#include <optional>
#include <vector>

namespace Algex {

enum class ConstraintFailureReason : unsigned char {
    EvaluatedFalse,
    EvaluationError,
    NoIntegerSolution,
    NegativeSolution,
};

struct ConstraintFailure {
    ConstraintIndex constraint = noConstraint;
    ConstraintFailureReason reason = ConstraintFailureReason::EvaluatedFalse;
    EvaluationStatus status = EvaluationStatus::Valid;
    VariableIndex deducedVariable = noVariable;
    Integer deducedValue = 0;
};

class VariableBindings {
public:
    void prepare(const ConstraintCatalog& catalog, std::size_t variableCount);
    void reset();
    void setConstraintsEnforced(bool enforced) { constraintsEnforced = enforced; }

    [[nodiscard]] bool isBound(VariableIndex variable) const { return (boundMask >> variable) & 1; }
    [[nodiscard]] Integer valueOf(VariableIndex variable) const { return values[variable]; }
    [[nodiscard]] const Integer* valueArray() const { return values.data(); }
    [[nodiscard]] VariableMask boundVariables() const { return boundMask; }
    [[nodiscard]] ConstraintIndex deducingConstraintOf(VariableIndex variable) const { return deducedBy[variable]; }
    [[nodiscard]] bool isActive(ConstraintIndex constraint) const { return activeFlags[constraint] != 0; }
    [[nodiscard]] const ConstraintFailure& lastFailure() const { return failure; }

    [[nodiscard]] bool bind(VariableIndex variable, Integer value);
    [[nodiscard]] bool activate(ConstraintIndex constraint);
    [[nodiscard]] std::optional<ConstraintIndex> firstIncompleteActiveConstraint() const;

    [[nodiscard]] std::size_t mark() const { return trail.size(); }
    void undoTo(std::size_t mark);

private:
    struct UndoRecord {
        bool isActivation;
        std::uint32_t index;
    };

    void assign(VariableIndex variable, Integer value, ConstraintIndex deducingConstraint);
    bool settle(ConstraintIndex constraint);
    bool propagatePending();
    bool reject(ConstraintIndex constraint, ConstraintFailureReason reason, EvaluationStatus status = EvaluationStatus::Valid);

    const ConstraintCatalog* catalog = nullptr;
    std::vector<Integer> values;
    std::vector<ConstraintIndex> deducedBy;
    VariableMask boundMask = 0;
    std::vector<std::uint8_t> activeFlags;
    std::vector<std::uint8_t> initialActiveFlags;
    std::vector<ConstraintIndex> initiallyActive;
    std::vector<UndoRecord> trail;
    std::vector<VariableIndex> pending;
    ConstraintFailure failure;
    bool constraintsEnforced = true;
};

}
