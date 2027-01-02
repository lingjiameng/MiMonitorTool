#include "pch.h"

#include "HdrMonitor.h"

#include <cmath>
#include <wrl/client.h>

#pragma comment(lib, "dxgi.lib")

namespace
{
    std::wstring ExtractProductCode(std::wstring const& deviceId)
    {
        auto first = deviceId.find(L'#');
        if (first == std::wstring::npos) return {};
        auto second = deviceId.find(L'#', first + 1);
        if (second == std::wstring::npos) return deviceId.substr(first + 1);
        return deviceId.substr(first + 1, second - first - 1);
    }

    bool StartsWithCaseInsensitive(std::wstring const& text, std::wstring const& prefix)
    {
        if (text.size() < prefix.size()) return false;
        for (size_t i = 0; i < prefix.size(); ++i)
        {
            if (towupper(text[i]) != towupper(prefix[i])) return false;
        }
        return true;
    }
    std::wstring ToLowerWide(std::wstring s)
    {
        for (auto& ch : s) ch = static_cast<wchar_t>(towlower(ch));
        return s;
    }

    std::wstring TrimWide(std::wstring s)
    {
        while (!s.empty() && iswspace(s.front())) s.erase(s.begin());
        while (!s.empty() && iswspace(s.back())) s.pop_back();
        return s;
    }

    struct DisplayConfigMeta
    {
        std::wstring friendlyName;
        int refreshHz{ 0 };
        bool isInternal{ false };
    };

    struct DisplayConfigMetaMaps
    {
        std::map<std::wstring, DisplayConfigMeta> byDevicePathLower;
        std::map<std::wstring, DisplayConfigMeta> byGdiName;
    };

    bool IsInternalOutputTech(DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY tech)
    {
        return tech == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL ||
               tech == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED ||
               tech == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_UDI_EMBEDDED;
    }

    DisplayConfigMetaMaps QueryDisplayConfigMeta()
    {
        DisplayConfigMetaMaps out;
        UINT32 pathCount = 0;
        UINT32 modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || pathCount == 0)
            return out;

        std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS)
            return out;

        for (UINT32 i = 0; i < pathCount; ++i)
        {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME src{};
            src.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            src.header.size = sizeof(src);
            src.header.adapterId = paths[i].sourceInfo.adapterId;
            src.header.id = paths[i].sourceInfo.id;
            if (DisplayConfigGetDeviceInfo(&src.header) != ERROR_SUCCESS) continue;

            DisplayConfigMeta meta{};
            std::wstring devicePathLower;
            DISPLAYCONFIG_TARGET_DEVICE_NAME tgt{};
            tgt.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
            tgt.header.size = sizeof(tgt);
            tgt.header.adapterId = paths[i].targetInfo.adapterId;
            tgt.header.id = paths[i].targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&tgt.header) == ERROR_SUCCESS)
            {
                meta.friendlyName = TrimWide(tgt.monitorFriendlyDeviceName);
                meta.isInternal = IsInternalOutputTech(tgt.outputTechnology);
                if (tgt.monitorDevicePath[0] != L'\0')
                    devicePathLower = ToLowerWide(tgt.monitorDevicePath);
            }
            if (!meta.isInternal)
                meta.isInternal = IsInternalOutputTech(paths[i].targetInfo.outputTechnology);

            UINT32 tIdx = paths[i].targetInfo.modeInfoIdx;
            if (tIdx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID && tIdx < modeCount &&
                modes[tIdx].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_TARGET)
            {
                auto const& vsync = modes[tIdx].targetMode.targetVideoSignalInfo.vSyncFreq;
                if (vsync.Denominator > 0 && vsync.Numerator > 0)
                    meta.refreshHz = static_cast<int>(std::lround(static_cast<double>(vsync.Numerator) / vsync.Denominator));
            }

            if (!devicePathLower.empty())
                out.byDevicePathLower[devicePathLower] = meta;
            if (!meta.friendlyName.empty() || meta.refreshHz > 0 || meta.isInternal)
                out.byGdiName.emplace(src.viewGdiDeviceName, std::move(meta));
        }
        return out;
    }
}

std::vector<HdrMonitor::DisplayInfo> HdrMonitor::EnumerateDisplays()
{
    auto metaMaps = QueryDisplayConfigMeta();
    std::vector<DisplayInfo> result;
    for (DWORD adapterIdx = 0;; ++adapterIdx)
    {
        DISPLAY_DEVICEW adapter{};
        adapter.cb = sizeof(adapter);
        if (!EnumDisplayDevicesW(nullptr, adapterIdx, &adapter, 0)) break;
        if (!(adapter.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;

        for (DWORD monIdx = 0;; ++monIdx)
        {
            DISPLAY_DEVICEW monitor{};
            monitor.cb = sizeof(monitor);
            if (!EnumDisplayDevicesW(adapter.DeviceName, monIdx, &monitor, EDD_GET_DEVICE_INTERFACE_NAME)) break;
            if (!(monitor.StateFlags & DISPLAY_DEVICE_ACTIVE)) continue;
            if (monitor.DeviceID[0] == L'\0') continue;

            DisplayInfo info;
            info.deviceName = adapter.DeviceName;
            info.deviceId = monitor.DeviceID;
            info.productCode = ExtractProductCode(info.deviceId);

            bool isInternal = false;
            auto pathKey = ToLowerWide(info.deviceId);
            if (auto it = metaMaps.byDevicePathLower.find(pathKey); it != metaMaps.byDevicePathLower.end())
            {
                info.friendlyName = it->second.friendlyName;
                info.refreshHz = it->second.refreshHz;
                isInternal = it->second.isInternal;
            }
            else if (auto it2 = metaMaps.byGdiName.find(info.deviceName); it2 != metaMaps.byGdiName.end())
            {
                info.friendlyName = it2->second.friendlyName;
                info.refreshHz = it2->second.refreshHz;
                isInternal = it2->second.isInternal;
            }

            DEVMODEW dm{};
            dm.dmSize = sizeof(dm);
            if (EnumDisplaySettingsExW(adapter.DeviceName, ENUM_CURRENT_SETTINGS, &dm, 0))
            {
                info.width = static_cast<int>(dm.dmPelsWidth);
                info.height = static_cast<int>(dm.dmPelsHeight);
                if (info.refreshHz <= 0 && dm.dmDisplayFrequency > 1)
                    info.refreshHz = static_cast<int>(dm.dmDisplayFrequency);
            }

            std::wstring slot = info.deviceName;
            auto slash = slot.rfind(L'\\');
            if (slash != std::wstring::npos) slot = slot.substr(slash + 1);

            std::wstring namePart;
            if (!info.friendlyName.empty())
                namePart = info.friendlyName;
            else if (isInternal)
                namePart = info.productCode.empty() ? L"内置屏幕" : (L"内置屏幕 (" + info.productCode + L")");
            else
                namePart = info.productCode;

            std::wstring label = namePart.empty() ? slot : namePart;
            if (info.width > 0 && info.height > 0)
                label += L" · " + std::to_wstring(info.width) + L"×" + std::to_wstring(info.height);
            if (!namePart.empty() && !slot.empty())
                label += L" · " + slot;
            info.label = std::move(label);
            result.push_back(std::move(info));
        }
    }
    return result;
}

std::optional<HdrMonitor::DisplayInfo> HdrMonitor::ResolveTargetDisplay(
    std::vector<DisplayInfo> const& displays,
    std::wstring const& configuredDeviceId)
{
    if (!configuredDeviceId.empty())
    {
        auto targetLower = ToLowerWide(configuredDeviceId);
        for (auto const& d : displays)
            if (ToLowerWide(d.deviceId) == targetLower) return d;
        return std::nullopt;
    }

    // Auto-match Xiaomi/Redmi monitors by EDID vendor "XMI" or friendly name ("Redmi"/"Xiaomi"/"Mi Monitor")
    auto isXiaomiMonitor = [](DisplayInfo const& d) {
        if (StartsWithCaseInsensitive(d.productCode, L"XMI")) return true;
        std::wstring lower = ToLowerWide(d.friendlyName);
        return lower.find(L"redmi") != std::wstring::npos ||
               lower.find(L"xiaomi") != std::wstring::npos ||
               lower.find(L"mi monitor") != std::wstring::npos;
    };

    std::vector<DisplayInfo> matches;
    for (auto const& d : displays)
    {
        if (isXiaomiMonitor(d))
            matches.push_back(d);
    }
    if (matches.size() == 1) return matches.front();
    return std::nullopt;
}

std::wstring HdrMonitor::ResolveMonitorDisplayName(std::wstring const& configuredDeviceId)
{
    auto displays = EnumerateDisplays();
    auto target = ResolveTargetDisplay(displays, configuredDeviceId);
    if (target)
    {
        if (!target->friendlyName.empty()) return target->friendlyName;
        if (!target->productCode.empty()) return target->productCode;
    }
    return L"小米显示器";
}

namespace
{
    // Windows 11 24H2+ (Build 26100+) separated HDR/WCG DisplayConfig API.
    // Declared locally so builds succeed on both older and 26100+ Windows SDKs.
    constexpr DISPLAYCONFIG_DEVICE_INFO_TYPE kGetAdvancedColorInfo2 =
        static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(15);
    constexpr DISPLAYCONFIG_DEVICE_INFO_TYPE kSetHdrState =
        static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(16);
    constexpr DISPLAYCONFIG_DEVICE_INFO_TYPE kSetWcgState =
        static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(17);

    enum GProAdvancedColorMode : UINT32
    {
        GProAdvancedColorModeSdr = 0,
        GProAdvancedColorModeWcg = 1,
        GProAdvancedColorModeHdr = 2,
    };

    struct GProDisplayConfigGetAdvancedColorInfo2
    {
        DISPLAYCONFIG_DEVICE_INFO_HEADER header;
        union
        {
            struct
            {
                UINT32 advancedColorSupported : 1;
                UINT32 advancedColorActive : 1;
                UINT32 reserved1 : 1;
                UINT32 advancedColorLimitedByPolicy : 1;
                UINT32 highDynamicRangeSupported : 1;
                UINT32 highDynamicRangeUserEnabled : 1;
                UINT32 wideColorSupported : 1;
                UINT32 wideColorUserEnabled : 1;
                UINT32 reserved : 24;
            };
            UINT32 value;
        };
        DISPLAYCONFIG_COLOR_ENCODING colorEncoding;
        UINT32 bitsPerColorChannel;
        GProAdvancedColorMode activeColorMode;
    };

    struct GProDisplayConfigSetHdrState
    {
        DISPLAYCONFIG_DEVICE_INFO_HEADER header;
        union
        {
            struct
            {
                UINT32 enableHdr : 1;
                UINT32 reserved : 31;
            };
            UINT32 value;
        };
    };

    struct GProDisplayConfigSetWcgState
    {
        DISPLAYCONFIG_DEVICE_INFO_HEADER header;
        union
        {
            struct
            {
                UINT32 enableWcg : 1;
                UINT32 reserved : 31;
            };
            UINT32 value;
        };
    };

    static_assert(sizeof(GProDisplayConfigGetAdvancedColorInfo2) == 36, "Unexpected DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 size");
    static_assert(sizeof(GProDisplayConfigSetHdrState) == 24, "Unexpected DISPLAYCONFIG_SET_HDR_STATE size");
    static_assert(sizeof(GProDisplayConfigSetWcgState) == 24, "Unexpected DISPLAYCONFIG_SET_WCG_STATE size");

    std::optional<HdrMonitor::DisplayColorState> QueryPathColorState(DISPLAYCONFIG_PATH_INFO const& path)
    {
        GProDisplayConfigGetAdvancedColorInfo2 getInfo2{};
        getInfo2.header.type = kGetAdvancedColorInfo2;
        getInfo2.header.size = sizeof(getInfo2);
        getInfo2.header.adapterId = path.targetInfo.adapterId;
        getInfo2.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&getInfo2.header) == ERROR_SUCCESS)
        {
            if (getInfo2.activeColorMode == GProAdvancedColorModeHdr)
                return HdrMonitor::DisplayColorState::Hdr;
            if (getInfo2.activeColorMode == GProAdvancedColorModeWcg)
                return HdrMonitor::DisplayColorState::Wcg;
            return HdrMonitor::DisplayColorState::Sdr;
        }

        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO getInfo{};
        getInfo.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
        getInfo.header.size = sizeof(getInfo);
        getInfo.header.adapterId = path.targetInfo.adapterId;
        getInfo.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&getInfo.header) == ERROR_SUCCESS)
            return (getInfo.advancedColorEnabled && !getInfo.wideColorEnforced)
                ? HdrMonitor::DisplayColorState::Hdr
                : HdrMonitor::DisplayColorState::Sdr;

        return std::nullopt;
    }
}

std::optional<HdrMonitor::DisplayColorState> HdrMonitor::QueryDisplayColorState(std::wstring const& targetDeviceName)
{
    // Strictly require a resolved target display — never fall back to unrelated screens
    // when controlling a monitor remotely over LAN/BLE.
    if (targetDeviceName.empty())
        return std::nullopt;

    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || pathCount == 0)
        return std::nullopt;

    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS)
        return std::nullopt;

    for (UINT32 i = 0; i < pathCount; ++i)
    {
        auto const& path = paths[i];
        DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName{};
        sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        sourceName.header.size = sizeof(sourceName);
        sourceName.header.adapterId = path.sourceInfo.adapterId;
        sourceName.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&sourceName.header) != ERROR_SUCCESS)
            continue;
        if (targetDeviceName != sourceName.viewGdiDeviceName)
            continue;
        return QueryPathColorState(path);
    }

    return std::nullopt;
}

std::optional<bool> HdrMonitor::QueryWindowsHdrEnabled(std::wstring const& targetDeviceName)
{
    auto state = QueryDisplayColorState(targetDeviceName);
    if (!state) return std::nullopt;
    return (*state == DisplayColorState::Hdr);
}

HdrMonitor::HdrToggleResult HdrMonitor::SetDisplayColorState(DisplayColorState targetState, std::wstring const& targetDeviceName)
{
    // Strictly require a resolved target display — never toggle HDR/WCG on all connected monitors
    if (targetDeviceName.empty())
        return HdrToggleResult::Failed;

    UINT32 pathCount = 0;
    UINT32 modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS || pathCount == 0)
        return HdrToggleResult::Failed;

    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) != ERROR_SUCCESS)
        return HdrToggleResult::Failed;

    for (UINT32 i = 0; i < pathCount; ++i)
    {
        auto const& path = paths[i];
        DISPLAYCONFIG_SOURCE_DEVICE_NAME sourceName{};
        sourceName.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        sourceName.header.size = sizeof(sourceName);
        sourceName.header.adapterId = path.sourceInfo.adapterId;
        sourceName.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&sourceName.header) != ERROR_SUCCESS)
            continue;
        if (targetDeviceName != sourceName.viewGdiDeviceName)
            continue;

        // Prefer Windows 11 24H2+ separated HDR/WCG API so Auto Color Management (ACM / WCG)
        // in SDR mode is distinguished from HDR and can be restored cleanly after EDID switches.
        GProDisplayConfigGetAdvancedColorInfo2 getInfo2{};
        getInfo2.header.type = kGetAdvancedColorInfo2;
        getInfo2.header.size = sizeof(getInfo2);
        getInfo2.header.adapterId = path.targetInfo.adapterId;
        getInfo2.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&getInfo2.header) == ERROR_SUCCESS)
        {
            if (targetState == DisplayColorState::Hdr)
            {
                if (!getInfo2.highDynamicRangeSupported)
                    return HdrToggleResult::Failed;
                if (getInfo2.activeColorMode == GProAdvancedColorModeHdr)
                    return HdrToggleResult::AlreadyMatched;

                GProDisplayConfigSetHdrState setHdr{};
                setHdr.header.type = kSetHdrState;
                setHdr.header.size = sizeof(setHdr);
                setHdr.header.adapterId = path.targetInfo.adapterId;
                setHdr.header.id = path.targetInfo.id;
                setHdr.enableHdr = 1u;
                return DisplayConfigSetDeviceInfo(&setHdr.header) == ERROR_SUCCESS
                    ? HdrToggleResult::Changed
                    : HdrToggleResult::Failed;
            }

            if (targetState == DisplayColorState::Sdr)
            {
                if (getInfo2.activeColorMode != GProAdvancedColorModeHdr)
                    return HdrToggleResult::AlreadyMatched;

                GProDisplayConfigSetHdrState setHdr{};
                setHdr.header.type = kSetHdrState;
                setHdr.header.size = sizeof(setHdr);
                setHdr.header.adapterId = path.targetInfo.adapterId;
                setHdr.header.id = path.targetInfo.id;
                setHdr.enableHdr = 0u;
                return DisplayConfigSetDeviceInfo(&setHdr.header) == ERROR_SUCCESS
                    ? HdrToggleResult::Changed
                    : HdrToggleResult::Failed;
            }

            // targetState == DisplayColorState::Wcg
            if (getInfo2.activeColorMode == GProAdvancedColorModeWcg)
                return HdrToggleResult::AlreadyMatched;

            bool changed = false;
            if (getInfo2.activeColorMode == GProAdvancedColorModeHdr)
            {
                GProDisplayConfigSetHdrState setHdr{};
                setHdr.header.type = kSetHdrState;
                setHdr.header.size = sizeof(setHdr);
                setHdr.header.adapterId = path.targetInfo.adapterId;
                setHdr.header.id = path.targetInfo.id;
                setHdr.enableHdr = 0u;
                if (DisplayConfigSetDeviceInfo(&setHdr.header) != ERROR_SUCCESS)
                    return HdrToggleResult::Failed;
                changed = true;
                if (DisplayConfigGetDeviceInfo(&getInfo2.header) != ERROR_SUCCESS)
                    return HdrToggleResult::Changed;
            }

            if (getInfo2.activeColorMode == GProAdvancedColorModeSdr &&
                getInfo2.wideColorSupported && !getInfo2.advancedColorLimitedByPolicy)
            {
                GProDisplayConfigSetWcgState setWcg{};
                setWcg.header.type = kSetWcgState;
                setWcg.header.size = sizeof(setWcg);
                setWcg.header.adapterId = path.targetInfo.adapterId;
                setWcg.header.id = path.targetInfo.id;
                setWcg.enableWcg = 1u;
                if (DisplayConfigSetDeviceInfo(&setWcg.header) == ERROR_SUCCESS)
                    changed = true;
                else if (!changed)
                    return HdrToggleResult::Failed;
            }
            return changed ? HdrToggleResult::Changed : HdrToggleResult::AlreadyMatched;
        }

        // Fallback for Windows 10 / Windows 11 <= 23H2 (never use legacy HDR toggle for WCG)
        bool const enable = (targetState == DisplayColorState::Hdr);
        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO getInfo{};
        getInfo.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO;
        getInfo.header.size = sizeof(getInfo);
        getInfo.header.adapterId = path.targetInfo.adapterId;
        getInfo.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&getInfo.header) != ERROR_SUCCESS)
            return HdrToggleResult::Failed;
        if (!getInfo.advancedColorSupported)
            return HdrToggleResult::Failed;

        bool const legacyHdrActive = getInfo.advancedColorEnabled && !getInfo.wideColorEnforced;
        if (legacyHdrActive == enable)
            return HdrToggleResult::AlreadyMatched;

        DISPLAYCONFIG_SET_ADVANCED_COLOR_STATE setState{};
        setState.header.type = DISPLAYCONFIG_DEVICE_INFO_SET_ADVANCED_COLOR_STATE;
        setState.header.size = sizeof(setState);
        setState.header.adapterId = path.targetInfo.adapterId;
        setState.header.id = path.targetInfo.id;
        setState.enableAdvancedColor = enable ? 1u : 0u;
        return DisplayConfigSetDeviceInfo(&setState.header) == ERROR_SUCCESS
            ? HdrToggleResult::Changed
            : HdrToggleResult::Failed;
    }
    return HdrToggleResult::Failed;
}

HdrMonitor::HdrToggleResult HdrMonitor::SetWindowsHdrEnabled(bool enable, std::wstring const& targetDeviceName)
{
    return SetDisplayColorState(enable ? DisplayColorState::Hdr : DisplayColorState::Sdr, targetDeviceName);
}
