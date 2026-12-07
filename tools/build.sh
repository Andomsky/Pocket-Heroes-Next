#!/usr/bin/env bash
# Build the patched Pocket Heroes APK from the original one.
#
#   tools/build.sh [--target-sdk N]
#
# Environment:
#   ORIGINAL_APK   original Pocket Heroes 2.0.5 APK (default: original/Pocket-Heroes-v2.0.5.apk)
#   KEYSTORE       signing keystore (default: keys/release.keystore)
#   KEYSTORE_PASS  file holding the keystore password (default: keys/release.pass)
#   KEY_ALIAS      key alias (default: pockethero)
#   OUT_DIR        output folder (default: build)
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
TARGET_SDK=23

while [[ $# -gt 0 ]]; do
  case "$1" in
    --target-sdk) TARGET_SDK="$2"; shift 2 ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
done

ORIGINAL_SHA256=4c3b88d1cdc27f1ab21b4ab0febaf47968673218afce4c7304ab5cd9e50f1f17
APKTOOL_URL=https://github.com/iBotPeaches/Apktool/releases/download/v2.12.1/apktool_2.12.1.jar
APKTOOL_SHA256=66cf4524a4a45a7f56567d08b2c9b6ec237bcdd78cee69fd4a59c8a0243aeafa
SIGNER_URL=https://github.com/patrickfav/uber-apk-signer/releases/download/v1.3.0/uber-apk-signer-1.3.0.jar
SIGNER_SHA256=e1299fd6fcf4da527dd53735b56127e8ea922a321128123b9c32d619bba1d835

fetch() { # url sha256 dest
  if [[ ! -f "$3" ]]; then
    mkdir -p "$(dirname "$3")"
    curl -sSL --max-time 600 -o "$3.part" "$1"
    mv "$3.part" "$3"
  fi
  echo "$2  $3" | sha256sum -c --quiet - || { echo "checksum mismatch: $3" >&2; exit 1; }
}

[[ -f "$ORIGINAL_APK" ]] || { echo "original APK not found: $ORIGINAL_APK" >&2; exit 1; }
echo "$ORIGINAL_SHA256  $ORIGINAL_APK" | sha256sum -c --quiet - \
  || { echo "this is not the original Pocket Heroes 2.0.5 APK" >&2; exit 1; }
[[ -f "$KEYSTORE" && -f "$KEYSTORE_PASS" ]] || { echo "keystore or password file missing" >&2; exit 1; }

fetch "$APKTOOL_URL" "$APKTOOL_SHA256" "$TOOLS_DIR/apktool.jar"
fetch "$SIGNER_URL" "$SIGNER_SHA256" "$TOOLS_DIR/uber-apk-signer.jar"

WORK="$OUT_DIR/work"
rm -rf "$WORK" && mkdir -p "$WORK"

echo "== decode"
java -jar "$TOOLS_DIR/apktool.jar" d -f -o "$WORK/decoded" "$ORIGINAL_APK"

echo "== patch: targetSdkVersion -> $TARGET_SDK"
sed -i -E "s/^(  targetSdkVersion: ).*/\1$TARGET_SDK/" "$WORK/decoded/apktool.yml"
grep -qx "  targetSdkVersion: $TARGET_SDK" "$WORK/decoded/apktool.yml"

echo "== build"
java -jar "$TOOLS_DIR/apktool.jar" b -o "$WORK/unsigned.apk" "$WORK/decoded"

echo "== align and sign"
PASS="$(cat "$KEYSTORE_PASS")"
java -jar "$TOOLS_DIR/uber-apk-signer.jar" -a "$WORK/unsigned.apk" -o "$WORK/signed" \
  --ks "$KEYSTORE" --ksAlias "$KEY_ALIAS" --ksPass "$PASS" --ksKeyPass "$PASS"
mv "$WORK/signed/unsigned-aligned-signed.apk" "$OUT_DIR/PocketHeroes-patched.apk"
echo "== done: $OUT_DIR/PocketHeroes-patched.apk"
