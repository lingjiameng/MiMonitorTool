#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Mic
{
    struct OutputDevice
    {
        uint32_t id{ 0 };
        std::wstring name;
        bool isVirtual{ false };
    };

    struct StatusInfo
    {
        std::wstring text{ L"已关闭" };
        bool streaming{ false };
        bool busy{ false };
        bool retryPaused{ false };
    };

    struct CalibrationResult
    {
        bool ok{ false };
        int recommendedDb{ 24 };
        std::wstring message;
    };

    // Enumerate active Windows playback devices with full MMDevice friendly names (avoiding 31-char winmm truncation).
    // Virtual loopback cables are sorted first and flagged with isVirtual = true.
    std::vector<OutputDevice> ListOutputDevices();

    // Find the VB-CABLE (or user-preferred) virtual audio playback endpoint.
    std::optional<OutputDevice> FindVirtualCable(std::wstring const& preferredName = L"CABLE Input");

    // Independent background client that pulls 48kHz/16-bit framed PCM over TCP 27892 (MIC_STREAM)
    // and routes it to a virtual audio cable playback endpoint (e.g. VB-CABLE Input).
    class Client
    {
    public:
        using StatusCallback = std::function<void(StatusInfo const&)>;
        using CalibrationCallback = std::function<void(CalibrationResult const&)>;

        explicit Client(StatusCallback onStatus = {}, CalibrationCallback onCalibration = {});
        ~Client();

        Client(Client const&) = delete;
        Client& operator=(Client const&) = delete;

        void Configure(
            bool enabled,
            std::wstring const& hostPort,
            std::wstring const& token,
            std::wstring const& clientId,
            float gain,
            bool muted,
            std::wstring const& deviceName = L"CABLE Input");

        void SetGain(float gain);
        void SetMuted(bool muted);
        void ForceTakeover();
        void Retry();
        void StartCalibration();
        void Stop();

        StatusInfo Status() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
