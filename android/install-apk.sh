#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"

if [[ $# -lt 1 || $# -gt 2 || ! $1 =~ ^[0-9]{1,3}(\.[0-9]{1,3}){3}(:[0-9]{1,5})?$ ]]; then
    echo "Usage: $0 <monitor_ip[:5555]> [token]" >&2
    exit 2
fi

export LC_ALL=C
serial="$1"
[[ "$serial" == *:* ]] || serial="$serial:5555"
token="${2-}"
token_hex=""
if [[ -n "$token" ]]; then
    if [[ ${#token} -lt 1 || ${#token} -gt 113 || "$token" =~ [[:cntrl:]] ]]; then
        echo "Token must be 1-113 bytes without control characters." >&2
        exit 2
    fi
    token_hex="$(printf '%s' "$token" | od -An -v -tx1 | tr -d '[:space:]')"
fi

apk="$PWD/build/GProControlBLE.apk"
if [[ ! -f "$apk" ]]; then
    echo "Run ./android/build-apk.sh first." >&2
    exit 1
fi
adb_path="$(command -v adb || true)"
if [[ -z "$adb_path" ]]; then
    adb_path="${ANDROID_SDK_ROOT:-${ANDROID_HOME:-$HOME/Library/Android/sdk}}/platform-tools/adb"
fi
if [[ ! -x "$adb_path" ]]; then
    echo "adb not found in PATH or ANDROID_HOME." >&2
    exit 1
fi

package="com.gprocontrol.ble"
accessibility="$package/.KeepAliveAccessibilityService"
device=("$adb_path" -s "$serial")

"$adb_path" connect "$serial"
"${device[@]}" install -r -d "$apk"
for permission in BLUETOOTH_ADVERTISE BLUETOOTH_CONNECT BLUETOOTH_SCAN POST_NOTIFICATIONS WRITE_SECURE_SETTINGS; do
    "${device[@]}" shell pm grant "$package" "android.permission.$permission"
done
"${device[@]}" shell pm grant "$package" "android.permission.RECORD_AUDIO" || true
"${device[@]}" shell cmd deviceidle whitelist "+$package"

enabled="$( "${device[@]}" shell settings get secure enabled_accessibility_services | tr -d '\r' )"
[[ "$enabled" != "null" ]] || enabled=""
case ":$enabled:" in
    *":$accessibility:"*|*":$package/$package.KeepAliveAccessibilityService:"*) ;;
    *)
        updated="${enabled:+$enabled:}$accessibility"
        quoted="${updated//\'/\'\\\'\'}"
        "${device[@]}" shell "settings put secure enabled_accessibility_services '$quoted'"
        ;;
esac
"${device[@]}" shell settings put secure accessibility_enabled 1

if [[ -n "$token_hex" ]]; then
    result="$( "${device[@]}" shell "am broadcast --include-stopped-packages \
        -n '$package/.MainActivity\$TokenReceiver' -a $package.ACTION_SET_TOKEN --es token_hex $token_hex" )"
    if [[ "$result" != *"result=-1"* ]]; then
        echo "Failed to configure BLE Token on APK." >&2
        exit 1
    fi
fi
"${device[@]}" shell am start -W -n "$package/.MainActivity"
if [[ -n "$token" ]]; then
    echo "GProControl BLE installed and started. Token updated."
else
    echo "GProControl BLE installed and started. Keeping device token (view on monitor screen)."
fi
