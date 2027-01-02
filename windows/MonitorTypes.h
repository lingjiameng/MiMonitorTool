#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace GPro
{
    struct SourceItem
    {
        int id;
        char const* nameUtf8;
        wchar_t const* nameWide;
    };

    inline constexpr SourceItem kSourceItems[] = {
        { 29, "DP",     L"DP" },
        { 23, "HDMI 1", L"HDMI 1" },
        { 24, "HDMI 2", L"HDMI 2" },
        { 30, "USB-C",  L"USB-C" },
    };

    inline bool IsValidSource(int id)
    {
        return id == 23 || id == 24 || id == 29 || id == 30;
    }

    inline bool IsDpSource(int id)
    {
        return id == 29 || id == 30;
    }

    inline wchar_t const* SourceNameW(int id)
    {
        for (auto const& item : kSourceItems)
            if (item.id == id) return item.nameWide;
        return L"未知";
    }

    inline char const* SourceNameUtf8(int id)
    {
        for (auto const& item : kSourceItems)
            if (item.id == id) return item.nameUtf8;
        return "未知";
    }

    // MTK picture mode SDR/HDR & group helpers (matching Mimonitor_Toolbox)
    inline bool IsHdrPictureMode(int mode)
    {
        switch (mode)
        {
        case 4: case 5: case 6: case 13:
        case 15: case 16: case 17: case 18: case 19: case 22:
        case 25: case 26: case 27: case 28: case 29:
        case 30: case 31: case 32: case 33: case 34: case 35:
        case 55: case 59: case 61: case 76:
            return true;
        default:
            return false;
        }
    }

    inline bool IsGamePictureMode(int mode)
    {
        switch (mode)
        {
        case 10: case 13: case 16:
        case 25: case 26: case 27: case 28: case 29:
        case 64: case 65: case 66: case 67: case 68:
            return true;
        default:
            return false;
        }
    }

    inline bool IsMemcGamePictureMode(int mode)
    {
        if (IsGamePictureMode(mode)) return true;
        return mode == 4 || mode == 15 || mode == 19;
    }

    // Collapse underlying MTK sub-modes into UI primary groups: 14 (Standard), 10 (Game), 9 (Movie)
    inline std::optional<int> PrimaryPictureMode(int mode)
    {
        if (mode == 14 || mode == 18 || (mode >= 69 && mode <= 73) || (mode >= 30 && mode <= 34))
            return 14;
        if (IsGamePictureMode(mode))
            return 10;
        if (mode == 9 || mode == 17)
            return 9;
        return std::nullopt;
    }

    // Route UI primary mode (14/10/9) into SDR (14/10/9) or HDR (18/16/17) MTK slot
    inline int ResolveTargetPictureMode(int mode, bool isHdr)
    {
        auto primary = PrimaryPictureMode(mode);
        if (!primary) return mode;
        if (isHdr)
        {
            if (IsHdrPictureMode(mode)) return mode;
            if (*primary == 14) return 18;
            if (*primary == 10) return 16;
            if (*primary == 9) return 17;
        }
        else
        {
            if (!IsHdrPictureMode(mode)) return mode;
            return *primary;
        }
        return mode;
    }

    inline wchar_t const* PictureSceneNameW(int mode)
    {
        switch (mode)
        {
        case 0: return L"自定义";
        case 2: return L"体育";
        case 3: return L"图片";
        case 4: return L"Dolby Vision Filmmaker";
        case 5: return L"Dolby Vision IQ";
        case 6: return L"Dolby Vision 暗场";
        case 9: return L"电影";
        case 10: return L"游戏";
        case 13: return L"Dolby Vision 游戏";
        case 14: return L"标准";
        case 15: return L"HDR";
        case 16: return L"HDR 游戏";
        case 17: return L"HDR 电影";
        case 18: return L"HDR 标准";
        case 19: return L"HDR 图片";
        case 22: return L"IMAX";
        case 25: return L"HDR 游戏 FPS";
        case 26: return L"HDR 游戏 RPG";
        case 27: return L"HDR 游戏 RTS";
        case 28: return L"HDR 游戏 MOBA";
        case 29: return L"HDR 游戏 SPT";
        case 30: return L"HDR PC AdobeRGB";
        case 31: return L"HDR PC DCI-P3";
        case 32: return L"HDR PC CG";
        case 33: return L"HDR PC 暗房";
        case 34: return L"HDR PC sRGB";
        case 35: return L"HDR10+";
        case 55: return L"HLG";
        case 64: return L"SDR 游戏 FPS";
        case 65: return L"SDR 游戏 RPG";
        case 66: return L"SDR 游戏 RTS";
        case 67: return L"SDR 游戏 MOBA";
        case 68: return L"SDR 游戏 SPT";
        case 69: return L"SDR PC AdobeRGB";
        case 70: return L"SDR PC DCI-P3";
        case 71: return L"SDR PC CG";
        case 72: return L"SDR PC 暗房";
        case 73: return L"SDR PC sRGB";
        case 75: return L"Filmmaker";
        case 76: return L"HDR Filmmaker";
        default: return L"未知模式";
        }
    }

    // Color temperature mapping: Xiaomi UI enum <-> MTK register enum
    inline int XiaomiToMtkColorTemp(int ui)
    {
        switch (ui)
        {
        case 0: return 1; // 冷色
        case 1: return 2; // 标准
        case 2: return 3; // 暖色
        case 3: return 0; // 自定义
        case 4: return 4;
        case 5: return 5;
        case 8: return 6; // 原色
        default: return -1;
        }
    }

    inline int MtkToXiaomiColorTemp(int mtk)
    {
        switch (mtk)
        {
        case 1: return 0;
        case 2: return 1;
        case 3: return 2;
        case 0: return 3;
        case 4: return 4;
        case 5: return 5;
        case 6: return 8;
        default: return 0;
        }
    }

    // HDR tone mapping: UI enum <-> MTK enum
    inline int HdrToneUiToMtk(int ui)
    {
        switch (ui)
        {
        case 0: return 5;
        case 1: return 0;
        case 2: return 2;
        case 3: return 1;
        default: return -1;
        }
    }

    inline int HdrToneMtkToUi(int mtk)
    {
        switch (mtk)
        {
        case 5: return 0;
        case 0: return 1;
        case 2: return 2;
        case 1: return 3;
        default: return 0;
        }
    }

    // HDMI EDID matrix for (mode320, freesync)
    inline int HdmiEdidFor(bool mode320, bool freesync)
    {
        if (!mode320 && !freesync) return 1;
        if (!mode320 && freesync) return 3;
        if (mode320 && !freesync) return 6;
        return 5;
    }

    struct HdmiSyncFlags
    {
        bool mode320{};
        bool freesync{};
    };

    inline HdmiSyncFlags ParseHdmiEdidFlags(int edid, int freesyncSwitch = -1)
    {
        bool mode320 = (edid == 5 || edid == 6);
        bool knownEdid = (edid == 1 || edid == 3 || edid == 5 || edid == 6);
        bool freesync = knownEdid ? (edid == 3 || edid == 5) : (freesyncSwitch == 3);
        return { mode320, freesync };
    }

    // Complete POD monitor state (safe to cross IPC boundary via WM_COPYDATA)
    struct MonitorState
    {
        // Core / Quick
        int source{ -1 };
        int volume{ 0 };
        int volumeMax{ 100 };
        int backlight{ 0 };
        bool muted{ false };
        bool screenOff{ false };
        bool monitorHdr{ false };
        bool windowsHdr{ false };

        // Picture
        int pictureMode{ 14 };
        int pictureScenario{ -1 };
        int lightSensor{ 0 };
        int blackLevel{ 50 };
        int contrast{ 50 };
        int saturation{ 50 };
        int hue{ 50 };
        int sharpness{ 50 };
        int colorTemp{ 1 }; // Xiaomi UI enum: 0=冷 1=标准 2=暖 8=原色 3=自定义
        int redGain{ 1024 };
        int greenGain{ 1024 };
        int blueGain{ 1024 };
        int localDimming{ 0 }; // 0=关 1=低 2=中 3=高
        int hdrToneMapping{ 0 }; // UI enum 0..3
        int dynamicDefinition{ 0 };
        int blackStretch{ 0 }; // 暗场增强 Pro: 0=关闭 1=低 2=中 3=高
        int memc{ 0 }; // 0..3
        int responseTime{ 2 }; // 1=普通 2=快速 3=高速
        int gamut{ 0 }; // 0=自动 3=sRGB 6=DCI-P3 4=AdobeRGB 5=BT2020 7=BT709

        // Display Sync
        int freesync{ 0 };
        int mode320{ 0 };

        // Game Tools
        int crosshair{ 0 }; // 0..5
        int dynamicCrosshair{ 0 };
        int sniperScope{ 0 }; // 0,1,3,5,7,10
        int sniperNight{ 0 };
        int fpsCounter{ 0 }; // 0=关 1=刷新率 2=柱状图
        int fpsCounterLegacy{ 0 }; // 25款: key_free_sync_frame_enable (0=关 1=开)
        int stopwatch{ 0 };
        int gameTimer{ 0 }; // 0,60,300,1800,3600

        // Screen Light (26/32U bottom screen light)
        int lightMode{ 4 }; // 0=照明 1=氛围 2=纯色 3=循环 4=关
        int lightBrightness{ 9 }; // 0..14 (UI 1..15)
        int lightTemp{ 1 }; // 0=冷 1=标准 2=暖
        int lightColor{ 0 }; // 0..4

        // Back RGB Atmosphere Light (25款 27U back RGB light)
        int backLightMode{ 0 }; // 0=关 1=常亮 2=呼吸 3=七彩梦境 4=七彩跑马灯 5=屏幕同色
        int backLightColor{ 0 }; // 0..11

        // Audio & System
        int soundOutput{ 0 }; // 0=扬声器 8=eARC 5=耳机孔
        int osMajor{ 0 }; // HyperOS major version (e.g. 3, 4), 0=unknown
        bool fullStateLoaded{ false };

        bool IsHdrScene() const
        {
            // Custom (0) carries no SDR/HDR information. Keep it for the scene label.
            return IsHdrPictureMode(pictureScenario > 0 ? pictureScenario : pictureMode);
        }

        bool EffectiveHdr() const
        {
            return windowsHdr || monitorHdr || IsHdrScene();
        }
    };

    enum class MonitorModel : uint8_t
    {
        Auto = 0,
        RedmiGPro27U_2025 = 1,
        RedmiGPro27U_2026 = 2,
        RedmiGPro32U_2026 = 3,
    };

    struct MonitorCapabilities
    {
        bool hasUsbC{ true };
        bool hasEarc{ true };
        bool hasGameTimer{ true };
        bool hasStopwatch{ true };
        bool fpsBinaryOnly{ false };
        bool hasBackRgbLight{ false };
        bool hasDynamicDefinition{ true };
        bool hasBlackStretch{ true };
    };

    inline MonitorCapabilities CapabilitiesFor(MonitorModel model)
    {
        switch (model)
        {
        case MonitorModel::RedmiGPro27U_2025:
            // 2025 27U: no USB-C 90W, no eARC, no timer/stopwatch, binary FPS, back RGB light, no dynamic definition/black stretch
            return { false, false, false, false, true, true, false, false };
        case MonitorModel::RedmiGPro27U_2026:
        case MonitorModel::RedmiGPro32U_2026:
        case MonitorModel::Auto:
        default:
            return { true, true, true, true, false, false, true, true };
        }
    }

    inline char const* MonitorModelKey(MonitorModel model)
    {
        switch (model)
        {
        case MonitorModel::RedmiGPro27U_2025: return "27u_2025";
        case MonitorModel::RedmiGPro27U_2026: return "27u_2026";
        case MonitorModel::RedmiGPro32U_2026: return "32u_2026";
        case MonitorModel::Auto:
        default: return "auto";
        }
    }

    inline MonitorModel ParseMonitorModel(std::string_view key)
    {
        if (key == "27u_2025") return MonitorModel::RedmiGPro27U_2025;
        if (key == "27u_2026") return MonitorModel::RedmiGPro27U_2026;
        if (key == "32u_2026") return MonitorModel::RedmiGPro32U_2026;
        return MonitorModel::Auto;
    }

    inline wchar_t const* MonitorModelDisplayNameW(MonitorModel model)
    {
        switch (model)
        {
        case MonitorModel::RedmiGPro27U_2025: return L"Redmi G Pro 27U (2025)";
        case MonitorModel::RedmiGPro27U_2026: return L"Redmi G Pro 27U (2026)";
        case MonitorModel::RedmiGPro32U_2026: return L"Redmi G Pro 32U (2026)";
        case MonitorModel::Auto:
        default: return L"自动识别";
        }
    }

    inline char const* MonitorModelDisplayNameUtf8(MonitorModel model)
    {
        switch (model)
        {
        case MonitorModel::RedmiGPro27U_2025: return "Redmi G Pro 27U (2025)";
        case MonitorModel::RedmiGPro27U_2026: return "Redmi G Pro 27U (2026)";
        case MonitorModel::RedmiGPro32U_2026: return "Redmi G Pro 32U (2026)";
        case MonitorModel::Auto:
        default: return "自动识别";
        }
    }

    inline std::string ToLowerAscii(std::string_view s)
    {
        std::string out;
        out.reserve(s.size());
        for (char c : s)
            out.push_back((c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c);
        return out;
    }

    // Multi-signal monitor model detection combining host EDID (highest confidence) and Android properties.
    inline MonitorModel DetectMonitorModel(
        std::string_view reportedModelId,
        std::string_view androidProductModel,
        std::string_view androidDeviceCode,
        std::string_view androidMarketName,
        std::string_view edidProductCode,
        std::string_view edidFriendlyName)
    {
        (void)androidProductModel;
        (void)androidDeviceCode;
        auto mn = ToLowerAscii(androidMarketName);
        auto ep = ToLowerAscii(edidProductCode);
        auto ef = ToLowerAscii(edidFriendlyName);

        // 1. Exact panel EDID product codes (highest confidence — uniquely identifies panel/generation,
        //    whereas Android Build.MODEL "MiTV-MFFU1" / "beekeeper" is shared across 27U and 32U boards)
        if (ep == "xmi300a") return MonitorModel::RedmiGPro32U_2026;
        if (ep == "xmi3009") return MonitorModel::RedmiGPro27U_2026;
        if (ep == "xmi27b3") return MonitorModel::RedmiGPro27U_2025;

        // 2. Explicit model codes / names in EDID friendly name or Android marketName
        if (ef.find("p32uea") != std::string::npos || mn.find("p32uea") != std::string::npos ||
            ef.find("32u") != std::string::npos || mn.find("32u") != std::string::npos)
            return MonitorModel::RedmiGPro32U_2026;

        if (ef.find("p27uea") != std::string::npos || mn.find("p27uea") != std::string::npos)
            return MonitorModel::RedmiGPro27U_2026;

        if (ef.find("p27uda") != std::string::npos || mn.find("p27uda") != std::string::npos)
            return MonitorModel::RedmiGPro27U_2025;

        // 3. Companion-reported modelId (fallback when EDID is unavailable, e.g. monitor on another input)
        if (auto explicitId = ParseMonitorModel(reportedModelId); explicitId != MonitorModel::Auto)
            return explicitId;

        // 4. Generic 27U friendly/market name fallback
        if (ef.find("27u") != std::string::npos || mn.find("27u") != std::string::npos)
        {
            if (ef.find("2025") != std::string::npos || mn.find("2025") != std::string::npos)
                return MonitorModel::RedmiGPro27U_2025;
            return MonitorModel::RedmiGPro27U_2026;
        }

        return MonitorModel::Auto;
    }

    inline int ParseOsMajorVersion(std::string_view s)
    {
        size_t i = 0;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
        if (i + 3 > s.size()) return 0;
        auto lower = [](char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(s[i]) != 'o' || lower(s[i + 1]) != 's') return 0;
        i += 2;
        int major = 0;
        bool hasDigit = false;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9')
        {
            hasDigit = true;
            major = major * 10 + (s[i] - '0');
            if (major >= 255) return 255;
            ++i;
        }
        return hasDigit ? major : 0;
    }
}
