#pragma once

#include "Algex/Base.hpp"
#include "Algex/BigInteger.hpp"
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
    BigInteger value;
};

class AffineForm {
public:
    struct Term {
        VariableIndex variable;
        Integer coefficient;
    };

    static std::optional<AffineForm> ofDifference(const ExpressionTree& tree, ExpressionNodeIndex left, ExpressionNodeIndex right, const VariableTable& variables);
    static std::optional<AffineForm> ofDefinition(VariableIndex defined, const ExpressionTree& tree, const VariableTable& variables);

    [[nodiscard]] AffineSolution solveForZero(VariableIndex unknown, const BigInteger* variableValues) const;
    [[nodiscard]] const std::vector<Term>& terms() const { return termList; }
    [[nodiscard]] Integer constantTerm() const { return constant; }
    [[nodiscard]] std::optional<AffineForm> negated() const { return scaledBy(-1); }
    [[nodiscard]] std::optional<AffineForm> shifted(Integer delta) const;
    [[nodiscard]] bool mentions(VariableIndex variable) const;

private:
    static std::optional<AffineForm> of(const ExpressionTree& tree, ExpressionNodeIndex index, const VariableTable& variables);
    static std::optional<AffineForm> combine(const AffineForm& left, const AffineForm& right, Integer rightFactor);
    [[nodiscard]] std::optional<AffineForm> scaledBy(Integer factor) const;
    [[nodiscard]] bool isConstant() const { return termList.empty(); }

    std::vector<Term> termList;
    Integer constant = 0;
};

}
