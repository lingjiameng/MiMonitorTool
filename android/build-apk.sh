#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"

sdk="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Library/Android/sdk}}"
tools="$sdk/build-tools/34.0.0"
platform="$sdk/platforms/android-34/android.jar"

if ! command -v javac >/dev/null 2>&1; then
    if [[ -x /usr/libexec/java_home ]]; then
        export JAVA_HOME="$(/usr/libexec/java_home -v 21)"
        export PATH="$JAVA_HOME/bin:$PATH"
    fi
fi

if [[ ! -f "$platform" ]]; then
    echo "Android SDK platform not found: $platform" >&2
    exit 1
fi
for tool in aapt2 d8 zipalign apksigner; do
    if [[ ! -x "$tools/$tool" ]]; then
        echo "Missing Android SDK build-tool: $tools/$tool" >&2
        exit 1
    fi
done
d8="$sdk/cmdline-tools/latest/bin/d8"
[[ -x "$d8" ]] || d8="$tools/d8"

assets_src="$PWD/../Assets"
for jar in MtkDirectTool.jar VolDirectTool.jar ColorfulLedTool.jar; do
    if [[ ! -f "$assets_src/$jar" ]]; then
        echo "Missing runtime asset: $assets_src/$jar" >&2
        exit 1
    fi
done

web_dist="$PWD/../web/dist"
if [[ ! -f "$web_dist/index.html" ]]; then
    if [[ -d "$PWD/../web/node_modules" ]] && command -v npm >/dev/null 2>&1; then
        echo "Building web/ frontend..."
        (cd "$PWD/../web" && npm run build)
    else
        echo "Missing web/dist/index.html; run: (cd web && npm ci && npm run build)" >&2
        exit 1
    fi
fi

umask 077
mkdir -p build .keystore
work="$(mktemp -d "$PWD/build/work.XXXXXXXX")"
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/classes" "$work/dex" "$work/assets/web"
cp "$assets_src/MtkDirectTool.jar" "$assets_src/VolDirectTool.jar" "$assets_src/ColorfulLedTool.jar" "$work/assets/"
cp -R "$web_dist/." "$work/assets/web/"
find "$work/assets/web" -name '.*' -delete
find "$work/assets/web" -name '*.map' -delete

"$tools/aapt2" compile --dir res -o "$work/res.zip"
aapt_link_args=(-I "$platform" --manifest AndroidManifest.xml -A "$work/assets")
if [[ -n "${RELEASE_VERSION:-}" ]]; then
    aapt_link_args+=(--version-name "$RELEASE_VERSION")
fi
"$tools/aapt2" link "${aapt_link_args[@]}" \
    -o "$work/unsigned.apk" "$work/res.zip"
javac --release 17 -encoding UTF-8 -classpath "$platform" -d "$work/classes" src/com/gprocontrol/ble/*.java
jar cf "$work/classes.jar" -C "$work/classes" .
"$d8" --release --min-api 34 --lib "$platform" --output "$work/dex" "$work/classes.jar"
(
    cd "$work/dex"
    zip -q "$work/unsigned.apk" classes.dex
)
"$tools/zipalign" -f 4 "$work/unsigned.apk" "$work/aligned.apk"

keystore="${ANDROID_KEYSTORE_PATH:-.keystore/gprocontrol.jks}"
ks_alias="${ANDROID_KEY_ALIAS:-}"
ks_pass="${ANDROID_KEYSTORE_PASS:-android}"
key_pass="${ANDROID_KEY_PASS:-$ks_pass}"
if [[ ! -f "$keystore" ]]; then
    if [[ -n "${ANDROID_KEYSTORE_PATH:-}" ]]; then
        echo "Keystore not found: $keystore" >&2
        exit 1
    fi
    ks_alias="${ks_alias:-gprocontrol}"
    keytool -genkeypair -storetype JKS -keystore "$work/gprocontrol.jks" \
        -storepass "$ks_pass" -keypass "$key_pass" -alias "$ks_alias" \
        -dname 'CN=GProControl BLE' -keyalg RSA -keysize 2048 -validity 10000
    ln "$work/gprocontrol.jks" "$keystore" 2>/dev/null || [[ -f "$keystore" ]]
fi

if [[ -z "$ks_alias" ]]; then
    ks_alias="$(LC_ALL=C keytool -list -keystore "$keystore" -storepass "$ks_pass" 2>/dev/null \
        | awk -F',' '/PrivateKeyEntry/ {gsub(/^[ \t]+|[ \t]+$/, "", $1); print $1; exit}')"
fi

sign_args=(--ks "$keystore" --ks-pass "pass:$ks_pass" --key-pass "pass:$key_pass")
if [[ -n "$ks_alias" ]]; then
    sign_args+=(--ks-key-alias "$ks_alias")
fi
"$tools/apksigner" sign "${sign_args[@]}" --out "$work/GProControlBLE.apk" "$work/aligned.apk"
"$tools/apksigner" verify --verbose "$work/GProControlBLE.apk"
chmod 644 "$work/GProControlBLE.apk"
mv "$work/GProControlBLE.apk" build/GProControlBLE.apk
echo "Build succeeded: $PWD/build/GProControlBLE.apk"
