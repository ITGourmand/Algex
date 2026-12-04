#pragma once

#include "Algex/AffineForm.hpp"
#include "Algex/Base.hpp"
#include "Algex/CompiledExpression.hpp"

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Algex {

enum class ConstraintKind : unsigned char {
    Condition,
    CountDefinition,
    CountLowerBound,
    CountUpperBound,
};

enum class LinearRelation : unsigned char {
    EqualToZero,
    AtLeastZero,
    DifferentFromZero,
};

struct LinearFact {
    AffineForm form;
    LinearRelation relation = LinearRelation::EqualToZero;
};

struct VariableDefinition {
    VariableIndex variable = noVariable;
    CompiledExpression value;
};

struct Constraint {
    ConstraintKind kind = ConstraintKind::Condition;
    CompiledExpression expression;
    VariableIndex countVariable = noVariable;
    std::optional<AffineForm> equation;
    std::vector<VariableDefinition> definitions;
    VariableMask dependencies = 0;
    VariableMask listDependencies = 0;
    std::string description;
    bool activeFromStart = false;
    std::optional<LinearFact> linearFact;
    NodeIndex owner = noNode;
    bool onMandatoryPath = false;
    ErrorSource source = ErrorSource::Pattern;
    std::size_t position = 0;

    [[nodiscard]] bool readsLists() const { return listDependencies != 0; }

    [[nodiscard]] EvaluationResult check(VariableValues values) const;
    [[nodiscard]] const VariableDefinition* definitionOf(VariableIndex variable) const;
};

class ConstraintCatalog {
public:
    ConstraintIndex add(Constraint constraint);
    void buildDependencyIndex(std::size_t variableCount);

    [[nodiscard]] const Constraint& at(ConstraintIndex index) const { return constraints[index]; }
    [[nodiscard]] std::size_t size() const { return constraints.size(); }
    [[nodiscard]] std::span<const ConstraintIndex> dependentsOf(VariableIndex variable) const;

private:
    std::vector<Constraint> constraints;
    std::vector<std::uint32_t> dependentOffsets;
    std::vector<ConstraintIndex> dependentConstraints;
};

}
