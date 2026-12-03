#pragma once

#include "Algex/Base.hpp"
#include "Algex/ExpressionSyntax.hpp"
#include "Algex/VariableTable.hpp"

#include <optional>
#include <vector>

namespace Algex {

enum class AffineSolutionKind : unsigned char {
    Determined,
    Impossible,
    Undetermined,
};

struct AffineSolution {
    AffineSolutionKind kind = AffineSolutionKind::Undetermined;
    Integer value = 0;
};

class AffineForm {
public:
    static std::optional<AffineForm> ofDifference(const ExpressionTree& tree, ExpressionNodeIndex left, ExpressionNodeIndex right, const VariableTable& variables);
    static std::optional<AffineForm> ofDefinition(VariableIndex defined, const ExpressionTree& tree, const VariableTable& variables);

    [[nodiscard]] AffineSolution solveForZero(VariableIndex unknown, const Integer* variableValues) const;

private:
    struct Term {
        VariableIndex variable;
        Integer coefficient;
    };

    static std::optional<AffineForm> of(const ExpressionTree& tree, ExpressionNodeIndex index, const VariableTable& variables);
    static std::optional<AffineForm> combine(const AffineForm& left, const AffineForm& right, Integer rightFactor);
    [[nodiscard]] std::optional<AffineForm> scaledBy(Integer factor) const;
    [[nodiscard]] bool isConstant() const { return terms.empty(); }

    std::vector<Term> terms;
    Integer constant = 0;
};

}
