#!/usr/bin/env bash
# Puts a built Algex in a release archive: bin/algex[.exe], lib/libAlgex.a, include/Algex/*.hpp, README.md, VERSION
# (and LICENSE when the repository has one). "web" packages the WebAssembly module and the playground of
# .build/web/bin instead. Prints the path of the archive.
#
#   package.sh <linux | windows | macos | web> <tag>
set -euo pipefail

os=${1:?usage: package.sh <linux|windows|macos|web> <tag>}
tag=${2:?usage: package.sh <linux|windows|macos|web> <tag>}

if [ "$os" = web ]; then
    name="algex-$tag-web"
    root="dist/$name"
    rm -rf "$root"
    mkdir -p "$root"
    cp .build/web/bin/* "$root/"
    cp VERSION "$root/"
    if [ -f LICENSE ]; then cp LICENSE "$root/"; fi
    (cd dist && zip -qr "$name.zip" "$name")
    echo "dist/$name.zip"
    exit 0
fi
extension=""
if [ "$os" = windows ]; then extension=.exe; fi
architecture=$(uname -m)
if [ "$architecture" = amd64 ]; then architecture=x86_64; fi

name="algex-$tag-$os-$architecture"
root="dist/$name"
rm -rf "$root"
mkdir -p "$root/bin" "$root/lib" "$root/include/Algex"
cp ".build/$os/bin/algex$extension" "$root/bin/"
cp ".build/$os/bin/libAlgex.a" "$root/lib/"
cp include/Algex/*.hpp "$root/include/Algex/"
cp README.md VERSION "$root/"
if [ -f LICENSE ]; then cp LICENSE "$root/"; fi

"$root/bin/algex$extension" --version > /dev/null

if [ "$os" = windows ]; then
    (cd dist && zip -qr "$name.zip" "$name")
    echo "dist/$name.zip"
else
    tar -C dist -czf "dist/$name.tar.gz" "$name"
    echo "dist/$name.tar.gz"
fi
