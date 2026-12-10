#!/usr/bin/env bash
# Build the patched Pocket Heroes APK from the original one.
#
#   tools/build.sh [--final] [--target-sdk N]
#
# Without --final it makes a test build: it keeps a journal and offers to share it after a crash, real-money
# items are free through the checkout window, and video rewards have no limit.
#
# Environment:
#   ORIGINAL_APK   original Pocket Heroes 2.0.5 APK (default: original/Pocket-Heroes-v2.0.5.apk)
#   KEYSTORE       signing keystore (default: keys/release.keystore)
#   KEYSTORE_PASS  file holding the keystore password (default: keys/release.pass)
#   KEY_ALIAS      key alias (default: pockethero)
#   OUT_DIR        output folder (default: build)
#   ANDROID_NDK    Android NDK for the translator, libphx.so (default: r27d, downloaded to .cache/tools/android-ndk)
#
# Every build must be signed with the same key, or it will not install over
# the previous one.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ORIGINAL_APK="${ORIGINAL_APK:-$ROOT/original/Pocket-Heroes-v2.0.5.apk}"
KEYSTORE="${KEYSTORE:-$ROOT/keys/release.keystore}"
KEYSTORE_PASS="${KEYSTORE_PASS:-$ROOT/keys/release.pass}"
KEY_ALIAS="${KEY_ALIAS:-pockethero}"
OUT_DIR="${OUT_DIR:-$ROOT/build}"
TOOLS_DIR="$ROOT/.cache/tools"
TARGET_SDK=24  # Android 15+ refuses to install apps targeting less than 24
TEST_BUILD=true

while [[ $# -gt 0 ]]; do
  case "$1" in
    --target-sdk) TARGET_SDK="$2"; shift 2 ;;
    --final) TEST_BUILD=false; shift ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
done

ORIGINAL_SHA256=4c3b88d1cdc27f1ab21b4ab0febaf47968673218afce4c7304ab5cd9e50f1f17
APKTOOL_URL=https://github.com/iBotPeaches/Apktool/releases/download/v2.12.1/apktool_2.12.1.jar
APKTOOL_SHA256=66cf4524a4a45a7f56567d08b2c9b6ec237bcdd78cee69fd4a59c8a0243aeafa
SIGNER_URL=https://github.com/patrickfav/uber-apk-signer/releases/download/v1.3.0/uber-apk-signer-1.3.0.jar
SIGNER_SHA256=e1299fd6fcf4da527dd53735b56127e8ea922a321128123b9c32d619bba1d835
ANDROID_JAR_URL=https://repo1.maven.org/maven2/com/google/android/android/4.1.1.4/android-4.1.1.4.jar
ANDROID_JAR_SHA256=84072541cbb711eff89f7277100ff854929a446dba7ceb1b195c340e0b4fd3cb
DX_URL=https://repo1.maven.org/maven2/com/jakewharton/android/repackaged/dalvik-dx/14.0.0_r21/dalvik-dx-14.0.0_r21.jar
DX_SHA256=9b13bc80bf86f193f8de9c959f52a8ff83fc85a1cc552f5126f1140da9b85a36

fetch() { # url sha256 dest
  if [[ ! -f "$3" ]]; then
    mkdir -p "$(dirname "$3")"
    curl -sSL --max-time 600 -o "$3.part" "$1"
    mv "$3.part" "$3"
  fi
  echo "$2  $3" | sha256sum -c --quiet - || { echo "checksum mismatch: $3" >&2; exit 1; }
}

# NDK r27d (LTS); the SHA-1 is the one Google lists in dl.google.com/android/repository/repository2-3.xml.
NDK_URL=https://dl.google.com/android/repository/android-ndk-r27d-linux.zip
NDK_SHA1=22105e410cf29afcf163760cc95522b9fb981121
if [[ -z "${ANDROID_NDK:-}" ]]; then
  ANDROID_NDK="$TOOLS_DIR/android-ndk"
  if [[ ! -f "$ANDROID_NDK/build/cmake/android.toolchain.cmake" ]]; then
    echo "== download Android NDK r27d (660 MB)"
    rm -rf "$TOOLS_DIR/ndk-download" && mkdir -p "$TOOLS_DIR/ndk-download"
    curl -sSL --max-time 1800 -o "$TOOLS_DIR/ndk-download/ndk.zip" "$NDK_URL"
    echo "$NDK_SHA1  $TOOLS_DIR/ndk-download/ndk.zip" | sha1sum -c --quiet - \
      || { echo "checksum mismatch: Android NDK" >&2; exit 1; }
    unzip -q "$TOOLS_DIR/ndk-download/ndk.zip" -d "$TOOLS_DIR/ndk-download"
    rm -rf "$ANDROID_NDK" && mv "$TOOLS_DIR/ndk-download/android-ndk-r27d" "$ANDROID_NDK"
    rm -rf "$TOOLS_DIR/ndk-download"
  fi
fi
[[ -f "$ANDROID_NDK/build/cmake/android.toolchain.cmake" ]] || { echo "no Android NDK in $ANDROID_NDK" >&2; exit 1; }
[[ -f "$ORIGINAL_APK" ]] || { echo "original APK not found: $ORIGINAL_APK" >&2; exit 1; }
echo "$ORIGINAL_SHA256  $ORIGINAL_APK" | sha256sum -c --quiet - \
  || { echo "this is not the original Pocket Heroes 2.0.5 APK" >&2; exit 1; }
[[ -f "$KEYSTORE" && -f "$KEYSTORE_PASS" ]] || { echo "keystore or password file missing" >&2; exit 1; }

fetch "$APKTOOL_URL" "$APKTOOL_SHA256" "$TOOLS_DIR/apktool.jar"
fetch "$SIGNER_URL" "$SIGNER_SHA256" "$TOOLS_DIR/uber-apk-signer.jar"
fetch "$ANDROID_JAR_URL" "$ANDROID_JAR_SHA256" "$TOOLS_DIR/android-4.1.1.4.jar"
fetch "$DX_URL" "$DX_SHA256" "$TOOLS_DIR/dalvik-dx.jar"

# Every build gets its own id (UTC time + commit): in the APK's file name, the journal and the translator's
# last words, so a report always says which build wrote it.
BUILD_ID="$(date -u +%m%d-%H%M)-$(git -C "$ROOT" rev-parse --short HEAD 2>/dev/null || echo nogit)"
[[ -z "$(git -C "$ROOT" status --porcelain 2>/dev/null)" ]] || BUILD_ID="$BUILD_ID+"  # + : uncommitted changes

WORK="$OUT_DIR/work"
rm -rf "$WORK" && mkdir -p "$WORK"

echo "== decode"
java -jar "$TOOLS_DIR/apktool.jar" d -f -o "$WORK/decoded" "$ORIGINAL_APK"

echo "== patch: targetSdkVersion -> $TARGET_SDK"
sed -i -E "s/^(  targetSdkVersion: ).*/\1$TARGET_SDK/" "$WORK/decoded/apktool.yml"
grep -qx "  targetSdkVersion: $TARGET_SDK" "$WORK/decoded/apktool.yml"

echo "== patch: game code and manifest"
python3 -I "$ROOT/tools/patch_smali.py" "$WORK/decoded"
python3 -I "$ROOT/tools/patch_native.py" "$WORK/decoded"
python3 -I "$ROOT/tools/refusal_window.py" check "$WORK/decoded/assets"
python3 -I "$ROOT/tools/checkout_window.py" check "$WORK/decoded/assets"
python3 -I "$ROOT/tools/rollback_texts.py" check "$WORK/decoded/assets"

echo "== translator: libphx.so for arm64-v8a"
"$ROOT/translator/deps.sh"
TBUILD="$OUT_DIR/translator-android"
cmake -S "$ROOT/translator" -B "$TBUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_NDK/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-21 -DANDROID_STL=c++_static -DPHX_BUILD_ID="$BUILD_ID" >/dev/null
ninja -C "$TBUILD" phx_shared
# Only arm64-v8a: the phone runs no 32-bit code. The 32-bit engine travels as a plain file that
# libphx.so loads; the other 32-bit libraries (self-update, push) belong to features that are off.
LIBDIR="$WORK/decoded/lib/arm64-v8a"
mkdir -p "$LIBDIR"
"$ANDROID_NDK"/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip -o "$LIBDIR/libphx.so" "$TBUILD/libphx.so"
mv "$WORK/decoded/lib/armeabi/libgame.so" "$LIBDIR/libgame_arm32.so"
rm -rf "$WORK/decoded/lib/armeabi"

echo "== compile our code (test build: $TEST_BUILD)"
mkdir -p "$WORK/gen/next/pocketheroes" "$WORK/stubs" "$WORK/classes"
cat > "$WORK/gen/next/pocketheroes/Flags.java" <<JAVA
package next.pocketheroes;

/** Generated by tools/build.sh. */
final class Flags {
    static final boolean TEST_BUILD = $TEST_BUILD;
    static final String BUILD_ID = "$BUILD_ID";
    private Flags() {}
}
JAVA
ANDROID_JAR="$TOOLS_DIR/android-4.1.1.4.jar"
javac -nowarn -Xlint:-options --release 8 -encoding UTF-8 -cp "$ANDROID_JAR" -d "$WORK/stubs" \
  $(find "$ROOT/patch/stubs" -name '*.java')
javac -nowarn -Xlint:-options --release 8 -encoding UTF-8 -cp "$ANDROID_JAR:$WORK/stubs" -d "$WORK/classes" \
  $(find "$ROOT/patch/java" "$WORK/gen" -name '*.java')
java -cp "$TOOLS_DIR/dalvik-dx.jar" com.android.dx.command.Main --dex --min-sdk-version=21 \
  --output="$WORK/classes2.dex" "$WORK/classes"

echo "== build"
java -jar "$TOOLS_DIR/apktool.jar" b -o "$WORK/unsigned.apk" "$WORK/decoded"
python3 -I - "$WORK/unsigned.apk" "$WORK/classes2.dex" <<'PY'
import sys, zipfile
with zipfile.ZipFile(sys.argv[1], "a", zipfile.ZIP_DEFLATED) as z:
    if "classes2.dex" in z.namelist():
        sys.exit("classes2.dex already present")
    z.write(sys.argv[2], "classes2.dex")
PY

echo "== align and sign"
PASS="$(cat "$KEYSTORE_PASS")"
java -jar "$TOOLS_DIR/uber-apk-signer.jar" -a "$WORK/unsigned.apk" -o "$WORK/signed" \
  --ks "$KEYSTORE" --ksAlias "$KEY_ALIAS" --ksPass "$PASS" --ksKeyPass "$PASS"
NAME=PocketHeroes-$([[ $TEST_BUILD == true ]] && echo test || echo final)-${BUILD_ID%+}.apk
mv "$WORK/signed/unsigned-aligned-signed.apk" "$OUT_DIR/$NAME"
echo "== done: $OUT_DIR/$NAME"
