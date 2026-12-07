#!/usr/bin/env bash
# Fetches the translator's dependencies at pinned commits into .cache/deps (not kept in git).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEPS="$ROOT/.cache/deps"

DYNARMIC_URL=https://github.com/azahar-emu/dynarmic
DYNARMIC_COMMIT=a46601580d5512d324104f985b5f0209dc980ddc
# dynarmic's own submodules we build with; their commits are pinned by the dynarmic tree above.
DYNARMIC_EXTERNALS=(fmt mcl oaknut robin-map xbyak zycore zydis)

mkdir -p "$DEPS"
d="$DEPS/dynarmic"
if [ "$(git -C "$d" rev-parse HEAD 2>/dev/null || true)" != "$DYNARMIC_COMMIT" ]; then
    rm -rf "$d"
    git init -q "$d"
    git -C "$d" remote add origin "$DYNARMIC_URL"
    git -C "$d" fetch -q --depth 1 origin "$DYNARMIC_COMMIT"
    git -C "$d" checkout -q FETCH_HEAD
fi
for e in "${DYNARMIC_EXTERNALS[@]}"; do
    GIT_LFS_SKIP_SMUDGE=1 git -C "$d" submodule update -q --init --depth 1 "externals/$e"
done
echo "deps: dynarmic $(git -C "$d" rev-parse --short HEAD)"

# Boost headers, which dynarmic needs (the Android NDK has none). The release keeps every library's
# headers in libs/*/include; they are merged into one include directory.
BOOST_URL=https://github.com/boostorg/boost/releases/download/boost-1.83.0/boost-1.83.0.tar.xz
BOOST_SHA256=c5a0688e1f0c05f354bbd0b32244d36085d9ffc9f932e8a18983a9908096f614
b="$DEPS/boost"
if [ ! -f "$b/include/boost/version.hpp" ]; then
    mkdir -p "$b/include"
    [ -f "$b/boost.tar.xz" ] || curl -sSL --max-time 900 -o "$b/boost.tar.xz" "$BOOST_URL"
    echo "$BOOST_SHA256  $b/boost.tar.xz" | sha256sum -c --quiet -
    tar -xJf "$b/boost.tar.xz" -C "$b" --wildcards 'boost-1.83.0/libs/*/include/*'
    for inc in "$b"/boost-1.83.0/libs/*/include "$b"/boost-1.83.0/libs/numeric/*/include; do
        cp -r "$inc/." "$b/include/"
    done
    rm -rf "$b/boost-1.83.0" "$b/boost.tar.xz"
fi
echo "deps: boost $(sed -n 's/^#define BOOST_LIB_VERSION "\(.*\)"/\1/p' "$b/include/boost/version.hpp")"
