#include "pch.h"

#include "MicClient.h"
#include "Config.h"
#include "LanClient.h"
#include "Log.h"

#include <mmsystem.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <cwctype>
#include <mutex>
#include <thread>

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "ws2_32.lib")

namespace
{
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

    std::string ReadRestOfLine(SOCKET sock, std::string prefix, size_t maxLen = 64)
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

    // 对 16-bit PCM 执行增益放大并施加软拐点限幅，避免高增益（+24~+36 dB）时出现硬削波爆音。
    void ApplyGain16(uint8_t* buf, size_t len, float gain)
    {
        if (gain == 1.0f) return;
        constexpr float kKnee = 0.85f;
        constexpr float kHeadroom = 0.13f;
        for (size_t i = 0; i + 1 < len; i += 2)
        {
            int16_t sample = static_cast<int16_t>(static_cast<uint16_t>(buf[i]) | (static_cast<uint16_t>(buf[i + 1]) << 8));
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
                // Mark as done so the initial ring fill is not treated as full.
                m_hdrs[i].dwFlags |= WHDR_DONE;
            }
            m_next = 0;
            return true;
        }

        bool Write(uint8_t const* pcm, size_t bytes)
        {
            if (!m_handle) return false;
            WAVEHDR& hdr = m_hdrs[m_next];
            // If all ring buffers are still queued, drop this chunk to keep latency bounded.
            if ((hdr.dwFlags & WHDR_DONE) == 0) return true;

            size_t copyLen = std::min(bytes, m_bufBytes);
            std::memcpy(m_data[m_next].data(), pcm, copyLen);
            hdr.dwBufferLength = static_cast<DWORD>(copyLen);
            MMRESULT rc = waveOutWrite(m_handle, &hdr, sizeof(WAVEHDR));
            if (rc != MMSYSERR_NOERROR) return false;
            m_next = (m_next + 1) % kBuffers;
            return true;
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
        DWORD recvTimeout = 5000;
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
        std::vector<OutputDevice> out;
        UINT count = waveOutGetNumDevs();
        out.reserve(count);
        for (UINT i = 0; i < count; ++i)
        {
            WAVEOUTCAPSW caps{};
            if (waveOutGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR)
            {
                out.push_back({ i, caps.szPname });
            }
        }
        return out;
    }

    std::optional<OutputDevice> FindVirtualCable(std::wstring const& preferredName)
    {
        auto devices = ListOutputDevices();
        std::wstring needle = ToLower(preferredName.empty() ? L"CABLE Input" : preferredName);
        for (auto const& d : devices)
        {
            if (ToLower(d.name).find(needle) != std::wstring::npos)
            {
                return d;
            }
        }
        // Fallback 1: look for standalone VB-CABLE playback endpoint
        if (needle != L"cable input")
        {
            for (auto const& d : devices)
            {
                if (ToLower(d.name).find(L"cable input") != std::wstring::npos)
                {
                    return d;
                }
            }
        }
        // Fallback 2: look for VB-Audio VoiceMeeter Input if standalone VB-CABLE is not installed
        if (needle != L"voicemeeter input")
        {
            for (auto const& d : devices)
            {
                if (ToLower(d.name).find(L"voicemeeter input") != std::wstring::npos)
                {
                    return d;
                }
            }
        }
        return std::nullopt;
    }

    struct Client::Impl
    {
        StatusCallback onStatus;
        mutable std::mutex mutex;
        std::condition_variable cv;
        std::thread worker;

        bool running{ false };
        std::atomic<bool> stopRequested{ false };
        std::atomic<float> gain{ 1.0f };

        std::wstring hostPort;
        std::wstring token;
        std::wstring deviceName{ L"CABLE Input" };

        SOCKET activeSocket{ INVALID_SOCKET };
        std::wstring status{ L"已关闭" };
        bool streaming{ false };

        void SetStatus(std::wstring const& text, bool isStreaming)
        {
            StatusCallback cb;
            {
                std::lock_guard lock(mutex);
                if (status == text && streaming == isStreaming) return;
                status = text;
                streaming = isStreaming;
                cb = onStatus;
            }
            if (cb) cb(text, isStreaming);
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
            cv.wait_for(lock, std::chrono::milliseconds(ms), [this] { return stopRequested.load(); });
        }

        void StopWorker()
        {
            stopRequested.store(true);
            CloseActiveSocket();
            cv.notify_all();
            if (worker.joinable())
            {
                worker.join();
            }
            running = false;
            stopRequested.store(false);
        }

        void RunLoop(std::wstring hp, std::wstring tk, std::wstring devName)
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

            Log::Line(L"MicClient started for " + hp);
            while (!stopRequested.load())
            {
                auto cable = FindVirtualCable(devName);
                if (!cable)
                {
                    SetStatus(L"未检测到 VB-CABLE 虚拟声卡（请安装并启用 CABLE Input）", false);
                    SleepInterruptible(4000);
                    continue;
                }

                SetStatus(L"正在连接显示器麦克风...", false);
                SOCKET s = ConnectWithTimeout(host, port, 3000, stopRequested);
                if (s == INVALID_SOCKET)
                {
                    if (!stopRequested.load())
                    {
                        SetStatus(L"无法连接显示器 " + hp + L"，正在重试...", false);
                        SleepInterruptible(2500);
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

                int retryPauseMs = PumpSession(s, tokenUtf8, *cable);
                CloseActiveSocket();
                if (!stopRequested.load())
                {
                    SleepInterruptible(retryPauseMs);
                }
            }
            Log::Line(L"MicClient stopped");
        }

        int PumpSession(SOCKET s, std::string const& tokenUtf8, OutputDevice const& cable)
        {
            std::string req = "MIC_STREAM " + tokenUtf8 + "\n";
            if (!SendAll(s, req.data(), req.size()))
            {
                SetStatus(L"握手发送失败，正在重试...", false);
                return 2000;
            }

            uint8_t tag[4]{};
            if (!RecvExact(s, tag, 4))
            {
                SetStatus(L"显示器未响应麦克风握手，正在重试...", false);
                return 2500;
            }

            if (std::memcmp(tag, "GPMC", 4) != 0)
            {
                std::string errLine = ReadRestOfLine(s, std::string(reinterpret_cast<char*>(tag), 4));
                if (errLine.find("GPMIC_DISABLED") != std::string::npos)
                {
                    SetStatus(L"显示器伴侣 App 未开启「麦克风推流」开关", false);
                    return 3000;
                }
                if (errLine.find("GPMIC_UNAUTHORIZED") != std::string::npos)
                {
                    SetStatus(L"Token 校验失败，请检查配对 Token 是否一致", false);
                    return 5000;
                }
                if (errLine.find("GPMIC_RATE_LIMITED") != std::string::npos)
                {
                    SetStatus(L"鉴权失败次数过多，等待冷却后重试...", false);
                    return 5000;
                }
                if (errLine.find("GPMIC_UNAVAILABLE") != std::string::npos)
                {
                    SetStatus(L"显示器录音权限未授予或麦克风不可用", false);
                    return 4000;
                }
                SetStatus(L"显示器不支持麦克风推流（请升级伴侣 App）", false);
                return 5000;
            }

            uint8_t fmt[6]{};
            if (!RecvExact(s, fmt, 6))
            {
                SetStatus(L"音频格式头读取失败，正在重试...", false);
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
                SetStatus(L"显示器返回的音频格式不受支持", false);
                return 4000;
            }

            WaveOutPlayer player;
            if (!player.Open(cable.id, rate, channels, bits))
            {
                SetStatus(L"无法打开虚拟声卡输出：" + cable.name, false);
                return 4000;
            }

            size_t chunkBytes = static_cast<size_t>(rate / 50 * channels * (bits / 8));
            std::vector<uint8_t> pcm(chunkBytes);
            bool announced = false;

            while (!stopRequested.load())
            {
                if (!RecvExact(s, pcm.data(), chunkBytes)) break;
                if (stopRequested.load()) break;

                float g = gain.load(std::memory_order_relaxed);
                if (g != 1.0f) ApplyGain16(pcm.data(), chunkBytes, g);

                if (!player.Write(pcm.data(), chunkBytes))
                {
                    SetStatus(L"虚拟声卡写入失败，正在重连...", false);
                    return 2500;
                }
                if (!announced)
                {
                    announced = true;
                    SetStatus(L"推流中 · " + std::to_wstring(rate / 1000) + L" kHz → " + cable.name, true);
                }
            }

            if (!stopRequested.load())
            {
                SetStatus(announced ? L"连接已断开，正在重连..." : L"未收到音频数据，正在重试...", false);
            }
            return 2000;
        }
    };

    Client::Client(StatusCallback onStatus)
        : m_impl(std::make_unique<Impl>())
    {
        m_impl->onStatus = std::move(onStatus);
    }

    Client::~Client()
    {
        Stop();
    }

    void Client::Configure(
        bool enabled,
        std::wstring const& hostPort,
        std::wstring const& token,
        float gain,
        std::wstring const& deviceName)
    {
        float clampedGain = std::clamp(gain, 0.25f, 64.0f);
        m_impl->gain.store(clampedGain, std::memory_order_relaxed);

        if (!enabled)
        {
            Stop();
            return;
        }

        std::wstring effectiveDev = deviceName.empty() ? L"CABLE Input" : deviceName;
        if (m_impl->running
            && m_impl->hostPort == hostPort
            && m_impl->token == token
            && m_impl->deviceName == effectiveDev)
        {
            return;
        }

        m_impl->StopWorker();
        m_impl->hostPort = hostPort;
        m_impl->token = token;
        m_impl->deviceName = effectiveDev;
        m_impl->running = true;
        m_impl->stopRequested.store(false);
        m_impl->worker = std::thread([impl = m_impl.get(), hostPort, token, effectiveDev] {
            impl->RunLoop(hostPort, token, effectiveDev);
        });
    }

    void Client::SetGain(float gain)
    {
        m_impl->gain.store(std::clamp(gain, 0.25f, 64.0f), std::memory_order_relaxed);
    }

    void Client::Stop()
    {
        m_impl->StopWorker();
        m_impl->SetStatus(L"已关闭", false);
    }

    std::wstring Client::Status() const
    {
        std::lock_guard lock(m_impl->mutex);
        return m_impl->status;
    }

    bool Client::Streaming() const
    {
        std::lock_guard lock(m_impl->mutex);
        return m_impl->streaming;
    }
}
