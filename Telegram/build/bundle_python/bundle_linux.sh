#!/bin/bash
set -eu

info="${2:-/usr/src/tdesktop/out/python_runtime.txt}"
[ -f "$info" ] || exit 0

runtime=$(sed -n 1p "$info")
[ -n "$runtime" ] && [ -e "$runtime" ] || exit 0

prefix="/pkg/usr"
destination="${1:-$prefix}"

version=$(basename "$runtime" | sed -nE 's/^libpython([0-9]+\.[0-9]+).*/\1/p')
[ -n "$version" ] || exit 0

runtime_prefix="${runtime%%/lib*}"
[ -n "$runtime_prefix" ] || runtime_prefix="/usr"

mkdir -p "$destination/lib"
for file in "$runtime"*; do
    [ -e "$file" ] && cp -a "$file" "$destination/lib/"
done

copy_tree() {
    local source="$1"
    local relative="${source#"$runtime_prefix"}"
    local target="$destination$relative"
    rm -rf "$target"
    mkdir -p "$(dirname "$target")"
    cp -a "$source" "$target"
    for dir in site-packages test idlelib tkinter turtledemo ensurepip lib2to3 dist-packages; do
        rm -rf "$target/$dir"
    done
}

found=0
for dir in "$runtime_prefix/lib/python$version" "$runtime_prefix/lib64/python$version"; do
    if [ -d "$dir" ]; then
        copy_tree "$dir"
        found=1
    fi
done
[ "$found" = 1 ] || exit 1

for module in "$destination"/lib*/python"$version"/lib-dynload/*.so; do
    [ -f "$module" ] || continue
    for dependency in $(ldd "$module" | awk '$1 ~ /^lib(crypto|ssl|ffi|mpdec|nsl|readline)\.so/ && $3 ~ /^\// {print $3}'); do
        target="$destination/lib/$(basename "$dependency")"
        [ -e "$target" ] || cp -L "$dependency" "$target"
    done
done
PYTHONHOME="$destination" LD_LIBRARY_PATH="$destination/lib:$destination/lib64:${LD_LIBRARY_PATH:-}" \
    "$runtime_prefix/bin/python$version" -sB -c 'import encodings, importlib.abc, ast, inspect, json, hashlib, ssl'

echo "Bundled Python $version runtime from $runtime into $destination"
