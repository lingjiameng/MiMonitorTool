#include "pch.h"

#include "MicClient.h"
#include "Config.h"
#include "LanClient.h"
#include "Log.h"

#include <mmsystem.h>
#include <mmdeviceapi.h>
#include <functiondiscoverykeys_devpkey.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <cwctype>
#include <map>
#include <mutex>
#include <thread>

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "ws2_32.lib")

namespace
{
    constexpr uint8_t kFrameHeartbeat = 0x00;
    constexpr uint8_t kFramePcm       = 0x01;
    constexpr uint8_t kFramePreempted = 0x02;
    constexpr uint8_t kCmdPause       = 0x10;
    constexpr uint8_t kCmdResume      = 0x11;

    constexpr uint32_t kDrvQueryEndpointId     = 0x811;
    constexpr uint32_t kDrvQueryEndpointIdSize = 0x812;

    bool EnsureWinsock()
    {
        static bool ok = [] {
            WSADATA wsa{};
            return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
        }();
        return ok;
    }

    std::wstring ToLower(std::wstring_view s)
    {
        std::wstring out;
        out.reserve(s.size());
        for (wchar_t ch : s) out.push_back(static_cast<wchar_t>(std::towlower(ch)));
        return out;
    }

    bool IsVirtualCableName(std::wstring_view name)
    {
        std::wstring low = ToLower(name);
        return low.find(L"cable input") != std::wstring::npos
            || low.find(L"vb-audio") != std::wstring::npos
            || low.find(L"voicemeeter") != std::wstring::npos
            || low.find(L"virtual audio") != std::wstring::npos
            || low.find(L"virtual cable") != std::wstring::npos
            || low.find(L"unitra") != std::wstring::npos;
    }

    std::wstring QueryWaveOutEndpointId(UINT devId)
    {
        DWORD_PTR sizeBytes = 0;
        if (waveOutMessage(reinterpret_cast<HWAVEOUT>(static_cast<uintptr_t>(devId)),
                kDrvQueryEndpointIdSize, reinterpret_cast<DWORD_PTR>(&sizeBytes), 0) != MMSYSERR_NOERROR
            || sizeBytes < sizeof(wchar_t) || sizeBytes > 4096)
        {
            return {};
        }
        std::wstring buf(sizeBytes / sizeof(wchar_t), L'\0');
        if (waveOutMessage(reinterpret_cast<HWAVEOUT>(static_cast<uintptr_t>(devId)),
                kDrvQueryEndpointId, reinterpret_cast<DWORD_PTR>(buf.data()), sizeBytes) != MMSYSERR_NOERROR)
        {
            return {};
        }
        while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
        return buf;
    }

    std::map<std::wstring, std::wstring> LoadMmDeviceFriendlyNames()
    {
        std::map<std::wstring, std::wstring> out;
        HRESULT hrInit = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        bool uninit = SUCCEEDED(hrInit);
        if (FAILED(hrInit) && hrInit != RPC_E_CHANGED_MODE) return out;

        IMMDeviceEnumerator* enumerator = nullptr;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                __uuidof(IMMDeviceEnumerator), reinterpret_cast<void**>(&enumerator))) && enumerator)
        {
            IMMDeviceCollection* col = nullptr;
            if (SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &col)) && col)
            {
                UINT count = 0;
                col->GetCount(&count);
                for (UINT i = 0; i < count; ++i)
                {
                    IMMDevice* dev = nullptr;
                    if (FAILED(col->Item(i, &dev)) || !dev) continue;
                    LPWSTR idStr = nullptr;
                    if (SUCCEEDED(dev->GetId(&idStr)) && idStr)
                    {
                        IPropertyStore* store = nullptr;
                        if (SUCCEEDED(dev->OpenPropertyStore(STGM_READ, &store)) && store)
                        {
                            PROPVARIANT pv;
                            PropVariantInit(&pv);
                            if (SUCCEEDED(store->GetValue(PKEY_Device_FriendlyName, &pv))
                                && pv.vt == VT_LPWSTR && pv.pwszVal)
                            {
                                out[ToLower(idStr)] = pv.pwszVal;
                            }
                            PropVariantClear(&pv);
                            store->Release();
                        }
                        CoTaskMemFree(idStr);
                    }
                    dev->Release();
                }
                col->Release();
            }
            enumerator->Release();
        }
        if (uninit) CoUninitialize();
        return out;
    }

    std::string LocalHostNameUtf8()
    {
        wchar_t name[MAX_COMPUTERNAME_LENGTH + 1]{};
        DWORD len = MAX_COMPUTERNAME_LENGTH + 1;
        std::string utf8 = GetComputerNameW(name, &len) ? Config::WideToUtf8(name) : "WindowsPC";
        std::string clean;
        clean.reserve(utf8.size());
        for (char c : utf8)
        {
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') clean.push_back('_');
            else clean.push_back(c);
        }
        return clean.empty() ? "WindowsPC" : clean;
    }

    bool ParseHostPort(std::wstring_view raw, std::string& outHost, uint16_t& outPort)
    {
        std::string utf8 = Config::WideToUtf8(raw);
        while (!utf8.empty() && (utf8.front() == ' ' || utf8.front() == '\t')) utf8.erase(utf8.begin());
        while (!utf8.empty() && (utf8.back() == ' ' || utf8.back() == '\t')) utf8.pop_back();
        if (utf8.empty()) return false;

        outPort = Lan::kDefaultPort;
        auto colon = utf8.rfind(':');
        if (colon != std::string::npos)
        {
            std::string portStr = utf8.substr(colon + 1);
            utf8 = utf8.substr(0, colon);
            try
            {
                int p = std::stoi(portStr);
                if (p < 1 || p > 65535) return false;
                outPort = static_cast<uint16_t>(p);
            }
            catch (...)
            {
                return false;
            }
        }
        if (utf8.empty()) return false;
        outHost = std::move(utf8);
        return true;
    }

    bool RecvExact(SOCKET sock, uint8_t* dst, size_t len)
    {
        size_t got = 0;
        while (got < len)
        {
            int n = recv(sock, reinterpret_cast<char*>(dst + got), static_cast<int>(len - got), 0);
            if (n <= 0) return false;
            got += static_cast<size_t>(n);
        }
        return true;
    }

    bool SendAll(SOCKET sock, char const* data, size_t len)
    {
        size_t sent = 0;
        while (sent < len)
        {
            int n = send(sock, data + sent, static_cast<int>(len - sent), 0);
            if (n <= 0) return false;
            sent += static_cast<size_t>(n);
        }
        return true;
    }

    std::string ReadRestOfLine(SOCKET sock, std::string prefix, size_t maxLen = 128)
    {
        char ch = 0;
        while (prefix.size() < maxLen)
        {
            int n = recv(sock, &ch, 1, 0);
            if (n <= 0 || ch == '\n') break;
            if (ch != '\r') prefix.push_back(ch);
        }
        return prefix;
    }

    // Apply gain with smooth tanh soft-limiter to prevent harsh clipping at +24..+36 dB.
    void ApplyGain16(uint8_t* buf, size_t len, float gain)
    {
        if (gain == 1.0f) return;
        constexpr float kKnee = 0.85f;
        constexpr float kHeadroom = 0.13f;
        for (size_t i = 0; i + 1 < len; i += 2)
        {
            int16_t sample = static_cast<int16_t>(
                static_cast<uint16_t>(buf[i]) | (static_cast<uint16_t>(buf[i + 1]) << 8));
            float norm = (static_cast<float>(sample) / 32768.0f) * gain;
            float absVal = std::fabs(norm);
            if (absVal > kKnee)
            {
                float limited = kKnee + kHeadroom * std::tanh((absVal - kKnee) / kHeadroom);
                norm = norm < 0.0f ? -limited : limited;
            }
            int32_t scaled = static_cast<int32_t>(std::lround(norm * 32767.0f));
            if (scaled > 32767) scaled = 32767;
            else if (scaled < -32768) scaled = -32768;
            buf[i] = static_cast<uint8_t>(scaled & 0xFF);
            buf[i + 1] = static_cast<uint8_t>((scaled >> 8) & 0xFF);
        }
    }

    class WaveOutPlayer
    {
    public:
        static constexpr size_t kBuffers = 6;

        WaveOutPlayer() = default;
        ~WaveOutPlayer() { Close(); }

        WaveOutPlayer(WaveOutPlayer const&) = delete;
        WaveOutPlayer& operator=(WaveOutPlayer const&) = delete;

        bool Open(UINT deviceId, int sampleRate, int channels, int bitsPerSample)
        {
            Close();
            WAVEFORMATEX wfx{};
            wfx.wFormatTag = WAVE_FORMAT_PCM;
            wfx.nChannels = static_cast<WORD>(channels);
            wfx.nSamplesPerSec = static_cast<DWORD>(sampleRate);
            wfx.wBitsPerSample = static_cast<WORD>(bitsPerSample);
            wfx.nBlockAlign = static_cast<WORD>(channels * bitsPerSample / 8);
            wfx.nAvgBytesPerSec = static_cast<DWORD>(sampleRate * wfx.nBlockAlign);

            MMRESULT rc = waveOutOpen(&m_handle, deviceId, &wfx, 0, 0, CALLBACK_NULL);
            if (rc != MMSYSERR_NOERROR)
            {
                m_handle = nullptr;
                return false;
            }

            m_bufBytes = static_cast<size_t>(sampleRate / 50 * wfx.nBlockAlign);
            for (size_t i = 0; i < kBuffers; ++i)
            {
                m_data[i].assign(m_bufBytes, 0);
                std::memset(&m_hdrs[i], 0, sizeof(WAVEHDR));
                m_hdrs[i].lpData = reinterpret_cast<LPSTR>(m_data[i].data());
                m_hdrs[i].dwBufferLength = static_cast<DWORD>(m_bufBytes);
                waveOutPrepareHeader(m_handle, &m_hdrs[i], sizeof(WAVEHDR));
                m_hdrs[i].dwFlags |= WHDR_DONE;
            }
            m_next = 0;
            return true;
        }

        bool Write(uint8_t const* pcm, size_t bytes)
        {
            if (!m_handle) return false;
            WAVEHDR& hdr = m_hdrs[m_next];
            if ((hdr.dwFlags & WHDR_DONE) == 0) return true;

            size_t copyLen = std::min(bytes, m_bufBytes);
            std::memcpy(m_data[m_next].data(), pcm, copyLen);
            hdr.dwBufferLength = static_cast<DWORD>(copyLen);
            MMRESULT rc = waveOutWrite(m_handle, &hdr, sizeof(WAVEHDR));
            if (rc != MMSYSERR_NOERROR) return false;
            m_next = (m_next + 1) % kBuffers;
            return true;
        }

        void FlushSilence()
        {
            if (!m_handle) return;
            waveOutReset(m_handle);
            for (size_t i = 0; i < kBuffers; ++i)
            {
                m_hdrs[i].dwFlags |= WHDR_DONE;
            }
            m_next = 0;
        }

        void Close()
        {
            if (!m_handle) return;
            waveOutReset(m_handle);
            for (size_t i = 0; i < kBuffers; ++i)
            {
                waveOutUnprepareHeader(m_handle, &m_hdrs[i], sizeof(WAVEHDR));
                m_data[i].clear();
            }
            waveOutClose(m_handle);
            m_handle = nullptr;
        }

    private:
        HWAVEOUT m_handle{ nullptr };
        WAVEHDR m_hdrs[kBuffers]{};
        std::vector<uint8_t> m_data[kBuffers];
        size_t m_bufBytes{ 0 };
        size_t m_next{ 0 };
    };

    SOCKET ConnectWithTimeout(std::string const& host, uint16_t port, int timeoutMs, std::atomic<bool> const& stopFlag)
    {
        if (!EnsureWinsock()) return INVALID_SOCKET;

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(port);
        if (inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1)
        {
            return INVALID_SOCKET;
        }

        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) return INVALID_SOCKET;

        u_long nonBlocking = 1;
        ioctlsocket(s, FIONBIO, &nonBlocking);

        int rc = connect(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
        if (rc == SOCKET_ERROR)
        {
            int err = WSAGetLastError();
            if (err != WSAEWOULDBLOCK && err != WSAEINPROGRESS)
            {
                closesocket(s);
                return INVALID_SOCKET;
            }

            int elapsed = 0;
            bool connected = false;
            while (elapsed < timeoutMs && !stopFlag.load())
            {
                fd_set writeSet{};
                FD_ZERO(&writeSet);
                FD_SET(s, &writeSet);
                timeval tv{};
                tv.tv_sec = 0;
                tv.tv_usec = 200 * 1000;
                int sel = select(0, nullptr, &writeSet, nullptr, &tv);
                if (sel > 0 && FD_ISSET(s, &writeSet))
                {
                    int soErr = 0;
                    int soLen = sizeof(soErr);
                    getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&soErr), &soLen);
                    connected = (soErr == 0);
                    break;
                }
                if (sel < 0) break;
                elapsed += 200;
            }
            if (!connected)
            {
                closesocket(s);
                return INVALID_SOCKET;
            }
        }

        u_long blocking = 0;
        ioctlsocket(s, FIONBIO, &blocking);
        BOOL noDelay = TRUE;
        setsockopt(s, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<char const*>(&noDelay), sizeof(noDelay));
        DWORD recvTimeout = 6000;
        setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<char const*>(&recvTimeout), sizeof(recvTimeout));
        DWORD sendTimeout = 3000;
        setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<char const*>(&sendTimeout), sizeof(sendTimeout));
        return s;
    }
}

namespace Mic
{
    std::vector<OutputDevice> ListOutputDevices()
    {
        auto friendlyMap = LoadMmDeviceFriendlyNames();
        std::vector<OutputDevice> out;
        UINT count = waveOutGetNumDevs();
        out.reserve(count);
        for (UINT i = 0; i < count; ++i)
        {
            WAVEOUTCAPSW caps{};
            if (waveOutGetDevCapsW(i, &caps, sizeof(caps)) != MMSYSERR_NOERROR) continue;
            std::wstring name = caps.szPname;
            auto endpointId = QueryWaveOutEndpointId(i);
            if (!endpointId.empty())
            {
                auto it = friendlyMap.find(ToLower(endpointId));
                if (it != friendlyMap.end() && !it->second.empty())
                {
                    name = it->second;
                }
            }
            out.push_back({ i, name, IsVirtualCableName(name) });
        }
        std::stable_sort(out.begin(), out.end(), [](OutputDevice const& a, OutputDevice const& b) {
            return a.isVirtual && !b.isVirtual;
        });
        return out;
    }

    std::optional<OutputDevice> FindVirtualCable(std::wstring const& preferredName)
    {
        auto devices = ListOutputDevices();
        std::wstring needle = ToLower(preferredName.empty() ? L"CABLE Input" : preferredName);
        for (auto const& d : devices)
        {
            if (ToLower(d.name).find(needle) != std::wstring::npos) return d;
        }
        if (needle != L"cable input")
        {
            for (auto const& d : devices)
            {
                if (ToLower(d.name).find(L"cable input") != std::wstring::npos) return d;
            }
        }
        if (needle != L"voicemeeter input")
        {
            for (auto const& d : devices)
            {
                if (ToLower(d.name).find(L"voicemeeter input") != std::wstring::npos) return d;
            }
        }
        for (auto const& d : devices)
        {
            if (d.isVirtual) return d;
        }
        return std::nullopt;
    }

    struct Client::Impl
    {
        StatusCallback onStatus;
        CalibrationCallback onCalibration;
        mutable std::mutex mutex;
        std::mutex sendMutex;
        std::condition_variable cv;
        std::thread worker;

        bool running{ false };
        std::atomic<bool> stopRequested{ false };
        std::atomic<float> gain{ 1.0f };
        std::atomic<bool> muted{ false };
        std::atomic<bool> forceNext{ false };
        std::atomic<bool> retryNow{ false };
        std::atomic<bool> pauseReconnect{ false };

        // 3-second local gain calibration state (raw PCM before gain)
        std::atomic<bool> calibrating{ false };
        std::chrono::steady_clock::time_point calibEnd{};
        double calibSumSq{ 0.0 };
        double calibPeak{ 0.0 };
        uint64_t calibSamples{ 0 };

        std::wstring hostPort;
        std::wstring token;
        std::wstring clientId;
        std::wstring deviceName{ L"CABLE Input" };

        SOCKET activeSocket{ INVALID_SOCKET };
        StatusInfo status{};

        void SetStatus(std::wstring const& text, bool isStreaming, bool isBusy = false, bool isRetryPaused = false)
        {
            StatusCallback cb;
            StatusInfo next{ text, isStreaming, isBusy, isRetryPaused };
            {
                std::lock_guard lock(mutex);
                if (status.text == next.text
                    && status.streaming == next.streaming
                    && status.busy == next.busy
                    && status.retryPaused == next.retryPaused)
                    return;
                status = next;
                cb = onStatus;
            }
            if (cb) cb(next);
        }

        void SendControlFrame(uint8_t cmd)
        {
            SOCKET s = INVALID_SOCKET;
            {
                std::lock_guard lock(mutex);
                s = activeSocket;
            }
            if (s == INVALID_SOCKET) return;
            uint8_t frame[4]{ cmd, 0, 0, 0 };
            std::lock_guard slock(sendMutex);
            SendAll(s, reinterpret_cast<char const*>(frame), sizeof(frame));
        }

        void CloseActiveSocket()
        {
            SOCKET s = INVALID_SOCKET;
            {
                std::lock_guard lock(mutex);
                s = activeSocket;
                activeSocket = INVALID_SOCKET;
            }
            if (s != INVALID_SOCKET)
            {
                shutdown(s, SD_BOTH);
                closesocket(s);
            }
        }

        void SleepInterruptible(int ms)
        {
            std::unique_lock lock(mutex);
            cv.wait_for(lock, std::chrono::milliseconds(ms), [this] {
                return stopRequested.load() || forceNext.load() || retryNow.load();
            });
        }

        void WaitWhilePausedReconnect()
        {
            std::unique_lock lock(mutex);
            cv.wait(lock, [this] {
                return stopRequested.load() || !pauseReconnect.load() || forceNext.load() || retryNow.load();
            });
        }

        void StopWorker()
        {
            stopRequested.store(true);
            pauseReconnect.store(false);
            retryNow.store(false);
            calibrating.store(false);
            CloseActiveSocket();
            cv.notify_all();
            if (worker.joinable()) worker.join();
            running = false;
            stopRequested.store(false);
        }

        void RunLoop(std::wstring hp, std::wstring tk, std::wstring cid, std::wstring devName)
        {
            std::string host;
            uint16_t port = Lan::kDefaultPort;
            if (!ParseHostPort(hp, host, port))
            {
                SetStatus(L"未配置有效的显示器局域网地址", false);
                return;
            }
            std::string tokenUtf8 = Config::WideToUtf8(tk);
            if (tokenUtf8.empty())
            {
                SetStatus(L"未配置配对 Token", false);
                return;
            }
            std::string clientIdUtf8 = Config::WideToUtf8(cid);
            if (clientIdUtf8.empty()) clientIdUtf8 = "winpc";
            std::string hostNameUtf8 = LocalHostNameUtf8();

            Log::Line(L"MicClient started for " + hp);
            // Fixed 3-second retry interval for up to 3 minutes (60 attempts) before pausing.
            constexpr int kRetryIntervalMs = 3000;
            constexpr int kMaxAutoRetries = 60;
            bool showConnecting = true;
            int failCount = 0;

            auto backoffOrPause = [&](std::wstring const& baseReason) {
                if (stopRequested.load() || pauseReconnect.load() || forceNext.load() || retryNow.load()) return;
                if (failCount < kMaxAutoRetries)
                {
                    ++failCount;
                    if (!baseReason.empty())
                    {
                        SetStatus(baseReason + L"（自动重试 " + std::to_wstring(failCount)
                            + L"/" + std::to_wstring(kMaxAutoRetries) + L"）", false, false, false);
                    }
                    SleepInterruptible(kRetryIntervalMs);
                }
                else
                {
                    std::wstring reason = baseReason;
                    if (reason.empty())
                    {
                        std::lock_guard lock(mutex);
                        reason = status.text;
                    }
                    pauseReconnect.store(true);
                    SetStatus(reason + L"（已暂停自动重试）", false, false, true);
                }
            };

            while (!stopRequested.load())
            {
                if (pauseReconnect.load() && !forceNext.load() && !retryNow.load())
                {
                    WaitWhilePausedReconnect();
                    if (stopRequested.load()) break;
                }

                if (retryNow.exchange(false) || forceNext.load())
                {
                    failCount = 0;
                    showConnecting = true;
                    pauseReconnect.store(false);
                }

                auto cable = FindVirtualCable(devName);
                if (!cable)
                {
                    showConnecting = true;
                    backoffOrPause(L"未检测到虚拟声卡（请安装任意虚拟声卡驱动，如 VB-CABLE）");
                    continue;
                }

                if (showConnecting)
                {
                    SetStatus(L"正在连接显示器麦克风...", false);
                    showConnecting = false;
                }
                SOCKET s = ConnectWithTimeout(host, port, 3000, stopRequested);
                if (s == INVALID_SOCKET)
                {
                    if (!stopRequested.load())
                    {
                        backoffOrPause(L"无法连接显示器 " + hp);
                    }
                    continue;
                }

                {
                    std::lock_guard lock(mutex);
                    if (stopRequested.load())
                    {
                        closesocket(s);
                        break;
                    }
                    activeSocket = s;
                }

                bool doForce = forceNext.exchange(false);
                pauseReconnect.store(false);
                bool hadSession = false;
                std::wstring retryReason;
                int retryPauseMs = PumpSession(s, tokenUtf8, clientIdUtf8, hostNameUtf8, doForce, *cable, hadSession, retryReason);
                if (hadSession)
                {
                    failCount = 0;
                    showConnecting = true;
                }
                CloseActiveSocket();
                if (!stopRequested.load() && retryPauseMs > 0 && !pauseReconnect.load())
                {
                    backoffOrPause(retryReason);
                }
            }
            Log::Line(L"MicClient stopped");
        }

        int PumpSession(
            SOCKET s,
            std::string const& tokenUtf8,
            std::string const& clientIdUtf8,
            std::string const& hostNameUtf8,
            bool force,
            OutputDevice const& cable,
            bool& hadSession,
            std::wstring& retryReason)
        {
            std::string req = "MIC_STREAM " + tokenUtf8 + " " + clientIdUtf8 + " " + hostNameUtf8;
            if (force) req += " FORCE";
            req += "\n";
            {
                std::lock_guard slock(sendMutex);
                if (!SendAll(s, req.data(), req.size()))
                {
                    retryReason = L"握手发送失败";
                    return 2000;
                }
            }

            uint8_t tag[4]{};
            if (!RecvExact(s, tag, 4))
            {
                retryReason = L"显示器未响应麦克风握手";
                return 2500;
            }

            if (std::memcmp(tag, "GPMC", 4) != 0)
            {
                std::string errLine = ReadRestOfLine(s, std::string(reinterpret_cast<char*>(tag), 4));
                if (errLine.find("GPMIC_DISABLED") != std::string::npos)
                {
                    retryReason = L"显示器伴侣 App 未开启「麦克风推流」开关";
                    return 3000;
                }
                if (errLine.find("GPMIC_UNAUTHORIZED") != std::string::npos)
                {
                    pauseReconnect.store(true);
                    SetStatus(L"Token 校验失败，请检查配对 Token 是否一致", false, false, true);
                    return 0;
                }
                if (errLine.find("GPMIC_RATE_LIMITED") != std::string::npos)
                {
                    pauseReconnect.store(true);
                    SetStatus(L"鉴权失败次数过多，请稍后手动重试", false, false, true);
                    return 0;
                }
                if (errLine.find("GPMIC_UNAVAILABLE") != std::string::npos)
                {
                    retryReason = L"显示器录音权限未授予或麦克风不可用";
                    return 4000;
                }
                if (errLine.rfind("GPMIC_BUSY", 0) == 0)
                {
                    std::string owner = errLine.size() > 11 ? errLine.substr(11) : "";
                    std::wstring ownerW = owner.empty() ? L"其他设备" : Config::Utf8ToWide(owner);
                    pauseReconnect.store(true);
                    SetStatus(L"麦克风正被「" + ownerW + L"」占用", false, true, false);
                    return 0;
                }
                pauseReconnect.store(true);
                SetStatus(L"显示器不支持新版麦克风协议（请升级伴侣 App）", false, false, true);
                return 0;
            }

            uint8_t fmt[6]{};
            if (!RecvExact(s, fmt, 6))
            {
                retryReason = L"音频格式头读取失败";
                return 2000;
            }

            int rate = (static_cast<int>(fmt[0]) << 24)
                     | (static_cast<int>(fmt[1]) << 16)
                     | (static_cast<int>(fmt[2]) << 8)
                     | static_cast<int>(fmt[3]);
            int channels = fmt[4];
            int bits = fmt[5];
            if (rate < 8000 || rate > 384000 || channels < 1 || channels > 8 || bits != 16)
            {
                retryReason = L"显示器返回的音频格式不受支持";
                return 4000;
            }

            WaveOutPlayer player;
            if (!player.Open(cable.id, rate, channels, bits))
            {
                retryReason = L"无法打开虚拟声卡输出：" + cable.name;
                return 4000;
            }
            hadSession = true;

            // If user persisted muted state, immediately tell TV to release AudioRecord.
            bool lastSentMuted = muted.load();
            if (lastSentMuted)
            {
                SendControlFrame(kCmdPause);
                SetStatus(L"已静音（电视端已停录）", false);
            }

            std::vector<uint8_t> pcm;
            bool announced = false;
            bool wasMuted = lastSentMuted;

            while (!stopRequested.load())
            {
                bool curMuted = muted.load();
                if (curMuted != wasMuted)
                {
                    wasMuted = curMuted;
                    if (curMuted)
                    {
                        player.FlushSilence();
                        SetStatus(L"已静音（电视端已停录）", false);
                    }
                }

                uint8_t fHdr[4]{};
                if (!RecvExact(s, fHdr, 4)) break;
                if (stopRequested.load()) break;

                uint8_t fType = fHdr[0];
                uint32_t fLen = (static_cast<uint32_t>(fHdr[1]) << 16)
                              | (static_cast<uint32_t>(fHdr[2]) << 8)
                              | static_cast<uint32_t>(fHdr[3]);
                if (fLen > 65536) break;

                if (fLen > 0)
                {
                    pcm.resize(fLen);
                    if (!RecvExact(s, pcm.data(), fLen)) break;
                    if (stopRequested.load()) break;
                }

                if (fType == kFramePreempted)
                {
                    pauseReconnect.store(true);
                    SetStatus(L"麦克风已被其他设备接管", false, true);
                    return 0;
                }
                if (fType == kFrameHeartbeat)
                {
                    if (muted.load())
                    {
                        SetStatus(L"已静音（电视端已停录）", false);
                    }
                    continue;
                }
                if (fType != kFramePcm || fLen == 0) continue;

                // 3-second gain calibration on raw pre-gain PCM
                if (calibrating.load())
                {
                    for (size_t i = 0; i + 1 < fLen; i += 2)
                    {
                        int16_t sample = static_cast<int16_t>(
                            static_cast<uint16_t>(pcm[i]) | (static_cast<uint16_t>(pcm[i + 1]) << 8));
                        double norm = std::fabs(static_cast<double>(sample) / 32768.0);
                        calibSumSq += norm * norm;
                        if (norm > calibPeak) calibPeak = norm;
                        calibSamples++;
                    }
                    if (std::chrono::steady_clock::now() >= calibEnd)
                    {
                        calibrating.store(false);
                        CalibrationResult res{};
                        double peakDb = calibPeak > 1e-6 ? 20.0 * std::log10(calibPeak) : -120.0;
                        double rms = calibSamples > 0 ? std::sqrt(calibSumSq / static_cast<double>(calibSamples)) : 0.0;
                        double rmsDb = rms > 1e-6 ? 20.0 * std::log10(rms) : -120.0;
                        if (peakDb < -45.0 || rmsDb < -60.0)
                        {
                            res.ok = false;
                            res.message = L"未检测到有效人声，请检查显示器麦克风或录音权限";
                        }
                        else
                        {
                            int recDb = std::clamp(static_cast<int>(std::lround(-16.0 - rmsDb)), 0, 48);
                            res.ok = true;
                            res.recommendedDb = recDb;
                            res.message = L"校准完成：已自动设为 +" + std::to_wstring(recDb) + L" dB";
                        }
                        if (onCalibration) onCalibration(res);
                    }
                }

                if (muted.load())
                {
                    // Drop residual in-flight PCM frames immediately while muted.
                    continue;
                }

                float g = gain.load(std::memory_order_relaxed);
                if (g != 1.0f) ApplyGain16(pcm.data(), fLen, g);

                if (!player.Write(pcm.data(), fLen))
                {
                    retryReason = L"虚拟声卡写入失败";
                    return 2500;
                }
                if (!announced || wasMuted)
                {
                    announced = true;
                    SetStatus(L"推流中 · " + std::to_wstring(rate / 1000) + L" kHz → " + cable.name, true);
                }
            }

            if (!stopRequested.load() && !pauseReconnect.load())
            {
                retryReason = announced ? L"连接已断开" : L"未收到音频数据";
            }
            return 2000;
        }
    };

    Client::Client(StatusCallback onStatus, CalibrationCallback onCalibration)
        : m_impl(std::make_unique<Impl>())
    {
        m_impl->onStatus = std::move(onStatus);
        m_impl->onCalibration = std::move(onCalibration);
    }

    Client::~Client()
    {
        Stop();
    }

    void Client::Configure(
        bool enabled,
        std::wstring const& hostPort,
        std::wstring const& token,
        std::wstring const& clientId,
        float gain,
        bool muted,
        std::wstring const& deviceName)
    {
        m_impl->gain.store(std::clamp(gain, 1.0f, 252.0f), std::memory_order_relaxed);
        bool prevMuted = m_impl->muted.exchange(muted);

        if (!enabled)
        {
            Stop();
            return;
        }

        std::wstring effectiveDev = deviceName.empty() ? L"CABLE Input" : deviceName;
        if (m_impl->running
            && m_impl->hostPort == hostPort
            && m_impl->token == token
            && m_impl->clientId == clientId
            && m_impl->deviceName == effectiveDev)
        {
            if (prevMuted != muted)
            {
                m_impl->SendControlFrame(muted ? kCmdPause : kCmdResume);
            }
            return;
        }

        m_impl->StopWorker();
        m_impl->hostPort = hostPort;
        m_impl->token = token;
        m_impl->clientId = clientId;
        m_impl->deviceName = effectiveDev;
        m_impl->running = true;
        m_impl->stopRequested.store(false);
        m_impl->pauseReconnect.store(false);
        m_impl->worker = std::thread([impl = m_impl.get(), hostPort, token, clientId, effectiveDev] {
            impl->RunLoop(hostPort, token, clientId, effectiveDev);
        });
    }

    void Client::SetGain(float gain)
    {
        m_impl->gain.store(std::clamp(gain, 1.0f, 252.0f), std::memory_order_relaxed);
    }

    void Client::SetMuted(bool muted)
    {
        bool prev = m_impl->muted.exchange(muted);
        if (prev != muted && m_impl->running)
        {
            m_impl->SendControlFrame(muted ? kCmdPause : kCmdResume);
            if (muted)
            {
                m_impl->SetStatus(L"已静音（电视端已停录）", false);
            }
        }
    }

    void Client::ForceTakeover()
    {
        if (!m_impl->running) return;
        m_impl->forceNext.store(true);
        m_impl->pauseReconnect.store(false);
        m_impl->CloseActiveSocket();
        m_impl->cv.notify_all();
    }

    void Client::Retry()
    {
        if (!m_impl->running) return;
        m_impl->retryNow.store(true);
        m_impl->pauseReconnect.store(false);
        m_impl->CloseActiveSocket();
        m_impl->cv.notify_all();
    }

    void Client::StartCalibration()
    {
        if (!m_impl->running) return;
        if (m_impl->muted.exchange(false))
        {
            m_impl->SendControlFrame(kCmdResume);
        }
        m_impl->calibSumSq = 0.0;
        m_impl->calibPeak = 0.0;
        m_impl->calibSamples = 0;
        m_impl->calibEnd = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        m_impl->calibrating.store(true);
    }

    void Client::Stop()
    {
        m_impl->StopWorker();
        m_impl->SetStatus(L"已关闭", false, false);
    }

    StatusInfo Client::Status() const
    {
        std::lock_guard lock(m_impl->mutex);
        return m_impl->status;
    }
}
