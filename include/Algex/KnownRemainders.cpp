#include "Algex/KnownRemainders.hpp"

#include "Algex/Integer.hpp"
#include "Algex/LinearExpression.hpp"

#include <algorithm>
#include <optional>

namespace Algex {

namespace {

// Nothing when some variable has several values, or when the sum leaves the range of integers.
std::optional<Integer> onlyValueOf(const LinearExpression& expression, const ValuationBox& box)
{
    std::optional<Integer> value = expression.constant;
    for (const ScaledVariable& scaled : expression.scaledVariables) {
        const AllowedValues allowed = box[scaled.variable];
        const std::optional<Integer> term = allowed.isExact() ? productWithoutOverflow(scaled.coefficient, allowed.least) : std::nullopt;
        value = value && term ? sumWithoutOverflow(*value, *term) : std::nullopt;
    }
    return value;
}

void restrictTo(Integer value, VariableIndex variable, ValuationBox& box)
{
    if (box[variable].isEveryValue()) {
        box[variable] = AllowedValues::exactly(value);
    }
}

}

ValuationBox withTheKnownRemainders(ValuationBox box, const KernelRule& rule)
{
    for (const Remainder& remainder : rule.remainders) {
        const std::optional<Integer> dividend = onlyValueOf(remainder.dividend, box);
        const std::optional<Integer> quotient = dividend ? std::optional(flooredQuotient(*dividend, remainder.divisor)) : std::nullopt;
        const std::optional<Integer> oppositeOfTheQuotient = quotient ? differenceWithoutOverflow(0, *quotient) : std::nullopt;
        if (oppositeOfTheQuotient) {
            restrictTo(flooredRemainder(*dividend, remainder.divisor), remainder.variable, box);
            restrictTo(std::max(*quotient, Integer{0}), remainder.quotient.front(), box);
            restrictTo(std::max(*oppositeOfTheQuotient, Integer{0}), remainder.quotient.back(), box);
        }
    }
    return box;
}

}
