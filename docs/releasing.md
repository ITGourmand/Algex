# Continuous integration and releases

| Workflow | When | What |
|---|---|---|
| `ci.yml` | push to `main`, pull requests | tests (optimized, sanitizers, `always-dfa`, `eager-memo`; Linux ARM64 and macOS ARM64 required too), Python 3.9 and 3.13 (Makefile, `pip install`, pyright on the stubs), the documentation site (links checked), WebAssembly (Emscripten, Node tests, playground artifact), the Nix toolchain of `flake.lock` (`make all`, then `make test`: every suite, the Windows one through Wine), native Windows build and tests (MSYS2 UCRT64), actionlint + shellcheck; every action is pinned to a commit, and Dependabot groups their updates once a month |
| `differential-fuzzing.yml` | weekly, on engine changes, on demand | a fresh random corpus from V8 (30,000 patterns, depths 2 and 3) compared with Algex, the failing seed and corpus are kept; random recursive patterns compared with PCRE2 |
| `release.yml` | tag `v*`, or *Run workflow* | tests, version, static Linux binary (x86-64 and ARM64), Windows build tested on Windows, macOS build tested on macOS, the npm package, the playground (folder and single file), Python wheels built and tested by cibuildwheel (manylinux_2_28 and musllinux_1_2 on x86-64 and ARM64; macOS ARM64 and Intel, Windows x86-64 and ARM64, and Pyodide), the Python source distribution installed from source and tested, archives, checksums, and release notes that list the downloads by platform before the grouped changes. The ARM64, macOS, Windows-wheel and Pyodide builds do not hold the release back: when one fails, the run turns red and the notes say what is missing; then, for a final release and once enabled, PyPI, npm and GitHub Pages |
| `playground.yml` | called by `release.yml`, or *Run workflow* | puts a release (the latest one by default) on GitHub Pages: its single-file playground at the root, this documentation, built at its tag, under `docs/` |
| `benchmark.yml` | on demand | `make bench`, table in the run summary |

## Releasing

In *Actions → Release → Run workflow*, choose `bump`:

- `auto` reads the commits since the last tag (Conventional Commits): a breaking change (`feat!:`,
  `BREAKING CHANGE:`) gives a major (a minor while the major is 0), a `feat:` a minor, anything else a patch;
- `patch`, `minor`, `major` force the increment; `none` publishes `VERSION` as it is;
- `prerelease` (optional, e.g. `rc1`) publishes `v0.2.0-rc1` as a pre-release; `none` then publishes `v0.2.0`.

The workflow commits the new `VERSION`, tags, builds, tests and publishes. Pushing a tag yourself also works, as long
as it matches `VERSION`. The release notes group the commits since the previous tag (breaking changes, features,
fixes, performance, …), so writing commit messages as `feat: …`, `fix: …`, `perf: …` pays off.

## Publishing

PyPI and npm use trusted publishing (OpenID Connect): no token is stored in the repository, the
registry trusts `release.yml` of `ITGourmand/Algex`, run in the environment named below. Each target starts once its
repository variable is `true` (*Settings → Secrets and variables → Actions → Variables*); pre-releases are never
published, and a re-run skips what is already there. One-time setup:

| Target | Setup | Variable |
|---|---|---|
| GitHub Pages | *Settings → Pages → Source: GitHub Actions*. To deploy from a pushed tag too (not only from *Run workflow* on `main`), add the rule `v*` (tag) to *Settings → Environments → github-pages*. *Actions → Playground and documentation → Run workflow* deploys the latest release right away. | `DEPLOY_PLAYGROUND` |
| PyPI | On pypi.org (account with 2FA), *Your account → Publishing → Add a new pending publisher*: project `algex`, owner `ITGourmand`, repository `Algex`, workflow `release.yml`, environment `pypi`. Create the environment `pypi` in *Settings → Environments*. The next final release creates the project. | `PUBLISH_PYPI` |
| npm | npm cannot create a package through trusted publishing: publish once by hand (`npm login`, then `npm publish algex-X.Y.Z.tgz --access public` with the archive of a release). Then on npmjs.com, *algex → Settings → Trusted publishing → GitHub Actions*: `ITGourmand`, `Algex`, `release.yml`, environment `npm`, and allow `npm publish`. Create the environment `npm`. A new trusted publisher expires if it has not published within 2 days: set it up shortly before a release. | `PUBLISH_NPM` |
