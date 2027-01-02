#!/bin/zsh
set -euo pipefail
cd "$(dirname "$0")/.."

VERSION="${RELEASE_VERSION:-$(tr -d '\r\n' < windows/VERSION.txt)}"
APP="macos/build/GProControl.app"
BIN_DIR="macos/build/bin"
rm -rf "$APP" "$BIN_DIR"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$BIN_DIR"

swiftc -O -swift-version 5 -parse-as-library \
  -target arm64-apple-macos13.0 \
  macos/Sources/Core/*.swift \
  macos/Sources/App/*.swift \
  -o "$BIN_DIR/GProControl-arm64"

swiftc -O -swift-version 5 -parse-as-library \
  -target x86_64-apple-macos13.0 \
  macos/Sources/Core/*.swift \
  macos/Sources/App/*.swift \
  -o "$BIN_DIR/GProControl-x86_64"

lipo -create \
  "$BIN_DIR/GProControl-arm64" \
  "$BIN_DIR/GProControl-x86_64" \
  -output "$APP/Contents/MacOS/GProControl"
rm -rf "$BIN_DIR"
lipo -info "$APP/Contents/MacOS/GProControl"

BUILD_COMMIT=""
if [[ -z "${RELEASE_VERSION:-}" ]]; then
  BUILD_COMMIT="$(git rev-parse --short HEAD 2>/dev/null || true)"
fi

cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>GProControl</string>
    <key>CFBundleDisplayName</key><string>GProControl</string>
    <key>CFBundleIdentifier</key><string>com.gprocontrol.app</string>
    <key>CFBundleExecutable</key><string>GProControl</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>${VERSION}</string>
    <key>CFBundleVersion</key><string>${VERSION}</string>
    <key>GProBuildCommit</key><string>${BUILD_COMMIT}</string>
    <key>LSMinimumSystemVersion</key><string>13.0</string>
    <key>LSUIElement</key><true/>
    <key>NSHighResolutionCapable</key><true/>
    <key>NSPrincipalClass</key><string>NSApplication</string>
    <key>NSBluetoothAlwaysUsageDescription</key><string>通过蓝牙连接 Redmi G Pro 显示器并进行硬件控制。</string>
    <key>NSLocalNetworkUsageDescription</key><string>通过局域网发现并直连 Redmi G Pro 显示器伴侣服务。</string>
</dict>
</plist>
PLIST

for jar in MtkDirectTool VolDirectTool ColorfulLedTool; do
  if [[ -f "Assets/${jar}.jar" ]]; then
    cp "Assets/${jar}.jar" "$APP/Contents/Resources/${jar}.jar"
  fi
done

if [[ -f "android/build/GProControlBLE.apk" ]]; then
  cp "android/build/GProControlBLE.apk" "$APP/Contents/Resources/GProControlBLE.apk"
fi

if [[ -n "${BUNDLED_ADB_PATH:-}" && -f "${BUNDLED_ADB_PATH}" ]]; then
  cp "${BUNDLED_ADB_PATH}" "$APP/Contents/Resources/adb"
  chmod +x "$APP/Contents/Resources/adb"
fi

for doc in LICENSE NOTICE; do
  if [[ -f "${doc}" ]]; then
    cp "${doc}" "$APP/Contents/Resources/${doc}"
  fi
done

SIGN_IDENTITY="${CODESIGN_IDENTITY:--}"
SIGN_ARGS=(--force --deep --sign "$SIGN_IDENTITY")
if [[ -n "${CODESIGN_KEYCHAIN:-}" ]]; then
  SIGN_ARGS+=(--keychain "$CODESIGN_KEYCHAIN")
fi
codesign "${SIGN_ARGS[@]}" "$APP"
echo "Build succeeded: $PWD/$APP (version=$VERSION, sign=$SIGN_IDENTITY)"
