# Building from source

```sh
direnv allow            # or: nix develop  (g++, MinGW, Wine, Python + nanobind + pytest, Emscripten, Node, gdb)
make                    # = make all: Linux, Windows, Python and WebAssembly
make test               # every suite: C++ on Linux, C++ on Windows (through Wine), Python, WebAssembly
make linux              # → .build/linux/bin/algex (fully static) and libAlgex.a
make windows            # → .build/windows/bin/algex.exe (MinGW, static: only system DLLs)
make macos              # on a Mac: → .build/macos/bin/algex (Apple Clang, macOS 14 or later)
make python             # → .build/linux/python/algex (stable ABI for Python 3.12 and later)
make web                # → .build/web/bin: module, npm package, playground and algex-playground.html
make TARGET_OS=linux test   # only the 94 C++ tests, including 18,000 comparisons with V8's ECMAScript engine
make python-test        # only pytest; make web-test: only the Node tests
make bench              # benchmark against std::regex
make SANITIZE=1 test    # tests under AddressSanitizer + UndefinedBehaviorSanitizer (.build/linux-sanitize)
make VARIANT=always-dfa test   # engine variants used by the CI: the lazy DFA on every call,
make VARIANT=eager-memo test   # or the memo from the first backtrack
make compile-commands   # → .build/compile_commands.json for the editor (also written by make and make linux)
make docs               # → .build/site/docs: this documentation as a site (make docs-test checks its links)
```

`make` builds the four targets and stops with a clear message if a toolchain is missing (the flake provides them
all). Every build is as static as its target allows: the Linux executable has no dynamic dependency at all (without a
static C library, the Makefile falls back to a static C++ runtime and says so), the Windows one only needs system
DLLs, the Python module carries its C++ runtime, and the WebAssembly is embedded in its JavaScript module. `make
test` runs the Windows tests through Wine on Linux (natively on Windows) and says so when Wine is missing; with
`SANITIZE` or `VARIANT` it runs the Linux C++ tests only. Header dependencies are tracked
(`-MMD -MP`): editing a `.hpp` recompiles exactly what needs it. The version comes from the `VERSION` file
(`algex --version`).

**VS Code.** `.vscode/` holds the build and test tasks, two debug configurations, and the settings that point
IntelliSense at `.build/compile_commands.json` (C++26 flags, include paths, the Python and Emscripten bindings;
`.clangd` does the same for clangd) and Pylance at the module built by `make python`. Open the folder from `nix
develop`, or with the direnv extension, so that the editor finds the same compilers as `make`. The published
packages need nothing: the Python wheels carry typed stubs (`_algex.pyi`, `py.typed`) and the npm package its
TypeScript declarations, both documented, so completion, signatures and type errors work in Python and in
JavaScript or TypeScript.
