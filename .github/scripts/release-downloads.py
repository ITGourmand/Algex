"""Prints the "Downloads" part of the page of a release, from the files attached to it.

    release-downloads.py <tag> <owner/repository> <folder of the files>

A system or a language without files has no section. PUBLISH_PYPI and PUBLISH_NPM set to "true" add the commands that
install a final release from PyPI and npm.
"""

import json
import os
import re
import sys
import tarfile
import tomllib
from pathlib import Path

PROJECT = "Algex"
MODULE = "algex"
WHEEL_SYSTEMS = {
    "Linux x86-64 (glibc 2.28+)": r"manylinux.*x86_64",
    "Linux ARM64 (glibc 2.28+)": r"manylinux.*aarch64",
    "Linux x86-64 (musl: Alpine)": r"musllinux.*x86_64",
    "Linux ARM64 (musl: Alpine)": r"musllinux.*aarch64",
    "macOS ARM64 (macOS 14+)": r"macosx.*arm64",
    "macOS x86-64 (macOS 14+)": r"macosx.*x86_64",
    "Windows x86-64": r"win_amd64",
    "Windows ARM64": r"win_arm64",
    "Pyodide (WebAssembly, in the browser)": r".*wasm32",
}


class Release:
    def __init__(self, tag, repository, folder):
        self.tag = tag
        # That of the file VERSION, and of the packages: 1.2.0 for v1.2.0 and for v1.2.0-rc1.
        self.version, _, suffix = tag.removeprefix("v").partition("-")
        self.is_final = not suffix
        self.page = f"https://github.com/{repository}/releases"
        self.folder = Path(folder)
        self.files = sorted(path.name for path in self.folder.iterdir())

    def named(self, pattern):
        return [name for name in self.files if re.fullmatch(pattern, name)]

    def url(self, name):
        return f"{self.page}/download/{self.tag}/{name}"

    def link(self, name):
        return f"[{name}]({self.url(name)})"

    def is_published_on(self, registry):
        return self.is_final and os.environ.get(f"PUBLISH_{registry}") == "true"


def section(title, *paragraphs):
    return "\n\n".join([f"### {title}", *paragraphs])


def table(*rows):
    return "\n".join(["| File | Contents |", "|---|---|", *(f"| {file} | {contents} |" for file, contents in rows)])


def commands(*lines):
    return "\n".join(["```sh", *lines, "```"])


def linux_requirement(archive, architecture):
    """What the program of an archive needs: one that is not static names, near its start, the loader of its libraries."""
    with tarfile.open(archive) as files:
        program = files.extractfile(f"{archive.name.removesuffix('.tar.gz')}/bin/{PROJECT}").read()
    if b"/ld-linux" not in program[:4096]:
        return f"fully static: runs on any {architecture} Linux"
    glibc = max(int(minor) for minor in re.findall(rb"GLIBC_2\.(\d+)", program))
    return f"for {architecture} Linux with glibc 2.{glibc} or later"


def native_sections(release):
    library = f"`lib/lib{PROJECT}.a` and `include/{PROJECT}/`"
    linux = [
        (release.link(name), f"`bin/{PROJECT}`, {linux_requirement(release.folder / name, architecture)}; {library}")
        for suffix, architecture in (("x86_64", "x86-64"), ("aarch64", "ARM64"))
        for name in release.named(rf"{MODULE}-.*-linux-{suffix}\.tar\.gz")
    ]
    macos = [(release.link(name), f"`bin/{PROJECT}` for Apple silicon, macOS 14 or later; {library}") for name in release.named(rf"{MODULE}-.*-macos-arm64\.tar\.gz")]
    windows = [(release.link(name), f"`bin/{PROJECT}.exe`, static: only the system DLLs; {library}") for name in release.named(rf"{MODULE}-.*-windows-x86_64\.zip")]
    systems = [("🐧 Linux", linux), ("🍎 macOS", macos), ("🪟 Windows", windows)]
    sections = [section(title, table(*rows)) for title, rows in systems if rows]
    if sections:
        sections.append(
            f"`lib{PROJECT}.a` links with the compiler that built it or a later one, in C++23 or C++26: GCC 14 on Linux, Apple Clang on macOS,"
            " the GCC of MSYS2 (UCRT64) on Windows."
        )
    return sections


def python_column(version, abi):
    """The title of a column of the table of wheels, and what sorts the columns."""
    major, minor = version[0], int(version[1:])
    kind, order = ("+", 1) if abi == "abi3" else (" free-threaded", 2) if abi.endswith("t") else ("", 0)
    return f"Python {major}.{minor}{kind}", (minor, order)


def wheel_table(release, wheels):
    columns, rows = {}, {}
    for name in wheels:
        _, _, version, abi, platform = name.removesuffix(".whl").split("-")
        title, order = python_column(version.removeprefix("cp"), abi)
        columns[title] = order
        system = next((label for label, pattern in WHEEL_SYSTEMS.items() if re.fullmatch(pattern, platform)), platform)
        rows.setdefault(system, {})[title] = f"[whl]({release.url(name)})"
    titles = sorted(columns, key=columns.get)
    systems = [label for label in WHEEL_SYSTEMS if label in rows] + sorted(rows.keys() - WHEEL_SYSTEMS.keys())
    lines = [["System", *titles], ["---"] * (len(titles) + 1), *([system, *(rows[system].get(title, "") for title in titles)] for system in systems)]
    return "\n".join(f"| {' | '.join(line)} |" for line in lines)


def python_section(release):
    wheels = release.named(r".*\.whl")
    sources = release.named(rf"{MODULE}-{re.escape(release.version)}\.tar\.gz")
    if not wheels and not sources:
        return []
    package = tomllib.loads(Path("pyproject.toml").read_text())["project"]["name"]
    requirement = f"pip install {package}=={release.version}"
    paragraphs = [
        commands(
            *([f"{requirement}    # from PyPI"] if release.is_published_on("PYPI") else []),
            f"{requirement} --no-index --find-links {release.page}/expanded_assets/{release.tag}    # from this page",
        )
    ]
    if wheels:
        paragraphs += [
            "pip picks the wheel made for your Python and your system; no compiler is needed. A wheel carries its C++ runtime, and the `3.12+` ones"
            " use the stable ABI, so they also serve later versions of Python.",
            f"<details><summary>The {len(wheels)} wheels, by system and Python version</summary>",
            wheel_table(release, wheels),
            "</details>",
        ]
    for name in sources:
        paragraphs.append(
            f"{release.link(name)}: the source distribution, which pip builds where no wheel exists (a C++23 compiler is needed: GCC 14, Clang 19,"
            " Apple Clang 16 or clang-cl)."
        )
    return [section("🐍 Python", *paragraphs)]


def web_section(release):
    package = json.loads(Path("export/WEB/package.json").read_text()) if Path("export/WEB/package.json").exists() else {}
    rows = [(release.link(name), f"npm package, types included: `npm install {release.url(name)}`, then `import {{ Pattern, Rule, Rules }} from '{package['name']}'`") for name in release.named(r".*\.tgz")]
    demos = release.named(rf"{MODULE}-.*-demo\.html")
    rows += [(release.link(name), "the demonstration page in a single file: download it and open it, no server needed") for name in demos]
    rows += [(release.link(name), f"the module{', the demonstration page' if demos else ''} and the npm files, unpacked") for name in release.named(rf"{MODULE}-.*-web\.zip")]
    if not rows:
        return []
    paragraphs = [commands(f"npm install {package['name']}@{release.version}")] if release.is_published_on("NPM") else []
    if "homepage" in package:
        paragraphs.append(f"Online: {package['homepage']}")
    return [section("🌐 JavaScript and WebAssembly", *paragraphs, table(*rows))]


def checksum_section(release):
    return [
        section("🔒 Checksums", f"{release.link(name)}: `sha256sum --check {name} --ignore-missing` in the folder of the downloaded files.")
        for name in release.named(r"SHA256SUMS\.txt")
    ]


release = Release(*sys.argv[1:])
print("\n\n".join(["## Downloads", *native_sections(release), *python_section(release), *web_section(release), *checksum_section(release)]))
