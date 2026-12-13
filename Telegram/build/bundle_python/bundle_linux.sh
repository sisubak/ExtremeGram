#!/bin/bash
set -eu

info="/usr/src/tdesktop/out/python_runtime.txt"
[ -f "$info" ] || exit 0

runtime=$(sed -n 1p "$info")
stdlib=$(sed -n 2p "$info")
platstdlib=$(sed -n 3p "$info")

[ -n "$runtime" ] || exit 0
[ -d "$stdlib" ] || exit 0

prefix="/pkg/usr"
mkdir -p "$prefix/lib"

for file in "$runtime"*; do
    [ -e "$file" ] && cp -a "$file" "$prefix/lib/"
done

copy_tree() {
    local source="$1"
    local relative="${source#/usr}"
    local target="$prefix/$relative"
    rm -rf "$target"
    mkdir -p "$(dirname "$target")"
    cp -a "$source" "$target"
    for dir in site-packages test idlelib tkinter turtledemo ensurepip lib2to3 dist-packages; do
        rm -rf "$target/$dir"
    done
}

copy_tree "$stdlib"
if [ -n "$platstdlib" ] && [ -d "$platstdlib" ] && [ "$platstdlib" != "$stdlib" ]; then
    copy_tree "$platstdlib"
fi

echo "Bundled Python runtime from $runtime, $stdlib and $platstdlib into $prefix"
