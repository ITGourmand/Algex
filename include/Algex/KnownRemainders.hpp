#pragma once

#include "Algex/Kernel.hpp"
#include "Algex/LinearConstraintSolver.hpp"

namespace Algex {

// The box once each remainder of the rule whose dividend has one value there is given its own value, with its quotient. The
// condition leaves them no other.
[[nodiscard]] ValuationBox withTheKnownRemainders(ValuationBox box, const KernelRule& rule);

}
