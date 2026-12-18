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

std::optional<ValuationBox> intersectionOf(const ValuationBox& first, const ValuationBox& second)
{
    ValuationBox common(first.size());
    for (std::size_t variable = 0; variable < first.size(); ++variable) {
        const AllowedValues& one = first[variable];
        const AllowedValues& other = second[variable];
        if (one.isExact && other.isExact) {
            if (one.least != other.least) {
                return std::nullopt;
            }
            common[variable] = one;
        } else if (one.isExact || other.isExact) {
            const AllowedValues& exactValue = one.isExact ? one : other;
            const AllowedValues& fromLeastUp = one.isExact ? other : one;
            if (exactValue.least < fromLeastUp.least) {
                return std::nullopt;
            }
            common[variable] = exactValue;
        } else {
            common[variable] = {std::max(one.least, other.least), false};
        }
    }
    return common;
}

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

Integer flooredRemainder(Integer dividend, Integer positiveDivisor)
{
    const Integer remainder = dividend % positiveDivisor;
    return remainder < 0 ? remainder + positiveDivisor : remainder;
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

// The atom in lowest terms, or its truth value when no unknown is left in it.
ReducedAtom reduced(Relation relation, LinearForm form, Integer divisor = 1)
{
    Integer commonDivisor = relation == Relation::AtMostZero ? 0 : divisor;
    for (const Integer coefficient : form.coefficients) {
        commonDivisor = std::gcd(commonDivisor, magnitudeOf(coefficient));
    }
    if (relation == Relation::AtMostZero) {
        if (commonDivisor == 0) {
            return alwaysWhen(form.constant <= 0);
        }
        for (Integer& coefficient : form.coefficients) {
            coefficient /= commonDivisor;
        }
        form.constant = ceilingQuotient(form.constant, commonDivisor);
        return {Truth::DependsOnTheUnknowns, {relation, 1, std::move(form)}};
    }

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

template <class Visit>
void forEachAtom(const Formula& formula, const Visit& visit)
{
    if (formula.kind == Formula::Kind::Atom) {
        visit(formula.atom);
    }
    for (const Formula& operand : formula.operands) {
        forEachAtom(operand, visit);
    }
}

// The variables whose value is exact are replaced by it; the others are the unknowns.
class ConditionReader {
public:
    ConditionReader(const KernelPattern& kernelPattern, std::span<const AllowedValues> allowedValuesOfVariables)
        : pattern(kernelPattern)
        , allowedValues(allowedValuesOfVariables)
        , unknownOfVariable(allowedValuesOfVariables.size())
    {
        for (std::size_t variable = 0; variable < allowedValues.size(); ++variable) {
            if (!allowedValues[variable].isExact) {
                unknownOfVariable[variable] = unknownCount++;
            }
        }
    }

    [[nodiscard]] std::size_t numberOfUnknowns() const { return unknownCount; }

    // The condition, together with  least <= unknown  for every unknown it mentions.
    [[nodiscard]] Formula formulaOfTheConditionInsideTheBox(ConditionIndex condition) const
    {
        Formula written = formulaOf(condition, false);
        std::vector<bool> isMentioned(unknownCount, false);
        forEachAtom(written, [&](const Atom& atom) {
            for (std::size_t unknown = 0; unknown < unknownCount; ++unknown) {
                isMentioned[unknown] = isMentioned[unknown] || atom.form.coefficients[unknown] != 0;
            }
        });
        if (static_cast<std::size_t>(std::ranges::count(isMentioned, true)) > maximumUnknownsOfOneCondition) {
            throw SolverLimitExceeded("Algex: a linear condition has too many unknowns for the reference solver");
        }
        std::vector<Formula> requirements;
        for (std::size_t variable = 0; variable < allowedValues.size(); ++variable) {
            if (unknownOfVariable[variable] && isMentioned[*unknownOfVariable[variable]]) {
                LinearForm leastMinusUnknown = constantForm(allowedValues[variable].least);
                leastMinusUnknown.coefficients[*unknownOfVariable[variable]] = -1;
                requirements.push_back(Algex::formulaOf(reduced(Relation::AtMostZero, std::move(leastMinusUnknown))));
            }
        }
        requirements.push_back(std::move(written));
        return combinationOf(Formula::Kind::AllOf, std::move(requirements));
    }

private:
    [[nodiscard]] Formula formulaOf(ConditionIndex condition, bool isNegated) const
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
                    return Algex::formulaOf(reduced(Relation::AtMostZero, std::move(form)));
                },
                [&](const Conjunction& conjunction) { return combinationOf(kindOfConjunction, formulasOf(conjunction.operands)); },
                [&](const Disjunction& disjunction) { return combinationOf(kindOfDisjunction, formulasOf(disjunction.operands)); },
                [&](const Negation& negation) { return formulaOf(negation.operand, !isNegated); },
            },
            pattern.conditions[condition]);
    }

    [[nodiscard]] LinearForm constantForm(Integer constant) const
    {
        LinearForm form;
        form.coefficients.assign(unknownCount, 0);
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
    std::span<const AllowedValues> allowedValues;
    std::vector<std::optional<std::size_t>> unknownOfVariable;
    std::size_t unknownCount = 0;
};

// ─── Solutions of a conjunction of atoms ─────────────────────────────────────

// Decides a formula one conjunction of its disjunctive normal form at a time, and a conjunction one unknown at a time:
// each step replaces the conjunction by conjunctions without that unknown, one of which has a solution exactly when
// the conjunction has one.
class ConjunctionSolver {
public:
    explicit ConjunctionSolver(std::size_t numberOfUnknowns)
        : unknownCount(numberOfUnknowns)
    {
    }

    bool formulaHasSolution(const Formula& formula)
    {
        return someConjunctionHasSolution({&formula}, {});
    }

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

    void spendSteps(std::size_t count)
    {
        stepCount = sumWithoutOverflow(stepCount, static_cast<Integer>(count)).value_or(maximumStepsOfTheSolver + 1);
        if (stepCount > maximumStepsOfTheSolver) {
            throw SolverLimitExceeded("Algex: a linear condition takes the reference solver too many steps");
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

    // Walks the formula as its disjunctive normal form. What must hold whatever the choices is gathered first; if that
    // alone has no solution the walk stops there. Then one disjunction is settled, each of its operands in turn.
    bool someConjunctionHasSolution(std::vector<const Formula*> formulasToSatisfy, AtomConjunction atoms)
    {
        std::vector<const Formula*> disjunctionsToSettle;
        while (!formulasToSatisfy.empty()) {
            const Formula& formula = *formulasToSatisfy.back();
            formulasToSatisfy.pop_back();
            switch (formula.kind) {
            case Formula::Kind::True: break;
            case Formula::Kind::False: return false;
            case Formula::Kind::Atom: addTo(atoms, {Truth::DependsOnTheUnknowns, formula.atom}); break;
            case Formula::Kind::AllOf:
                for (const Formula& operand : formula.operands) {
                    formulasToSatisfy.push_back(&operand);
                }
                break;
            case Formula::Kind::AnyOf: disjunctionsToSettle.push_back(&formula); break;
            }
        }
        if (!conjunctionHasSolution(atoms)) {
            return false;
        }
        if (disjunctionsToSettle.empty()) {
            return true;
        }
        if (++settledDisjunctionCount > maximumDisjunctionsSettledAtOnce) {
            throw SolverLimitExceeded("Algex: a linear condition combines too many disjunctions for the reference solver");
        }
        const Formula& disjunction = *disjunctionsToSettle.back();
        disjunctionsToSettle.pop_back();
        bool someOperandGivesSolution = false;
        for (const Formula& operand : disjunction.operands) {
            std::vector<const Formula*> formulasWithThisOperand = disjunctionsToSettle;
            formulasWithThisOperand.push_back(&operand);
            if (someConjunctionHasSolution(std::move(formulasWithThisOperand), atoms)) {
                someOperandGivesSolution = true;
                break;
            }
        }
        --settledDisjunctionCount;
        return someOperandGivesSolution;
    }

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

    // Among the atoms that bound one unknown by a number,  number <= unknown  or  unknown <= number,  only the tightest
    // on each side matters. An atom in lowest terms that mentions one unknown has coefficient 1 or -1.
    AtomConjunction withTheTightestBoundsOnly(const AtomConjunction& atoms) const
    {
        struct TightestBounds {
            std::optional<Integer> constantOfTheLowerBound;
            std::optional<Integer> constantOfTheUpperBound;
        };
        const auto onlyUnknownOf = [&](const Atom& atom) -> std::optional<std::size_t> {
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
            return atom.relation == Relation::AtMostZero ? onlyUnknown : std::nullopt;
        };

        std::vector<TightestBounds> tightestBoundsOf(unknownCount);
        AtomConjunction kept;
        kept.reserve(atoms.size());
        for (const Atom& atom : atoms) {
            const std::optional<std::size_t> unknown = onlyUnknownOf(atom);
            if (!unknown) {
                kept.push_back(atom);
                continue;
            }
            std::optional<Integer>& tightestConstant = atom.form.coefficients[*unknown] < 0 ? tightestBoundsOf[*unknown].constantOfTheLowerBound : tightestBoundsOf[*unknown].constantOfTheUpperBound;
            tightestConstant = tightestConstant ? std::max(*tightestConstant, atom.form.constant) : atom.form.constant;
        }
        for (std::size_t unknown = 0; unknown < unknownCount; ++unknown) {
            const auto keepBound = [&](std::optional<Integer> constant, Integer coefficient) {
                if (constant) {
                    Atom bound;
                    bound.form.coefficients.assign(unknownCount, 0);
                    bound.form.coefficients[unknown] = coefficient;
                    bound.form.constant = *constant;
                    kept.push_back(std::move(bound));
                }
            };
            keepBound(tightestBoundsOf[unknown].constantOfTheLowerBound, -1);
            keepBound(tightestBoundsOf[unknown].constantOfTheUpperBound, 1);
        }
        return kept;
    }

    // The unknown whose elimination splits the conjunction the least: one that pairs its bounds if there is one,
    // otherwise the one with the smallest common coefficient.
    UnknownToEliminate unknownToEliminateFirst(const AtomConjunction& atoms) const
    {
        struct Cost {
            bool isMentioned = false;
            bool isInDivisibility = false;
            Integer commonCoefficient = 1;
            std::size_t lowerBoundCount = 0;
            std::size_t upperBoundCount = 0;

            [[nodiscard]] bool pairsItsBounds() const { return commonCoefficient == 1 && !isInDivisibility; }
            [[nodiscard]] auto rank() const { return std::tuple(!pairsItsBounds(), commonCoefficient, lowerBoundCount * (pairsItsBounds() ? upperBoundCount : 1)); }
        };
        std::vector<Cost> costs(unknownCount);
        for (const Atom& atom : atoms) {
            for (std::size_t unknown = 0; unknown < unknownCount; ++unknown) {
                const Integer coefficient = atom.form.coefficients[unknown];
                if (coefficient == 0) {
                    continue;
                }
                Cost& cost = costs[unknown];
                const Integer magnitude = magnitudeOf(coefficient);
                cost.isMentioned = true;
                cost.commonCoefficient = productWithoutOverflow(cost.commonCoefficient / std::gcd(cost.commonCoefficient, magnitude), magnitude).value_or(std::numeric_limits<Integer>::max());
                if (atom.relation != Relation::AtMostZero) {
                    cost.isInDivisibility = true;
                } else if (coefficient < 0) {
                    ++cost.lowerBoundCount;
                } else {
                    ++cost.upperBoundCount;
                }
            }
        }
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
                if (!addTo(withoutTheUnknown, reduced(Relation::AtMostZero, sumOfForms(lowerBound, oppositeOfUpperBound)))) {
                    return std::nullopt;
                }
            }
        }
        return withoutTheUnknown;
    }

    // Cooper's step on a conjunction. The unknown is first replaced by its product with the common coefficient, which
    // must then be a multiple of that coefficient. If some value suits, one does among: each lower bound, and the
    // values that follow it within one period of the divisibility atoms.
    bool someValueOfUnknownGivesSolution(const AtomConjunction& atoms, std::size_t unknown)
    {
        const AtomConjunction rescaled = withUnitCoefficient(atoms, unknown);
        BoundsOfUnknown bounds = boundsOf(rescaled, unknown);

        for (const LinearForm& lowerBound : bounds.lowerBounds) {
            for (const LinearForm& oppositeOfUpperBound : bounds.oppositesOfUpperBounds) {
                const LinearForm lowerMinusUpper = sumOfForms(lowerBound, oppositeOfUpperBound);
                if (!mentionsNoUnknown(lowerMinusUpper)) {
                    continue;
                }
                if (lowerMinusUpper.constant > 0) {
                    return false;
                }
                if (lowerMinusUpper.constant == 0) {
                    return valueGivesSolution(rescaled, unknown, lowerBound, false);
                }
            }
        }

        if (bounds.lowerBounds.empty()) {
            LinearForm residue;
            residue.coefficients.assign(unknownCount, 0);
            for (residue.constant = 0; residue.constant < bounds.periodOfDivisibilities; ++residue.constant) {
                if (valueGivesSolution(rescaled, unknown, residue, true)) {
                    return true;
                }
            }
            return false;
        }

        if (std::ranges::all_of(bounds.lowerBounds, mentionsNoUnknown)) {
            const LinearForm greatest = *std::ranges::max_element(bounds.lowerBounds, {}, &LinearForm::constant);
            bounds.lowerBounds = {greatest};
        }
        for (const LinearForm& lowerBound : bounds.lowerBounds) {
            LinearForm value = lowerBound;
            for (Integer step = 0; step < bounds.periodOfDivisibilities; ++step) {
                if (valueGivesSolution(rescaled, unknown, value, false)) {
                    return true;
                }
                value.constant = checkedSum(value.constant, 1);
            }
        }
        return false;
    }

    // The same conjunction once the unknown stands for its product with the least common multiple of its coefficients:
    // the coefficient becomes 1 or -1 in the inequalities and 1 in the divisibility atoms.
    AtomConjunction withUnitCoefficient(const AtomConjunction& atoms, std::size_t unknown) const
    {
        Integer commonCoefficient = 1;
        for (const Atom& atom : atoms) {
            if (atom.form.coefficients[unknown] != 0) {
                commonCoefficient = leastCommonMultiple(commonCoefficient, magnitudeOf(atom.form.coefficients[unknown]));
            }
        }
        AtomConjunction rescaled;
        rescaled.reserve(atoms.size() + 1);
        for (const Atom& atom : atoms) {
            const Integer coefficient = atom.form.coefficients[unknown];
            if (coefficient == 0) {
                rescaled.push_back(atom);
                continue;
            }
            const bool isInequality = atom.relation == Relation::AtMostZero;
            const Integer factor = commonCoefficient / magnitudeOf(coefficient);
            Atom rescaledAtom{atom.relation, isInequality ? 1 : checkedProduct(atom.divisor, factor), scaledBy(atom.form, isInequality || coefficient > 0 ? factor : -factor)};
            rescaledAtom.form.coefficients[unknown] = isInequality && coefficient < 0 ? -1 : 1;
            rescaled.push_back(std::move(rescaledAtom));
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
    // Far below every bound, the upper bounds hold whatever the value, and only the divisibility atoms look at it.
    bool valueGivesSolution(const AtomConjunction& atoms, std::size_t unknown, const LinearForm& value, bool isFarBelowEveryBound)
    {
        AtomConjunction withTheValue;
        withTheValue.reserve(atoms.size());
        for (const Atom& atom : atoms) {
            const Integer coefficient = atom.form.coefficients[unknown];
            if (coefficient == 0) {
                withTheValue.push_back(atom);
            } else if (isFarBelowEveryBound && atom.relation == Relation::AtMostZero) {
                continue;
            } else if (!addTo(withTheValue, reduced(atom.relation, sumOfForms(withoutUnknown(atom.form, unknown), scaledBy(value, coefficient)), atom.divisor))) {
                return false;
            }
        }
        return conjunctionHasSolution(withTheValue);
    }

    static constexpr std::size_t maximumDisjunctionsSettledAtOnce = 1000;

    std::size_t unknownCount;
    Integer stepCount = 0;
    std::size_t settledDisjunctionCount = 0;
};

}

bool conditionHasSolution(const KernelPattern& pattern, const KernelRule& rule, std::span<const AllowedValues> allowedValues)
{
    const ConditionReader reader(pattern, allowedValues);
    return ConjunctionSolver(reader.numberOfUnknowns()).formulaHasSolution(reader.formulaOfTheConditionInsideTheBox(rule.condition));
}

}
