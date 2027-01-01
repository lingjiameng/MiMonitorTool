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
    };

    // Enumerate active Windows winmm waveOut playback devices.
    std::vector<OutputDevice> ListOutputDevices();

    // Find the VB-CABLE (or user-preferred) virtual audio playback endpoint by substring match.
    std::optional<OutputDevice> FindVirtualCable(std::wstring const& preferredName = L"CABLE Input");

    // Independent background client that pulls 48kHz/16-bit PCM over TCP 27892 (MIC_STREAM)
    // and routes it to a virtual audio cable playback endpoint (e.g. VB-CABLE Input).
    // Completely decoupled from LanClient/BleClient/AppState control paths.
    class Client
    {
    public:
        using StatusCallback = std::function<void(std::wstring const& status, bool streaming)>;

        explicit Client(StatusCallback onStatus = {});
        ~Client();

        Client(Client const&) = delete;
        Client& operator=(Client const&) = delete;

        void Configure(
            bool enabled,
            std::wstring const& hostPort,
            std::wstring const& token,
            float gain,
            std::wstring const& deviceName = L"CABLE Input");

        void SetGain(float gain);
        void Stop();

        std::wstring Status() const;
        bool Streaming() const;

    private:
        struct Impl;
        std::unique_ptr<Impl> m_impl;
    };
}
