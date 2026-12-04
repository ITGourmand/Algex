"""Algex: regular expressions extended with algebraic variables, typed captures and conditions."""

from ._algex import (
    Diagnostic,
    Explanation,
    ExplanationDetail,
    Match,
    MatchIterator,
    Pattern,
    Severity,
    Source,
    __version__,
    compile,
)
from ._errors import AlgexError, BudgetExceeded, CompileError

__all__ = [
    "AlgexError",
    "BudgetExceeded",
    "CompileError",
    "Diagnostic",
    "Explanation",
    "ExplanationDetail",
    "Match",
    "MatchIterator",
    "Pattern",
    "Severity",
    "Source",
    "__version__",
    "compile",
]
