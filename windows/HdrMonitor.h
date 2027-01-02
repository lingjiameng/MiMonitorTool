#pragma once

#include <optional>
#include <string>
#include <vector>

namespace HdrMonitor
{
    struct DisplayInfo
    {
        std::wstring deviceName;   // e.g. \\.\DISPLAY1
        std::wstring deviceId;     // e.g. \\?\DISPLAY#XMI3009#...
        std::wstring productCode;  // e.g. XMI3009 / XMI27B3
        std::wstring friendlyName; // EDID monitor name, e.g. Redmi G Pro 32U / Redmi G Pro 27U
        std::wstring label;        // Friendly display label
        int width{ 0 };            // Active pixel width, e.g. 3840
        int height{ 0 };           // Active pixel height, e.g. 2160
        int refreshHz{ 0 };        // Rounded vertical refresh rate in Hz, e.g. 160 / 320
    };

    std::vector<DisplayInfo> EnumerateDisplays();
    std::optional<DisplayInfo> ResolveTargetDisplay(
        std::vector<DisplayInfo> const& displays,
        std::wstring const& configuredDeviceId);
    std::wstring ResolveMonitorDisplayName(std::wstring const& configuredDeviceId);

    enum class DisplayColorState
    {
        Sdr,
        Wcg, // Windows 11 24H2+ SDR Auto Color Management (ACM)
        Hdr,
    };

    // Queries current Windows display color state (SDR / WCG / HDR) for targetDeviceName
    std::optional<DisplayColorState> QueryDisplayColorState(std::wstring const& targetDeviceName = {});

    // Queries whether Windows HDR is active for targetDeviceName
    std::optional<bool> QueryWindowsHdrEnabled(std::wstring const& targetDeviceName = {});

    enum class HdrToggleResult
    {
        AlreadyMatched,
        Changed,
        Failed,
    };

    // Restores or switches Windows display color state strictly for targetDeviceName (returns Failed if empty).
    // On Windows 11 24H2+, Wcg ensures HDR is off and re-enables SDR WCG via DISPLAYCONFIG_SET_WCG_STATE.
    // On older Windows versions, Wcg behaves like Sdr and never invokes the legacy HDR toggle to enable WCG.
    HdrToggleResult SetDisplayColorState(DisplayColorState targetState, std::wstring const& targetDeviceName);

    // Toggles Windows HDR (Advanced Color) strictly for targetDeviceName (returns Failed if empty)
    HdrToggleResult SetWindowsHdrEnabled(bool enable, std::wstring const& targetDeviceName);
}
