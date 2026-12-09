#pragma once

#include "Algex/Arithmetic.hpp"
#include "Algex/Base.hpp"
#include "Algex/ConstraintCatalog.hpp"

#include <optional>
#include <string>
#include <string_view>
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
    BigInteger deducedValue;
};

class VariableBindings {
public:
    void prepare(const ConstraintCatalog& catalog, const VariableTable& variables);
    void reset();
    void setConstraintsEnforced(bool enforced) { constraintsEnforced = enforced; }

    [[nodiscard]] bool isBound(VariableIndex variable) const { return (boundMask >> variable) & 1; }
    [[nodiscard]] const BigInteger& valueOf(VariableIndex variable) const { return integerValues[variable]; }
    [[nodiscard]] std::string_view textOf(VariableIndex variable) const { return textValues[variable]; }
    [[nodiscard]] VariableValues values() const { return VariableValues{integerValues.data(), textValues.data(), integerLists.data(), textLists.data()}; }
    [[nodiscard]] const std::vector<BigInteger>& integerListOf(VariableIndex variable) const { return integerLists[variable]; }
    [[nodiscard]] const std::vector<std::string_view>& textListOf(VariableIndex variable) const { return textLists[variable]; }
    [[nodiscard]] VariableMask boundVariables() const { return boundMask; }
    [[nodiscard]] ConstraintIndex deducingConstraintOf(VariableIndex variable) const { return deducedBy[variable]; }
    [[nodiscard]] bool isActive(ConstraintIndex constraint) const { return activeFlags[constraint] != 0; }
    [[nodiscard]] const ConstraintFailure& lastFailure() const { return failure; }
    [[nodiscard]] std::size_t lengthOfList(VariableIndex list) const { return (textVariables & maskOf(list)) != 0 ? textLists[list].size() : integerLists[list].size(); }
    [[nodiscard]] bool listIsFull(VariableIndex list) const { return lengthOfList(list) >= maximumListLength; }
    void limitListLength(std::size_t length) { maximumListLength = length; }

    [[nodiscard]] bool bind(VariableIndex variable, Integer value);
    [[nodiscard]] bool bind(VariableIndex variable, BigInteger value);
    [[nodiscard]] bool bindText(VariableIndex variable, std::string_view text);
    void append(VariableIndex list, Integer value);
    [[nodiscard]] bool appendUnlessFull(VariableIndex list, Integer value);
    void append(VariableIndex list, BigInteger value);
    void appendText(VariableIndex list, std::string_view text);
    [[nodiscard]] bool pop(VariableIndex list);
    [[nodiscard]] bool activate(ConstraintIndex constraint);
    [[nodiscard]] bool settleConstraintsSolvableFromStart() { return solvableFromStart.empty() || settleEachConstraintSolvableFromStart(); }
    [[nodiscard]] std::optional<ConstraintIndex> firstIncompleteActiveConstraint() const;

    [[nodiscard]] std::size_t mark() const { return trail.size(); }
    void undoTo(std::size_t mark);

private:
    enum class UndoKind : unsigned char {
        Binding,
        Activation,
        Append,
        Pop,
    };

    struct UndoRecord {
        UndoKind kind;
        std::uint32_t index;
    };

    void assign(VariableIndex variable, BigInteger value, ConstraintIndex deducingConstraint);
    void recordBinding(VariableIndex variable, ConstraintIndex deducingConstraint)
    {
        deducedBy[variable] = deducingConstraint;
        boundMask |= maskOf(variable);
        trail.push_back(UndoRecord{UndoKind::Binding, variable});
        pending.push_back(variable);
    }
    void assignText(VariableIndex variable, std::string_view text, ConstraintIndex deducingConstraint);
    bool settle(ConstraintIndex constraint);
    bool settleEachConstraintSolvableFromStart();
    bool deduceInteger(ConstraintIndex constraint, VariableIndex unknown, BigInteger value);
    bool deduceFromDefinition(ConstraintIndex constraint, const VariableDefinition& definition);
    bool propagatePending();
    bool reject(ConstraintIndex constraint, ConstraintFailureReason reason, EvaluationStatus status = EvaluationStatus::Valid);

    const ConstraintCatalog* catalog = nullptr;
    std::vector<BigInteger> integerValues;
    std::vector<std::string_view> textValues;
    std::vector<std::string> deducedTexts;
    std::vector<std::vector<BigInteger>> integerLists;
    std::vector<std::vector<std::string_view>> textLists;
    std::vector<BigInteger> poppedIntegers;
    std::vector<std::string_view> poppedTexts;
    VariableMask naturalVariables = 0;
    VariableMask textVariables = 0;
    std::vector<ConstraintIndex> deducedBy;
    VariableMask boundMask = 0;
    std::vector<std::uint8_t> activeFlags;
    std::vector<std::uint8_t> initialActiveFlags;
    std::vector<ConstraintIndex> solvableFromStart;
    std::vector<UndoRecord> trail;
    std::vector<VariableIndex> pending;
    ConstraintFailure failure;
    bool constraintsEnforced = true;
    std::size_t maximumListLength = std::numeric_limits<std::size_t>::max();
};

}
