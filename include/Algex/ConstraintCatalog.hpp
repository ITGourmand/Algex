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

struct Constraint {
    ConstraintKind kind = ConstraintKind::Condition;
    CompiledExpression expression;
    VariableIndex countVariable = noVariable;
    std::optional<AffineForm> equation;
    VariableMask dependencies = 0;
    std::string description;
    bool activeFromStart = false;

    [[nodiscard]] EvaluationResult check(const Integer* variableValues) const;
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
