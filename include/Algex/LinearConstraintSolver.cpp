#include "Algex/LinearConstraintSolver.hpp"

#include "Algex/Overloaded.hpp"

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <limits>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace Algex {

namespace {

// ─── Integers that never wrap ────────────────────────────────────────────────

Integer inRange(std::optional<Integer> value)
{
    if (!value) {
        throw std::overflow_error("Algex: a linear condition leaves the range of 64-bit integers");
    }
    return *value;
}

Integer checkedSum(Integer left, Integer right)
{
    return inRange(sumWithoutOverflow(left, right));
}

Integer checkedProduct(Integer left, Integer right)
{
    return inRange(productWithoutOverflow(left, right));
}

Integer magnitudeOf(Integer value)
{
    return value < 0 ? checkedProduct(value, -1) : value;
}

Integer leastCommonMultiple(Integer positiveLeft, Integer positiveRight)
{
    return checkedProduct(positiveLeft / std::gcd(positiveLeft, positiveRight), positiveRight);
}

Integer ceilingQuotient(Integer dividend, Integer positiveDivisor)
{
    return dividend / positiveDivisor + (dividend % positiveDivisor > 0 ? 1 : 0);
}

// ─── Atoms over the unknowns ─────────────────────────────────────────────────

// constant + the sum of coefficients[unknown] × unknown
struct LinearForm {
    std::vector<Integer> coefficients;
    Integer constant = 0;

    bool operator==(const LinearForm&) const = default;
};

bool mentionsNoUnknown(const LinearForm& form)
{
    return std::ranges::all_of(form.coefficients, [](Integer coefficient) { return coefficient == 0; });
}

LinearForm scaledBy(LinearForm form, Integer factor)
{
    for (Integer& coefficient : form.coefficients) {
        coefficient = checkedProduct(coefficient, factor);
    }
    form.constant = checkedProduct(form.constant, factor);
    return form;
}

LinearForm sumOfForms(LinearForm left, const LinearForm& right)
{
    for (std::size_t unknown = 0; unknown < left.coefficients.size(); ++unknown) {
        left.coefficients[unknown] = checkedSum(left.coefficients[unknown], right.coefficients[unknown]);
    }
    left.constant = checkedSum(left.constant, right.constant);
    return left;
}

LinearForm withoutUnknown(LinearForm form, std::size_t unknown)
{
    form.coefficients[unknown] = 0;
    return form;
}

enum class Relation : unsigned char {
    AtMostZero,
    Divisible,
    NotDivisible,
};

// form <= 0,  divisor divides form,  or  divisor does not divide form
struct Atom {
    Relation relation = Relation::AtMostZero;
    Integer divisor = 1;
    LinearForm form;

    bool operator==(const Atom&) const = default;
};

enum class Truth : unsigned char {
    AlwaysFalse,
    AlwaysTrue,
    DependsOnTheUnknowns,
};

struct ReducedAtom {
    Truth truth = Truth::DependsOnTheUnknowns;
    Atom atom;
};

ReducedAtom alwaysWhen(bool isTrue)
{
    return {isTrue ? Truth::AlwaysTrue : Truth::AlwaysFalse, {}};
}

Integer greatestCommonDivisorOfCoefficients(const LinearForm& form, Integer divisorToStartFrom)
{
    Integer commonDivisor = divisorToStartFrom;
    for (const Integer coefficient : form.coefficients) {
        commonDivisor = std::gcd(commonDivisor, magnitudeOf(coefficient));
    }
    return commonDivisor;
}

// form <= 0  in lowest terms, or its truth value when no unknown is left in it.
ReducedAtom reducedInequality(LinearForm form)
{
    const Integer commonDivisor = greatestCommonDivisorOfCoefficients(form, 0);
    if (commonDivisor == 0) {
        return alwaysWhen(form.constant <= 0);
    }
    for (Integer& coefficient : form.coefficients) {
        coefficient /= commonDivisor;
    }
    form.constant = ceilingQuotient(form.constant, commonDivisor);
    return {Truth::DependsOnTheUnknowns, {Relation::AtMostZero, 1, std::move(form)}};
}

// The same for  divisor divides form  and for  divisor does not divide form.
ReducedAtom reducedDivisibility(Relation relation, LinearForm form, Integer divisor)
{
    const Integer commonDivisor = greatestCommonDivisorOfCoefficients(form, divisor);
    if (form.constant % commonDivisor != 0) {
        return alwaysWhen(relation == Relation::NotDivisible);
    }
    divisor /= commonDivisor;
    for (Integer& coefficient : form.coefficients) {
        coefficient = flooredRemainder(coefficient / commonDivisor, divisor);
    }
    form.constant = flooredRemainder(form.constant / commonDivisor, divisor);
    if (mentionsNoUnknown(form)) {
        return alwaysWhen((form.constant == 0) == (relation == Relation::Divisible));
    }
    return {Truth::DependsOnTheUnknowns, {relation, divisor, std::move(form)}};
}

ReducedAtom reduced(Relation relation, LinearForm form, Integer divisor)
{
    return relation == Relation::AtMostZero ? reducedInequality(std::move(form)) : reducedDivisibility(relation, std::move(form), divisor);
}

using AtomConjunction = std::vector<Atom>;

// ─── The condition of a rule as a formula ────────────────────────────────────

// Negations are pushed down to the atoms, which absorb them:  not (form <= 0)  is  -form + 1 <= 0.
struct Formula {
    enum class Kind : unsigned char {
        True,
        False,
        Atom,
        AllOf,
        AnyOf,
    };

    Kind kind = Kind::True;
    Atom atom;
    std::vector<Formula> operands;
};

Formula formulaOf(ReducedAtom reducedAtom)
{
    Formula formula;
    switch (reducedAtom.truth) {
    case Truth::AlwaysFalse: formula.kind = Formula::Kind::False; break;
    case Truth::AlwaysTrue: formula.kind = Formula::Kind::True; break;
    case Truth::DependsOnTheUnknowns:
        formula.kind = Formula::Kind::Atom;
        formula.atom = std::move(reducedAtom.atom);
        break;
    }
    return formula;
}

Formula combinationOf(Formula::Kind kind, std::vector<Formula> operands)
{
    const Formula::Kind neutral = kind == Formula::Kind::AllOf ? Formula::Kind::True : Formula::Kind::False;
    const Formula::Kind decisive = kind == Formula::Kind::AllOf ? Formula::Kind::False : Formula::Kind::True;
    std::vector<Formula> kept;
    for (Formula& operand : operands) {
        if (operand.kind == decisive) {
            return std::move(operand);
        }
        if (operand.kind == neutral) {
            continue;
        }
        if (operand.kind == kind) {
            std::ranges::move(operand.operands, std::back_inserter(kept));
        } else {
            kept.push_back(std::move(operand));
        }
    }
    if (kept.size() == 1) {
        return std::move(kept.front());
    }
    Formula combination;
    combination.kind = kept.empty() ? neutral : kind;
    combination.operands = std::move(kept);
    return combination;
}

// The variables that the condition mentions are replaced by their value when it is exact; the others are the unknowns.
class ConditionReader {
public:
    ConditionReader(const KernelPattern& kernelPattern, ConditionIndex conditionToRead, std::span<const AllowedValues> allowedValuesOfVariables)
        : pattern(kernelPattern)
        , condition(conditionToRead)
        , allowedValues(allowedValuesOfVariables)
        , unknownOfVariable(allowedValuesOfVariables.size())
    {
        forEachComparisonIn(pattern, condition, [&](const LinearExpression& comparison) {
            for (const ScaledVariable& scaled : comparison.scaledVariables) {
                numberWhenUnknown(scaled.variable);
            }
        });
    }

    [[nodiscard]] std::size_t numberOfUnknowns() const { return variableOfUnknown.size(); }

    // The condition, together with  least <= unknown <= most  for every unknown.
    [[nodiscard]] Formula formulaOfTheConditionInsideTheBox() const
    {
        std::vector<Formula> requirements = boundsOfTheUnknowns();
        constexpr bool isNegated = false;
        requirements.push_back(formulaOf(condition, isNegated));
        return combinationOf(Formula::Kind::AllOf, std::move(requirements));
    }

private:
    void numberWhenUnknown(VariableIndex variable)
    {
        std::optional<std::size_t>& unknown = unknownOfVariable.at(variable);
        if (unknown || allowedValues[variable].isExact()) {
            return;
        }
        if (variableOfUnknown.size() == maximumUnknownsOfOneCondition) {
            throw SolverLimitExceeded("Algex: a linear condition has too many unknowns for the solver");
        }
        unknown = variableOfUnknown.size();
        variableOfUnknown.push_back(variable);
    }

    [[nodiscard]] std::vector<Formula> boundsOfTheUnknowns() const
    {
        std::vector<Formula> requirements;
        for (std::size_t unknown = 0; unknown < variableOfUnknown.size(); ++unknown) {
            const AllowedValues& allowed = allowedValues[variableOfUnknown[unknown]];
            LinearForm leastMinusUnknown = constantForm(allowed.least);
            leastMinusUnknown.coefficients[unknown] = -1;
            requirements.push_back(Algex::formulaOf(reducedInequality(std::move(leastMinusUnknown))));
            if (allowed.most != AllowedValues::withoutLimit) {
                LinearForm unknownMinusMost = constantForm(-allowed.most);
                unknownMinusMost.coefficients[unknown] = 1;
                requirements.push_back(Algex::formulaOf(reducedInequality(std::move(unknownMinusMost))));
            }
        }
        return requirements;
    }

    [[nodiscard]] Formula formulaOf(ConditionIndex readCondition, bool isNegated) const
    {
        const auto formulasOf = [&](const std::vector<ConditionIndex>& operands) {
            std::vector<Formula> formulas;
            formulas.reserve(operands.size());
            for (const ConditionIndex operand : operands) {
                formulas.push_back(formulaOf(operand, isNegated));
            }
            return formulas;
        };
        const Formula::Kind kindOfConjunction = isNegated ? Formula::Kind::AnyOf : Formula::Kind::AllOf;
        const Formula::Kind kindOfDisjunction = isNegated ? Formula::Kind::AllOf : Formula::Kind::AnyOf;
        return std::visit(
            Overloaded{
                [&](const AtMostZero& atMostZero) {
                    LinearForm form = formOf(atMostZero.expression);
                    if (isNegated) {
                        form = scaledBy(std::move(form), -1);
                        form.constant = checkedSum(form.constant, 1);
                    }
                    return Algex::formulaOf(reducedInequality(std::move(form)));
                },
                [&](const Conjunction& conjunction) { return combinationOf(kindOfConjunction, formulasOf(conjunction.operands)); },
                [&](const Disjunction& disjunction) { return combinationOf(kindOfDisjunction, formulasOf(disjunction.operands)); },
                [&](const Negation& negation) { return formulaOf(negation.operand, !isNegated); },
            },
            pattern.conditions[readCondition]);
    }

    [[nodiscard]] LinearForm constantForm(Integer constant) const
    {
        LinearForm form;
        form.coefficients.assign(numberOfUnknowns(), 0);
        form.constant = constant;
        return form;
    }

    [[nodiscard]] LinearForm formOf(const LinearExpression& expression) const
    {
        LinearForm form = constantForm(expression.constant);
        for (const ScaledVariable& scaledVariable : expression.scaledVariables) {
            if (const std::optional<std::size_t> unknown = unknownOfVariable[scaledVariable.variable]) {
                form.coefficients[*unknown] = scaledVariable.coefficient;
            } else {
                form.constant = checkedSum(form.constant, checkedProduct(scaledVariable.coefficient, allowedValues[scaledVariable.variable].least));
            }
        }
        return form;
    }

    const KernelPattern& pattern;
    ConditionIndex condition;
    std::span<const AllowedValues> allowedValues;
    std::vector<std::optional<std::size_t>> unknownOfVariable;
    std::vector<VariableIndex> variableOfUnknown;
};

// ─── Solutions of a conjunction of atoms ─────────────────────────────────────

// Decides a formula one conjunction of its disjunctive normal form at a time, and a conjunction one unknown at a time:
// each step replaces the conjunction by conjunctions without that unknown, one of which has a solution exactly when
// the conjunction has one.
class ConjunctionSolver {
public:
    ConjunctionSolver(std::size_t numberOfUnknowns, Integer mostStepsAllowed)
        : unknownCount(numberOfUnknowns)
        , maximumSteps(mostStepsAllowed)
    {
    }

    bool formulaHasSolution(const Formula& formula)
    {
        return someConjunctionHasSolution({&formula}, {});
    }

    [[nodiscard]] Integer stepsTaken() const { return stepCount; }

private:
    // The bounds that a conjunction puts on one unknown whose coefficient is 1 or -1 in every inequality.
    struct BoundsOfUnknown {
        std::vector<LinearForm> lowerBounds;          // lowerBound <= unknown
        std::vector<LinearForm> oppositesOfUpperBounds; // unknown + opposite <= 0
        Integer periodOfDivisibilities = 1;
    };

    struct UnknownToEliminate {
        std::size_t unknown = 0;
        bool hasUnitCoefficientsAndNoDivisibility = false;
    };

    // What it takes to eliminate one unknown from a conjunction.
    struct CostOfUnknown {
        bool isMentioned = false;
        bool isInDivisibility = false;
        Integer commonCoefficient = 1;
        std::size_t lowerBoundCount = 0;
        std::size_t upperBoundCount = 0;

        [[nodiscard]] bool pairsItsBounds() const { return commonCoefficient == 1 && !isInDivisibility; }
        [[nodiscard]] auto rank() const { return std::tuple(!pairsItsBounds(), commonCoefficient, lowerBoundCount * (pairsItsBounds() ? upperBoundCount : 1)); }
    };

    void spendSteps(std::size_t count)
    {
        stepCount = sumWithoutOverflow(stepCount, static_cast<Integer>(count)).value_or(std::numeric_limits<Integer>::max());
        if (stepCount > maximumSteps) {
            throw SolverLimitExceeded("Algex: a linear condition takes the solver too many steps");
        }
    }

    // Adds the atom unless it is always true or already there. False when the atom is always false.
    bool addTo(AtomConjunction& conjunction, ReducedAtom reducedAtom)
    {
        spendSteps(conjunction.size() + 1);
        if (reducedAtom.truth == Truth::DependsOnTheUnknowns && std::ranges::find(conjunction, reducedAtom.atom) == conjunction.end()) {
            conjunction.push_back(std::move(reducedAtom.atom));
        }
        return reducedAtom.truth != Truth::AlwaysFalse;
    }

    // ─── From a formula to conjunctions ──────────────────────────────────────

    // Walks the formula as its disjunctive normal form. What must hold whatever the choices is gathered first; if that
    // alone has no solution the walk stops there. Then one disjunction is settled, each of its operands in turn.
    bool someConjunctionHasSolution(std::vector<const Formula*> formulasToSatisfy, AtomConjunction atoms)
    {
        std::optional<std::vector<const Formula*>> disjunctionsToSettle = gatherWhatHoldsWhateverTheChoices(std::move(formulasToSatisfy), atoms);
        if (!disjunctionsToSettle || !conjunctionHasSolution(atoms)) {
            return false;
        }
        return disjunctionsToSettle->empty() || someOperandOfTheLastDisjunctionGivesSolution(std::move(*disjunctionsToSettle), atoms);
    }

    // Adds the atoms of the formulas to the conjunction and returns their disjunctions; nothing when a formula is false.
    std::optional<std::vector<const Formula*>> gatherWhatHoldsWhateverTheChoices(std::vector<const Formula*> formulasToSatisfy, AtomConjunction& atoms)
    {
        std::vector<const Formula*> disjunctionsToSettle;
        while (!formulasToSatisfy.empty()) {
            const Formula& formula = *formulasToSatisfy.back();
            formulasToSatisfy.pop_back();
            switch (formula.kind) {
            case Formula::Kind::True: break;
            case Formula::Kind::False: return std::nullopt;
            case Formula::Kind::Atom: addTo(atoms, {Truth::DependsOnTheUnknowns, formula.atom}); break;
            case Formula::Kind::AllOf:
                for (const Formula& operand : formula.operands) {
                    formulasToSatisfy.push_back(&operand);
                }
                break;
            case Formula::Kind::AnyOf: disjunctionsToSettle.push_back(&formula); break;
            }
        }
        return disjunctionsToSettle;
    }

    bool someOperandOfTheLastDisjunctionGivesSolution(std::vector<const Formula*> disjunctionsToSettle, const AtomConjunction& atoms)
    {
        if (++settledDisjunctionCount > maximumDisjunctionsSettledAtOnce) {
            throw SolverLimitExceeded("Algex: a linear condition combines too many disjunctions for the solver");
        }
        const Formula& disjunction = *disjunctionsToSettle.back();
        disjunctionsToSettle.pop_back();
        const bool someOperandGivesSolution = std::ranges::any_of(disjunction.operands, [&](const Formula& operand) {
            std::vector<const Formula*> formulasWithThisOperand = disjunctionsToSettle;
            formulasWithThisOperand.push_back(&operand);
            return someConjunctionHasSolution(std::move(formulasWithThisOperand), atoms);
        });
        --settledDisjunctionCount;
        return someOperandGivesSolution;
    }

    // ─── One conjunction, one unknown at a time ──────────────────────────────

    bool conjunctionHasSolution(const AtomConjunction& everyAtom)
    {
        if (everyAtom.empty()) {
            return true;
        }
        spendSteps(everyAtom.size());
        const AtomConjunction atoms = withTheTightestBoundsOnly(everyAtom);
        const UnknownToEliminate choice = unknownToEliminateFirst(atoms);
        if (choice.hasUnitCoefficientsAndNoDivisibility) {
            const std::optional<AtomConjunction> withoutTheUnknown = withBoundsPaired(atoms, choice.unknown);
            return withoutTheUnknown && conjunctionHasSolution(*withoutTheUnknown);
        }
        return someValueOfUnknownGivesSolution(atoms, choice.unknown);
    }

    // The unknown of an inequality that mentions one unknown only: such an atom bounds it by a number.
    [[nodiscard]] std::optional<std::size_t> unknownBoundedByANumber(const Atom& atom) const
    {
        if (atom.relation != Relation::AtMostZero) {
            return std::nullopt;
        }
        std::optional<std::size_t> onlyUnknown;
        for (std::size_t unknown = 0; unknown < unknownCount; ++unknown) {
            if (atom.form.coefficients[unknown] == 0) {
                continue;
            }
            if (onlyUnknown) {
                return std::nullopt;
            }
            onlyUnknown = unknown;
        }
        return onlyUnknown;
    }

    // coefficient × unknown + constant <= 0
    [[nodiscard]] Atom boundOfUnknownByANumber(std::size_t unknown, Integer coefficient, Integer constant) const
    {
        Atom bound;
        bound.form.coefficients.assign(unknownCount, 0);
        bound.form.coefficients[unknown] = coefficient;
        bound.form.constant = constant;
        return bound;
    }

    // Among the atoms that bound one unknown by a number,  number <= unknown  or  unknown <= number,  only the tightest
    // on each side matters. An atom in lowest terms that mentions one unknown has coefficient 1 or -1.
    AtomConjunction withTheTightestBoundsOnly(const AtomConjunction& atoms) const
    {
        struct TightestBounds {
            std::optional<Integer> constantOfTheLowerBound;
            std::optional<Integer> constantOfTheUpperBound;
        };
        std::vector<TightestBounds> tightestBoundsOf(unknownCount);
        AtomConjunction kept;
        kept.reserve(atoms.size());
        for (const Atom& atom : atoms) {
            const std::optional<std::size_t> unknown = unknownBoundedByANumber(atom);
            if (!unknown) {
                kept.push_back(atom);
                continue;
            }
            const bool isLowerBound = atom.form.coefficients[*unknown] < 0;
            std::optional<Integer>& tightestConstant = isLowerBound ? tightestBoundsOf[*unknown].constantOfTheLowerBound : tightestBoundsOf[*unknown].constantOfTheUpperBound;
            tightestConstant = tightestConstant ? std::max(*tightestConstant, atom.form.constant) : atom.form.constant;
        }
        for (std::size_t unknown = 0; unknown < unknownCount; ++unknown) {
            if (const std::optional<Integer> constant = tightestBoundsOf[unknown].constantOfTheLowerBound) {
                kept.push_back(boundOfUnknownByANumber(unknown, -1, *constant));
            }
            if (const std::optional<Integer> constant = tightestBoundsOf[unknown].constantOfTheUpperBound) {
                kept.push_back(boundOfUnknownByANumber(unknown, 1, *constant));
            }
        }
        return kept;
    }

    [[nodiscard]] std::vector<CostOfUnknown> costOfEachUnknown(const AtomConjunction& atoms) const
    {
        std::vector<CostOfUnknown> costs(unknownCount);
        for (const Atom& atom : atoms) {
            for (std::size_t unknown = 0; unknown < unknownCount; ++unknown) {
                const Integer coefficient = atom.form.coefficients[unknown];
                if (coefficient == 0) {
                    continue;
                }
                CostOfUnknown& cost = costs[unknown];
                const Integer magnitude = magnitudeOf(coefficient);
                cost.isMentioned = true;
                const Integer coefficientWithoutTheCommonPart = cost.commonCoefficient / std::gcd(cost.commonCoefficient, magnitude);
                cost.commonCoefficient = productWithoutOverflow(coefficientWithoutTheCommonPart, magnitude).value_or(std::numeric_limits<Integer>::max());
                if (atom.relation != Relation::AtMostZero) {
                    cost.isInDivisibility = true;
                } else if (coefficient < 0) {
                    ++cost.lowerBoundCount;
                } else {
                    ++cost.upperBoundCount;
                }
            }
        }
        return costs;
    }

    // The unknown whose elimination splits the conjunction the least: one that pairs its bounds if there is one,
    // otherwise the one with the smallest common coefficient. Every atom mentions an unknown, so there is one to choose.
    UnknownToEliminate unknownToEliminateFirst(const AtomConjunction& atoms) const
    {
        const std::vector<CostOfUnknown> costs = costOfEachUnknown(atoms);
        std::size_t cheapest = unknownCount;
        for (std::size_t unknown = 0; unknown < unknownCount; ++unknown) {
            if (costs[unknown].isMentioned && (cheapest == unknownCount || costs[unknown].rank() < costs[cheapest].rank())) {
                cheapest = unknown;
            }
        }
        return {cheapest, costs[cheapest].pairsItsBounds()};
    }

    static BoundsOfUnknown boundsOf(const AtomConjunction& atoms, std::size_t unknown)
    {
        BoundsOfUnknown bounds;
        for (const Atom& atom : atoms) {
            const Integer coefficient = atom.form.coefficients[unknown];
            if (coefficient == 0) {
                continue;
            }
            if (atom.relation != Relation::AtMostZero) {
                bounds.periodOfDivisibilities = leastCommonMultiple(bounds.periodOfDivisibilities, atom.divisor);
            } else if (coefficient < 0) {
                bounds.lowerBounds.push_back(withoutUnknown(atom.form, unknown));
            } else {
                bounds.oppositesOfUpperBounds.push_back(withoutUnknown(atom.form, unknown));
            }
        }
        return bounds;
    }

    // Exact for an integer unknown of coefficient 1 or -1: a value exists between its bounds exactly when every lower
    // bound is at most every upper bound.
    std::optional<AtomConjunction> withBoundsPaired(const AtomConjunction& atoms, std::size_t unknown)
    {
        AtomConjunction withoutTheUnknown;
        for (const Atom& atom : atoms) {
            if (atom.form.coefficients[unknown] == 0) {
                withoutTheUnknown.push_back(atom);
            }
        }
        const BoundsOfUnknown bounds = boundsOf(atoms, unknown);
        for (const LinearForm& lowerBound : bounds.lowerBounds) {
            for (const LinearForm& oppositeOfUpperBound : bounds.oppositesOfUpperBounds) {
                if (!addTo(withoutTheUnknown, reducedInequality(sumOfForms(lowerBound, oppositeOfUpperBound)))) {
                    return std::nullopt;
                }
            }
        }
        return withoutTheUnknown;
    }

    // Cooper's step on a conjunction. The unknown is first replaced by its product with the common coefficient, which
    // must then be a multiple of that coefficient. If some value suits, one does among: each lower bound, and the
    // values that follow it within one period of the divisibility atoms. There is a lower bound: the least value that
    // the unknown may take.
    bool someValueOfUnknownGivesSolution(const AtomConjunction& atoms, std::size_t unknown)
    {
        const AtomConjunction rescaled = withUnitCoefficient(atoms, unknown);
        const BoundsOfUnknown bounds = boundsOf(rescaled, unknown);
        if (const std::optional<bool> answer = answerOfBoundsThatDifferByANumber(rescaled, unknown, bounds)) {
            return *answer;
        }
        return someValueFromALowerBoundGivesSolution(rescaled, unknown, bounds);
    }

    // A lower bound above an upper bound leaves no value, and a lower bound equal to an upper bound leaves one: both
    // settle the question, and are seen at once when the two bounds differ by a number.
    std::optional<bool> answerOfBoundsThatDifferByANumber(const AtomConjunction& rescaled, std::size_t unknown, const BoundsOfUnknown& bounds)
    {
        for (const LinearForm& lowerBound : bounds.lowerBounds) {
            for (const LinearForm& oppositeOfUpperBound : bounds.oppositesOfUpperBounds) {
                const LinearForm lowerMinusUpper = sumOfForms(lowerBound, oppositeOfUpperBound);
                if (!mentionsNoUnknown(lowerMinusUpper) || lowerMinusUpper.constant < 0) {
                    continue;
                }
                return lowerMinusUpper.constant == 0 && valueGivesSolution(rescaled, unknown, lowerBound);
            }
        }
        return std::nullopt;
    }

    // When every lower bound is a number, the greatest one stands for all.
    bool someValueFromALowerBoundGivesSolution(const AtomConjunction& rescaled, std::size_t unknown, BoundsOfUnknown bounds)
    {
        if (std::ranges::all_of(bounds.lowerBounds, mentionsNoUnknown)) {
            const LinearForm greatest = *std::ranges::max_element(bounds.lowerBounds, {}, &LinearForm::constant);
            bounds.lowerBounds = {greatest};
        }
        for (const LinearForm& lowerBound : bounds.lowerBounds) {
            LinearForm value = lowerBound;
            for (Integer step = 0; step < bounds.periodOfDivisibilities; ++step) {
                if (valueGivesSolution(rescaled, unknown, value)) {
                    return true;
                }
                value.constant = checkedSum(value.constant, 1);
            }
        }
        return false;
    }

    static Integer commonCoefficientOf(const AtomConjunction& atoms, std::size_t unknown)
    {
        Integer commonCoefficient = 1;
        for (const Atom& atom : atoms) {
            if (atom.form.coefficients[unknown] != 0) {
                commonCoefficient = leastCommonMultiple(commonCoefficient, magnitudeOf(atom.form.coefficients[unknown]));
            }
        }
        return commonCoefficient;
    }

    // The atom once the unknown stands for its product with the common coefficient: an inequality keeps the sign of
    // its coefficient, which becomes 1 or -1, and a divisibility atom is scaled until its coefficient is 1.
    static Atom withUnknownScaledTo(Integer commonCoefficient, const Atom& atom, std::size_t unknown)
    {
        const Integer coefficient = atom.form.coefficients[unknown];
        const Integer factor = commonCoefficient / magnitudeOf(coefficient);
        if (atom.relation == Relation::AtMostZero) {
            Atom rescaled{Relation::AtMostZero, 1, scaledBy(atom.form, factor)};
            rescaled.form.coefficients[unknown] = coefficient < 0 ? -1 : 1;
            return rescaled;
        }
        Atom rescaled{atom.relation, checkedProduct(atom.divisor, factor), scaledBy(atom.form, coefficient > 0 ? factor : -factor)};
        rescaled.form.coefficients[unknown] = 1;
        return rescaled;
    }

    // The same conjunction once the unknown stands for its product with the least common multiple of its coefficients,
    // of which it must then be a multiple.
    AtomConjunction withUnitCoefficient(const AtomConjunction& atoms, std::size_t unknown) const
    {
        const Integer commonCoefficient = commonCoefficientOf(atoms, unknown);
        AtomConjunction rescaled;
        rescaled.reserve(atoms.size() + 1);
        for (const Atom& atom : atoms) {
            rescaled.push_back(atom.form.coefficients[unknown] == 0 ? atom : withUnknownScaledTo(commonCoefficient, atom, unknown));
        }
        if (commonCoefficient > 1) {
            Atom isMultipleOfTheCoefficient{Relation::Divisible, commonCoefficient, {}};
            isMultipleOfTheCoefficient.form.coefficients.assign(unknownCount, 0);
            isMultipleOfTheCoefficient.form.coefficients[unknown] = 1;
            rescaled.push_back(std::move(isMultipleOfTheCoefficient));
        }
        return rescaled;
    }

    // Whether the conjunction has a solution once the unknown, of coefficient 1 or -1, takes the value.
    bool valueGivesSolution(const AtomConjunction& atoms, std::size_t unknown, const LinearForm& value)
    {
        AtomConjunction withTheValue;
        withTheValue.reserve(atoms.size());
        for (const Atom& atom : atoms) {
            const Integer coefficient = atom.form.coefficients[unknown];
            if (coefficient == 0) {
                withTheValue.push_back(atom);
            } else if (!addTo(withTheValue, reduced(atom.relation, sumOfForms(withoutUnknown(atom.form, unknown), scaledBy(value, coefficient)), atom.divisor))) {
                return false;
            }
        }
        return conjunctionHasSolution(withTheValue);
    }

    static constexpr std::size_t maximumDisjunctionsSettledAtOnce = 1000;

    std::size_t unknownCount;
    Integer maximumSteps;
    Integer stepCount = 0;
    std::size_t settledDisjunctionCount = 0;
};

// ─── Answers without elimination ─────────────────────────────────────────────

enum class Extreme : unsigned char {
    Least,
    Greatest,
};

// Nothing when it leaves the range of integers.
std::optional<bool> isAboveZero(Extreme extreme, const LinearExpression& expression, std::span<const AllowedValues> allowedValues)
{
    std::optional<Integer> value = expression.constant;
    for (const ScaledVariable& scaled : expression.scaledVariables) {
        if (scaled.variable >= allowedValues.size()) {
            return std::nullopt;
        }
        const AllowedValues allowed = allowedValues[scaled.variable];
        const bool takesTheGreatestOne = (scaled.coefficient > 0) == (extreme == Extreme::Greatest);
        if (takesTheGreatestOne && allowed.most == AllowedValues::withoutLimit) {
            return extreme == Extreme::Greatest;
        }
        const std::optional<Integer> term = productWithoutOverflow(scaled.coefficient, takesTheGreatestOne ? allowed.most : allowed.least);
        value = value && term ? sumWithoutOverflow(*value, *term) : std::nullopt;
    }
    return value ? std::optional(*value > 0) : std::nullopt;
}

class SearchOfTheTruth {
public:
    SearchOfTheTruth(const KernelPattern& kernelPattern, std::span<const AllowedValues> allowedValuesOfVariables)
        : pattern(kernelPattern)
        , allowedValues(allowedValuesOfVariables)
    {
    }

    [[nodiscard]] TruthOfACondition of(ConditionIndex condition) const
    {
        return std::visit(
            Overloaded{
                [&](const AtMostZero& atMostZero) { return ofAtMostZero(atMostZero.expression); },
                [&](const Conjunction& conjunction) { return ofConjunction(conjunction.operands); },
                [&](const Disjunction& disjunction) { return ofDisjunction(disjunction.operands); },
                [&](const Negation& negation) { return oppositeOf(of(negation.operand)); },
            },
            pattern.conditions[condition]);
    }

private:
    static constexpr TruthOfACondition always{.holdsSomewhere = true, .failsSomewhere = false};
    static constexpr TruthOfACondition never{.holdsSomewhere = false, .failsSomewhere = true};

    [[nodiscard]] TruthOfACondition ofAtMostZero(const LinearExpression& expression) const
    {
        const std::optional<bool> greatestIsAbove = isAboveZero(Extreme::Greatest, expression, allowedValues);
        if (greatestIsAbove == false) {
            return always;
        }
        const std::optional<bool> leastIsAbove = isAboveZero(Extreme::Least, expression, allowedValues);
        if (leastIsAbove == true) {
            return never;
        }
        return {.holdsSomewhere = leastIsAbove ? std::optional(true) : std::nullopt, .failsSomewhere = greatestIsAbove};
    }

    [[nodiscard]] TruthOfACondition ofConjunction(const std::vector<ConditionIndex>& operands) const
    {
        TruthOfACondition together = always;
        for (auto operand = operands.begin(); operand != operands.end() && together != never; ++operand) {
            together = ofBothTogether(together, of(*operand));
        }
        return together;
    }

    // It fails where all of them fail together.
    [[nodiscard]] TruthOfACondition ofDisjunction(const std::vector<ConditionIndex>& operands) const
    {
        TruthOfACondition opposite = always;
        for (auto operand = operands.begin(); operand != operands.end() && opposite != never; ++operand) {
            opposite = ofBothTogether(opposite, oppositeOf(of(*operand)));
        }
        return oppositeOf(opposite);
    }

    // Two conditions that each hold for some values may hold for different ones.
    static TruthOfACondition ofBothTogether(const TruthOfACondition& first, const TruthOfACondition& second)
    {
        if (first == always) {
            return second;
        }
        if (second == always) {
            return first;
        }
        const bool oneNeverHolds = first.holdsSomewhere == false || second.holdsSomewhere == false;
        const bool oneFails = first.failsSomewhere == true || second.failsSomewhere == true;
        return {.holdsSomewhere = oneNeverHolds ? std::optional(false) : std::nullopt, .failsSomewhere = oneFails ? std::optional(true) : std::nullopt};
    }

    static TruthOfACondition oppositeOf(const TruthOfACondition& truth) { return {.holdsSomewhere = truth.failsSomewhere, .failsSomewhere = truth.holdsSomewhere}; }

    const KernelPattern& pattern;
    std::span<const AllowedValues> allowedValues;
};

}

std::optional<AllowedValues> valuesInBoth(AllowedValues first, AllowedValues second)
{
    const AllowedValues both{std::max(first.least, second.least), std::min(first.most, second.most)};
    return both.least <= both.most ? std::optional(both) : std::nullopt;
}

std::optional<AllowedValues> valuesInEither(AllowedValues first, AllowedValues second)
{
    const auto [low, high] = std::ranges::minmax(first, second);
    const bool someValueLiesBetween = low.most < high.least - 1;
    return someValueLiesBetween ? std::nullopt : std::optional(AllowedValues{low.least, std::max(low.most, high.most)});
}

std::optional<ValuationBox> intersectionOf(const ValuationBox& first, const ValuationBox& second)
{
    for (std::size_t variable = 0; variable < first.size(); ++variable) {
        if (!valuesInBoth(first[variable], second[variable])) {
            return std::nullopt;
        }
    }
    ValuationBox common(first.size());
    for (std::size_t variable = 0; variable < first.size(); ++variable) {
        common[variable] = *valuesInBoth(first[variable], second[variable]);
    }
    return common;
}

bool conditionHasSolution(const KernelPattern& pattern, ConditionIndex condition, std::span<const AllowedValues> allowedValues, Integer maximumSteps)
{
    return answerOfTheSolver(pattern, condition, allowedValues, maximumSteps).hasSolution;
}

AnswerOfTheSolver answerOfTheSolver(const KernelPattern& pattern, ConditionIndex condition, std::span<const AllowedValues> allowedValues, Integer maximumSteps)
{
    const ConditionReader reader(pattern, condition, allowedValues);
    ConjunctionSolver solver(reader.numberOfUnknowns(), maximumSteps);
    const bool hasSolution = solver.formulaHasSolution(reader.formulaOfTheConditionInsideTheBox());
    return {hasSolution, solver.stepsTaken()};
}

TruthOfACondition truthByTheExtremeValues(const KernelPattern& pattern, ConditionIndex condition, std::span<const AllowedValues> allowedValues)
{
    return SearchOfTheTruth(pattern, allowedValues).of(condition);
}

}
