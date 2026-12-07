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
