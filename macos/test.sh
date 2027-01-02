#!/bin/zsh
set -euo pipefail
cd "$(dirname "$0")/.."

TMP_BIN="$(mktemp -t gprocontrol_macos_tests)"
trap 'rm -f "$TMP_BIN"' EXIT

swiftc -swift-version 5 \
  macos/Sources/Core/MonitorTypes.swift \
  macos/Sources/Core/Config.swift \
  macos/Sources/Core/Protocol.swift \
  macos/Sources/Core/PresetEngine.swift \
  macos/Sources/Core/VolumeControl.swift \
  macos/Sources/Core/UpdateChecker.swift \
  macos/Sources/Core/MicClient.swift \
  macos/Tests/main.swift \
  -o "$TMP_BIN"

"$TMP_BIN"
