#!/bin/bash
# Builds the translator's Linux test host and runs the original libgame.so inside a JVM with the
# stand-in Java classes from test/java.
#   translator/test/run_host.sh [extra phx_host arguments...]
# Needs: tools/build.sh run once (it unpacks libgame.so and the game's smali), translator/deps.sh, cmake, ninja, a JDK, EGL/GLES.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
BUILD="${PHX_BUILD:-$ROOT/build/translator-host}"
LIB="${PHX_LIBGAME:-$ROOT/build/work/decoded/lib/arm64-v8a/libgame_arm32.so}"
[ -f "$LIB" ] || { echo "no $LIB: run tools/build.sh first" >&2; exit 1; }

cmake -S "$ROOT/translator" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
ninja -C "$BUILD" phx_host >/dev/null
rm -rf "$BUILD/classes" "$BUILD/gen"
# Stand-ins for every Java class the engine names, generated from the patched APK's code; the
# hand-written ones in test/java carry the behaviour the game needs and take precedence.
python3 -I "$ROOT/translator/test/gen_standins.py" "${SMALI:-$ROOT/build/work/decoded/smali}" "$LIB" \
    "$ROOT/translator/test/java" "$BUILD/gen"
# next.pocketheroes.Engine is the patch's own door into the engine; the host implements it as libphx does.
javac -nowarn -d "$BUILD/classes" $(find "$BUILD/gen" -name '*.java') \
    "$ROOT/patch/java/next/pocketheroes/Engine.java" 2>&1 |
    grep -v '^Picked up' || true

# Frames and the game's files go to the build folder; PHX_JVM_OPTS can add more, e.g. -Dphx.frames=600.
export PHX_JVM_OPTS="-Dphx.out=$BUILD/frames -Dphx.files=$BUILD/files ${PHX_JVM_OPTS:-}"
rm -rf "$BUILD/frames"

# The game never checks for Java exceptions after its calls, which -Xcheck:jni reports each time.
# HotSpot's -Xcheck:jni complains that dynarmic chained its SIGSEGV handler; that is expected.
timeout "${TIMEOUT:-120}" "$BUILD/phx_host" "$LIB" --jvm "$BUILD/classes" "${APK:-/data/app/game.apk}" "$@" 2>&1 |
    grep -v -e '^Picked up' -e 'SIGSEGV handler modified' -e '^Signal Handlers' -e '^ *SIG[A-Z0-9]*:' \
        -e 'Handler was modified' -e 'Expected: javaSignalHandler' -e 'Consider using jsig' \
        -e 'without checking exceptions when required' -e '^	at org.cocos2dx.lib.Cocos2dxRenderer.native' \
        -e '^	at phx.Harness.run(Harness.java' -e '^	at phx.Harness.script(Native Method)'
