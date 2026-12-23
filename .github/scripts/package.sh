#!/usr/bin/env bash
# Puts a built Algex in a release archive and prints its path.
#   native: bin/ (the program and the runtime files of the dependencies), lib/libAlgex.a, include/Algex/*.hpp
#   web:    the JavaScript module of .build/Web, WebAssembly included, and the demonstration page
# README.md, VERSION and LICENSE (when present) go along.
#
#   package.sh <linux | windows | macos | web> <tag>
set -euo pipefail

os=${1:?usage: package.sh <linux|windows|macos|web> <tag>}
tag=${2:?usage: package.sh <linux|windows|macos|web> <tag>}
project=Algex
module=algex

copy_documents() {
    cp README.md VERSION "$1/"
    if [ -f LICENSE ]; then cp LICENSE "$1/"; fi
}

if [ "$os" = web ]; then
    name="$module-$tag-web"
    root="dist/$name"
    rm -rf "$root"
    mkdir -p "$root"
    cp .build/Web/*/bin/* "$root/"
    copy_documents "$root"
    (cd dist && zip -qr "$name.zip" "$name")
    echo "dist/$name.zip"
    exit 0
fi

extension=""
if [ "$os" = windows ]; then extension=.exe; fi
architecture=$(uname -m)
if [ "$architecture" = amd64 ]; then architecture=x86_64; fi

name="$module-$tag-$os-$architecture"
root="dist/$name"
built=".build/Native/$os/bin"
rm -rf "$root"
mkdir -p "$root/bin" "$root/lib" "$root/include"

benchmarks=" "
for source in tests/bench/*.cpp; do
    if [ -e "$source" ]; then benchmarks="$benchmarks$(basename "$source" .cpp)$extension "; fi
done
for file in "$built"/*; do
    file_name=$(basename "$file")
    case "$file_name" in
        "lib$project.a" | "${project}Tests$extension") continue ;;
    esac
    if [[ $benchmarks == *" $file_name "* ]]; then continue; fi
    cp -RP "$file" "$root/bin/"
done
cp "$built/lib$project.a" "$root/lib/"
find "include/$project" \( -name '*.hpp' -o -name '*.h' \) | while IFS= read -r header; do
    mkdir -p "$root/$(dirname "$header")"
    cp "$header" "$root/$header"
done
copy_documents "$root"

"$root/bin/$project$extension" > /dev/null

if [ "$os" = windows ]; then
    (cd dist && zip -qr "$name.zip" "$name")
    echo "dist/$name.zip"
else
    tar -C dist -czf "dist/$name.tar.gz" "$name"
    echo "dist/$name.tar.gz"
fi
