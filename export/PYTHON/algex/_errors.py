from __future__ import annotations

from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from ._algex import Source


class AlgexError(Exception):
    """Base class of the errors raised by Algex."""


class CompileError(AlgexError, ValueError):
    """The pattern or its condition is invalid: msg, pos and source tell why and where."""

    msg: str
    pos: int
    source: Source
    pattern: str | bytes
    where: str | bytes

    def __init__(self, description: str, msg: str, pos: int, source: Source, pattern: str | bytes, where: str | bytes) -> None:
        super().__init__(description, msg, pos, source, pattern, where)
        self.msg = msg
        self.pos = pos
        self.source = source
        self.pattern = pattern
        self.where = where

    def __str__(self) -> str:
        return str(self.args[0])


class BudgetExceeded(AlgexError, RuntimeError):
    """The matching needed more backtracking than max_backtracks allows."""
