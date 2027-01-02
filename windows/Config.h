#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Config
{
    enum class ConnectionMode { Lan, Bluetooth, Adb };

    ConnectionMode Mode();
    bool HasSavedMode();
    bool SetMode(ConnectionMode mode);

    std::wstring BleToken();
    bool SetBleToken(std::wstring const& token);

    std::optional<std::wstring> LanAddress();
    bool SetLanAddress(std::optional<std::wstring> const& address);
    std::optional<std::wstring> NormalizeLan(std::wstring const& raw);

    struct BlePeer { uint64_t address; int type; };
    std::optional<BlePeer> RememberedBlePeer();
    void RememberBlePeer(BlePeer peer);

    std::optional<std::wstring> DeviceAddress();
    bool SetDeviceAddress(std::optional<std::wstring> const& address);

    std::optional<bool> CaptureVolumeKeys();
    bool SetCaptureVolumeKeys(bool enabled);
    int VolumeKeyCaptureMode(); // 0=Off, 1=Direct (Alt->System), 2=AltForMonitor (Direct->System)
    bool SetVolumeKeyCaptureMode(int mode);

    bool SyncSystemBrightness();
    bool SetSyncSystemBrightness(bool enabled);

    bool HdrAutoFollowPreset();
    bool SetHdrAutoFollowPreset(bool enabled);

    std::wstring HdrTargetDisplayId();
    bool SetHdrTargetDisplayId(std::wstring const& deviceId);

    std::string MonitorModelOverride();
    bool SetMonitorModelOverride(std::string const& modelKey);

    bool AutoCheckUpdates();
    bool SetAutoCheckUpdates(bool enabled);

    std::string IgnoredUpdateVersion();
    bool SetIgnoredUpdateVersion(std::string const& version);

    // Optional independent TV microphone streaming (default OFF)
    bool MicStreamEnabled();
    bool SetMicStreamEnabled(bool enabled);
    bool MicStreamMuted();
    bool SetMicStreamMuted(bool muted);
    int MicStreamGainPercent(); // 100..25119 (0 dB .. +48 dB), default 1600 (+24 dB)
    bool SetMicStreamGainPercent(int percent);
    std::wstring MicStreamDevice();
    bool SetMicStreamDevice(std::wstring const& deviceName);
    bool MicStreamPinQuick();
    bool SetMicStreamPinQuick(bool pinned);
    uint32_t MicStreamHotkeyMod();
    bool SetMicStreamHotkeyMod(uint32_t mod);
    uint32_t MicStreamHotkeyVk();
    bool SetMicStreamHotkeyVk(uint32_t vk);
    std::wstring MicStreamClientId();

    // Paths under %LOCALAPPDATA%\GProControl
    std::wstring AppDataDirectory();
    std::string PresetsFilePathUtf8();

    // UTF-8 <-> UTF-16 helpers
    std::string WideToUtf8(std::wstring_view wide);
    std::wstring Utf8ToWide(std::string_view utf8);

    // IPv4[:port] validation & normalization (default port 5555)
    std::optional<std::wstring> Normalize(std::wstring const& raw);
}
