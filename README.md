# Algex

A small pattern language: regular expressions, named rules, and repetitions whose counts are variables tied by
linear conditions.

```
S   = '(' S ')' S | ''                              # balanced parentheses
ABC = 'a'{n} 'b'{n} 'c'{n}                          # three blocks of the same length
SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m         # a block as long as the two before it
```

The aim is a kernel that is very small, a meaning that is written down, and guarantees that are known. Power is not
the aim: the language is not Turing-complete, and whether a pattern accepts a word is always decidable.

This is a restart from an empty page. An earlier prototype of Algex had a Perl-like syntax and a broader scope;
none of its syntax or architecture is kept.

## A pattern in C++

```cpp
#include "Algex/Algex.hpp"

#include <print>
#include <string_view>

int main()
{
    constexpr std::string_view source = "SUM = 'a'{n} 'b'{m} 'a'{p} where p == n + m";
    const auto pattern = Algex::Pattern::compile(source);
    if (!pattern) {
        for (const Algex::Diagnostic& diagnostic : pattern.error()) {
            std::println("{}", Algex::describeDiagnostic(diagnostic, source));
        }
        return 1;
    }
    std::println("{}", pattern->accepts("aabaaa"));   // true
    std::println("{}", pattern->accepts("aabaa"));    // false
    std::print("{}", pattern->describeKernel());      // SUM = 'a'{n} 'b'{m} 'a'{p} where -n - m + p <= 0 and n + m - p <= 0
}
```

`src/main.cpp` is a demonstration: once built, `.build/Native/linux/bin/Algex` (`macos` or `windows` in place of
`linux` on those systems) shows five patterns, their kernel and what they accept.

## The library

Everything is in `include/Algex/`, headers and sources side by side.

| File | Role |
|---|---|
| `Kernel` | the five expressions, the conditions, the rules; the well-formedness check; the kernel printed as text |
| `PatternLexer`, `PatternParser`, `PatternSyntax` | the pattern text read into a tree, sugar included |
| `KernelTranslator` | the sugar rewritten into the kernel, and the static rules |
| `ReferenceRecognizer` | the equations of the semantics, applied to one word |
| `LinearConstraintSolver` | whether a linear condition has a solution in the natural numbers |
| `Pattern` | the three of them behind `compile` and `accepts` |
| `CharacterSet`, `Utf8`, `LinearExpression`, `Integer`, `Diagnostic`, `SourceSpan` | what the others stand on |

## Build and test

```sh
nix develop          # or: direnv allow. Without Nix: GCC 14 or later, or Clang 18 with libc++
make                 # everything this machine can build
make test            # builds, then runs every test suite
make benchmark       # builds, then prints the timings of the reference recognizer
```

These are all the commands, with `make linux`, `make windows` and `make macos` to build the programs for one system
only; the top of the `Makefile` lists them with their options. `make` builds these parts, and `make test` tests them:

| Part | Output | Tests |
|---|---|---|
| `linux` or `macos`, this system | `.build/Native/<system>/bin`: the program, `libAlgex.a`, the test runner, the benchmarks | `tests/*.cpp` |
| `windows` | the same in `.build/Native/windows/bin`, cross-compiled with MinGW | `tests/*.cpp`, through Wine |
| `python` | `.build/Python/<host>/bin/algex` (with type stubs) | `export/PYTHON/tests` |
| `web` | `.build/Web/<host>/bin/algex.mjs` (the WebAssembly inside) and `package.json` | `export/WEB/tests`, under Node |

A part whose tool this machine lacks is skipped with a message; `nix develop` on x86-64 Linux has every tool.

| Option | Effect |
|---|---|
| `DEBUG=1` | `-O0 -g3` with sanitizers, in `.build/Native/<system>-debug`; `make DEBUG=1 test` takes a few minutes |
| `ONLY="linux python"` | `make` and `make test` cover only the parts named, and a tool they lack is an error instead of a skipped part (what the CI uses) |
| `FILTER=text` | `make test` runs only the C++ tests whose name holds the text |
| `V=1` | shows the commands |

`rm -rf .build` starts again from nothing. `nix build` and `nix flake check` give the program and the library, after
the C++ tests.

Compiler flags: `-std=gnu++26 -O3 -Wall -Wextra -Wpedantic -Werror` (`gnu++2c` with Clang and Emscripten). The tools
can be chosen with `LINUX_CXX`, `MACOS_CXX`, `WINDOWS_CXX`, `PYTHON`, `EMXX` and `NODE`, for example
`make LINUX_CXX=g++-14`. The file `VERSION` sets `PROJECT_VERSION`; the release workflow writes it.

## Layout

```
docs/                        the semantics, the syntax, the decisions, the theory, the reference recognizer
include/Algex/               the library (.hpp and .cpp)
include/<Dependency>/<os>/   prebuilt dependencies, if any: include/, lib/, bin/ (none today)
src/main.cpp                 a demonstration program
tests/                       *.cpp (C++ tests), tools/ (test runner and helpers), bench/ (one program per file)
export/PYTHON/               Bindings.cpp (nanobind), algex/ (the package), tests/
export/WEB/                  Bindings.cpp (embind), package.json, tests/
assets/                      app.rc (Windows version information)
.build/{Native,Python,Web}/{linux,windows,macos}/{bin,obj}
.github/                     CI, releases, Dependabot
pyproject.toml               the pip package (export/PYTHON/CMakeLists.txt builds the module)
```

A test is any `TEST_CASE(name) { ... }` in a `tests/*.cpp` file; a benchmark is any `tests/bench/*.cpp` with its
own `main`.

## CI and releases

- **CI** (`.github/workflows/ci.yml`), on every push and pull request: native builds and tests on Linux x86-64 and
  ARM64 (also with sanitizers), macOS ARM64 and Windows (MSYS2), Python built by the Makefile and installed by pip,
  WebAssembly under Node, the whole Nix toolchain, and lint.
- **Release** (`.github/workflows/release.yml`): Actions > Release > Run workflow. `bump: auto` reads the commits
  since the last tag as Conventional Commits (`feat!:` or `BREAKING CHANGE:` → major, `feat:` → minor, anything else
  → patch), writes `VERSION`, tags, builds, tests, and publishes a GitHub release.
- **PyPI and npm** are published only when the repository variables `PUBLISH_PYPI` and `PUBLISH_NPM` are `true`.
  The bindings are placeholders for now: leave both off until they expose the language.
