# Algex

**Algex** is a Python library for matching strings using **algebraic expressions**, inspired by regular expressions but extended with variables and arithmetic conditions. It allows creating type-2 (context-free) patterns with mathematical constraints on repetitions.  

## Features

- Define patterns with **letters or repeated groups** and assign them to variables.
- Express **conditions on the variables** (e.g., `p == n + m`).
- Supports:
  - `a{n}` : repeat the letter `a` `n` times
  - `(bc){k}` : repeat the group `bc` `k` times
- Conditions are evaluated after matching to ensure constraints are satisfied.

## Installation

Not yet on PyPI. Clone the repository and import the class:

```python
from algex import Algex
```

# Usage
```
from algex import Algex

# Define a pattern with a condition
pattern = "a{n}b{m}a{p}"
condition = "p == n + m"

alg = Algex(pattern, condition)

# Test strings
print(alg.match("aaabbbaaaaaa"))  # True
print(alg.match("aaabbbaaaa"))    # False
```
