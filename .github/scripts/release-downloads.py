"""Writes the "Downloads" section of the release notes, grouped by platform, from the files of a release.

    release-downloads.py <tag> <owner/repository> <directory of the release files>

PUBLISH_PYPI, PUBLISH_NPM and DEPLOY_PLAYGROUND set to "true" add the registry and GitHub Pages lines of a final
release.
"""

import os
import re
import sys
from pathlib import Path

WHEEL_PATTERN = re.compile(r"^algex-[^-]+-(?P<python>cp\d+)-(?P<abi>[^-]+)-(?P<platform>[^-]+)\.whl$")
WHEEL_SYSTEMS = [
    ("Linux x86-64 (glibc 2.28+)", lambda platform: "manylinux" in platform and "x86_64" in platform),
    ("Linux ARM64 (glibc 2.28+)", lambda platform: "manylinux" in platform and "aarch64" in platform),
    ("Linux x86-64 (musl: Alpine)", lambda platform: "musllinux" in platform and "x86_64" in platform),
    ("Linux ARM64 (musl: Alpine)", lambda platform: "musllinux" in platform and "aarch64" in platform),
    ("macOS ARM64 (macOS 14+)", lambda platform: platform.startswith("macosx") and "arm64" in platform),
    ("macOS x86-64 (macOS 14+)", lambda platform: platform.startswith("macosx") and "x86_64" in platform),
    ("Windows x86-64", lambda platform: platform == "win_amd64"),
    ("Windows ARM64", lambda platform: platform == "win_arm64"),
    ("Pyodide (WebAssembly, in the browser)", lambda platform: platform.endswith("wasm32")),
]


def python_column(python_tag, abi_tag):
    version = python_tag[2:]
    label = f"{version[0]}.{version[1:]}"
    if abi_tag == "abi3":
        return f"{label}+", (int(version[1:]), 1)
    if abi_tag.endswith("t"):
        return f"{label} free-threaded", (int(version[1:]), 2)
    return label, (int(version[1:]), 0)


def main():
    tag, repository, directory = sys.argv[1:4]
    files = sorted(path.name for path in Path(directory).iterdir() if path.is_file())
    url = lambda name: f"https://github.com/{repository}/releases/download/{tag}/{name}"
    link = lambda name: f"[{name}]({url(name)})"
    present = lambda pattern: [name for name in files if re.fullmatch(pattern, name)]
    final_release = "-" not in tag
    enabled = lambda variable: final_release and os.environ.get(variable) == "true"
    version = tag.removeprefix("v")
    owner, repository_name = repository.split("/")

    lines = ["", "## Downloads", ""]

    lines += ["### 🐧 Linux", "", "| File | Contents |", "|---|---|"]
    for architecture, label in (("x86_64", "x86-64"), ("aarch64", "ARM64")):
        for name in present(rf"algex-.*-linux-{architecture}\.tar\.gz"):
            lines.append(f"| {link(name)} | `bin/algex`, fully static: runs on any {label} Linux; `lib/libAlgex.a` and `include/Algex/` |")

    if macos := present(r"algex-.*-macos-arm64\.tar\.gz"):
        lines += ["", "### 🍎 macOS", "", "| File | Contents |", "|---|---|"]
        for name in macos:
            lines.append(f"| {link(name)} | `bin/algex` for Apple silicon, macOS 14 or later; `lib/libAlgex.a` and `include/Algex/` |")

    lines += ["", "### 🪟 Windows", "", "| File | Contents |", "|---|---|"]
    for name in present(r"algex-.*-windows-x86_64\.zip"):
        lines.append(f"| {link(name)} | `bin/algex.exe`, static: only the system DLLs; `lib/libAlgex.a` and `include/Algex/` |")
    lines += ["", "Linking `libAlgex.a` takes GCC 14 or later with `-std=gnu++26`."]

    wheels = {}
    columns = {}
    for name in files:
        match = WHEEL_PATTERN.match(name)
        if not match:
            continue
        column, order = python_column(match["python"], match["abi"])
        columns[column] = order
        system = next((label for label, accepts in WHEEL_SYSTEMS if accepts(match["platform"])), match["platform"])
        wheels.setdefault(system, {})[column] = name
    if wheels:
        ordered_columns = sorted(columns, key=columns.get)
        ordered_systems = [label for label, _ in WHEEL_SYSTEMS if label in wheels] + sorted(set(wheels) - {label for label, _ in WHEEL_SYSTEMS})
        lines += [
            "",
            "### 🐍 Python",
            "",
            "```sh",
            *([f"pip install algex=={version}    # from PyPI"] if enabled("PUBLISH_PYPI") else []),
            f"pip install algex --find-links https://github.com/{repository}/releases/expanded_assets/{tag}",
            "```",
            "",
            "pip picks the wheel made for your Python and your system; no compiler is needed. A wheel carries its C++ runtime,"
            " and the `3.12+` ones use the stable ABI, so they also serve later versions of Python.",
            "",
            f"<details><summary>The {sum(len(row) for row in wheels.values())} wheels, by system and Python version</summary>",
            "",
            "| System | " + " | ".join(f"Python {column}" for column in ordered_columns) + " |",
            "|---|" + "---|" * len(ordered_columns),
        ]
        for system in ordered_systems:
            cells = [f"[whl]({url(wheels[system][column])})" if column in wheels[system] else "" for column in ordered_columns]
            lines.append(f"| {system} | " + " | ".join(cells) + " |")
        lines += ["", "</details>"]
    for name in present(rf"algex-{re.escape(version)}\.tar\.gz"):
        lines += ["", f"{link(name)}: the source distribution, which pip builds where no wheel exists (a C++23 compiler is needed: GCC 14, Clang 19, Apple Clang 16 or clang-cl)."]

    lines += ["", "### 🌐 JavaScript and WebAssembly", ""]
    if enabled("PUBLISH_NPM"):
        lines += ["```sh", f"npm install algex@{version}", "```", ""]
    if enabled("DEPLOY_PLAYGROUND"):
        site = f"https://{owner.lower()}.github.io/{repository_name}/"
        lines += [f"Playground online: {site}, documentation: {site}docs/", ""]
    lines += ["| File | Contents |", "|---|---|"]
    for name in present(r"algex-[0-9].*\.tgz"):
        lines.append(f"| {link(name)} | npm package, types included: `npm install {url(name)}`, then `import {{ loadAlgex }} from 'algex'` |")
    for name in present(r"algex-.*-playground\.html"):
        lines.append(f"| {link(name)} | the playground in a single file: download it and open it, no server needed |")
    for name in present(r"algex-.*-web\.zip"):
        lines.append(f"| {link(name)} | the module, the playground and the npm files, unpacked |")

    lines += ["", "### 🔒 Checksums", ""]
    for name in present(r"SHA256SUMS\.txt"):
        lines.append(f"{link(name)}: `sha256sum --check SHA256SUMS.txt --ignore-missing` in the folder of the downloaded files.")

    print("\n".join(lines))


main()
