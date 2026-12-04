# Contributing to Algex

Thank you for your interest. Issues and pull requests are welcome: a bug report with the pattern, the condition and the
text that misbehave is already a contribution.

## Tools

`nix develop` (or `direnv allow`) gives the exact toolchain of the CI: g++ 14, MinGW for Windows, Wine, Python with
nanobind and pytest, Emscripten, Node.js. Without Nix, install g++ 14 or later, Python 3.9+ with `nanobind` and
`pytest`, and Emscripten 4.0+ with Node.js 18+ for the WebAssembly build.

## Build and test

```sh
make                       # Linux, Windows, Python and WebAssembly
make test                  # every suite: C++ (Linux, then Windows through Wine), Python, WebAssembly
make SANITIZE=1 test       # AddressSanitizer + UndefinedBehaviorSanitizer
make VARIANT=always-dfa test && make VARIANT=eager-memo test
make docs                  # the documentation site, in .build/site/docs
```

A change is ready when `make test` passes, with the sanitizers too for a change in the engine, and the compiler gives
no warning (`-Werror` is on).

## Where things are

| Path | What |
|---|---|
| `include/Algex/` | the library: every `.hpp` and `.cpp` |
| `src/` | the `algex` command |
| `tests/` | the C++ tests (`ALGEX_TEST(Suite, Name)`), with `bench/`, `data/` and `tools/` |
| `export/PYTHON/`, `export/WEB/` | the Python module and the WebAssembly build, each with its tests |
| `docs/` | the documentation, published on GitHub Pages by the release |
| `.github/` | the workflows and the release scripts |
| `pyproject.toml` | the Python package (code in `export/PYTHON/`); at the root because a source distribution only carries what is under it, and the module needs `include/Algex/` |
| `flake.nix`, `.envrc` | the development environment: `nix develop`, or direnv |

## Style

- C++26, English everywhere (code, messages, documentation).
- Names that read like a protocol: `findFirst`, `requiredLiteral`, `CodePointSet`; few comments, only where the code
  cannot say why.
- Real optimization over cleverness: measure with `make bench` or `tests/bench/CompareWithPythonRe.py`.
- Generated files are regenerated, never edited: `include/Algex/UnicodeTables.cpp` by
  `python3.13 tests/tools/GenerateUnicodeTables.py` (the Unicode version is that of the Python used), the Python stubs by nanobind with `export/PYTHON/AlgexPython.stub-patterns`.

## Tests

Every change in behavior comes with a test: C++ in `tests/*.cpp`, Python in `export/PYTHON/tests` (and
`typing_assertions.py` for the types), JavaScript in `export/WEB/tests`. The differential tests compare Algex with V8
and PCRE2; when you change the engine, run `.github/workflows/differential-fuzzing.yml` on your branch.

## Commits and releases

Commit messages follow [Conventional Commits](https://www.conventionalcommits.org): `feat:`, `fix:`, `perf:`, `docs:`,
`test:`, `build:`, `ci:`, `refactor:`, `chore:`; `feat!:` or a `BREAKING CHANGE:` line for a breaking change. They
choose the next version and group the release notes ([releases](docs/releasing.md)).

## License

By contributing, you agree that your contribution is distributed under the [MIT license](LICENSE).
