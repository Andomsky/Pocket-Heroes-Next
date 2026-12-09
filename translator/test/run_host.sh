#!/bin/bash
# Builds the translator's Linux test host and runs the original libgame.so inside a JVM with the
# stand-in Java classes from test/java.
#   translator/test/run_host.sh [extra phx_host arguments...]
# Needs: tools/build.sh run once (it unpacks libgame.so), translator/deps.sh, cmake, ninja, a JDK, EGL/GLES.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD="${PHX_BUILD:-$ROOT/build/translator-host}"
LIB="${PHX_LIBGAME:-$ROOT/build/work/decoded/lib/arm64-v8a/libgame_arm32.so}"
[ -f "$LIB" ] || { echo "no $LIB: run tools/build.sh first" >&2; exit 1; }

cmake -S "$ROOT/translator" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
ninja -C "$BUILD" phx_host >/dev/null
rm -rf "$BUILD/classes"
javac -d "$BUILD/classes" $(find "$ROOT/translator/test/java" -name '*.java') 2>&1 | grep -v '^Picked up' || true

# HotSpot's -Xcheck:jni complains that dynarmic chained its SIGSEGV handler; that is expected.
timeout "${TIMEOUT:-120}" "$BUILD/phx_host" "$LIB" --jvm "$BUILD/classes" "${APK:-/data/app/game.apk}" "$@" 2>&1 |
    grep -v -e '^Picked up' -e 'SIGSEGV handler modified' -e '^Signal Handlers' -e '^ *SIG[A-Z0-9]*:' \
        -e 'Handler was modified' -e 'Expected: javaSignalHandler' -e 'Consider using jsig'
