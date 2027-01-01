# 显示器麦克风推流模块设计方案（基于 v1.4.0 架构）

> 状态：待实施（暂存方案）  
> 基线版本：`v1.4.0`（`4cc1aea`，已包含 `TCP 27892` 桌面控制 + WebUI HTTP 复用架构、Windows「TV 专区」页签、`WebControlTests` 单测）  
> 目标：以**零额外端口、低耦合、默认关闭、随时可关且绝不影响主功能**的方式，将显示器内置麦克风经局域网共享给 Windows / macOS 电脑。

---

## 1. 端口复用可行性分析（结论：可以直接复用 `TCP 27892`）

v1.4.0 的 `LanControlServer` 已经实现了基于**严格首行识别**（`readFirstLine`，5 秒超时）的单端口协议复用：

| 首行特征 | 路由目标 | 并发上限 | 线程模型 |
| :--- | :--- | :--- | :--- |
| HTTP 请求行（`GET / ... HTTP/1.1` 等） | `WebHttpHandler`（手机 WebUI） | `MAX_HTTP_CLIENTS = 16` | 独立连接线程 + 按需投递 `worker` |
| **`MIC_STREAM <token>`（新增）** | **`MicStreamHandler`（麦克风推流）** | **单活（最多 1 路活跃推流）** | **纯独立连接线程，绝不占用 `worker`** |
| 其他合法行（`AUTH <token>` 等） | 桌面端原始行协议 | `MAX_DESKTOP_CLIENTS = 8` | 独立连接线程 + `worker` 串行执行 |

### 为什么继续复用 `TCP 27892` 更合适

1. **连接级天然隔离**：复用的是“监听端口”，不是“TCP 连接”。电脑端控制通道与麦克风推流各自建立独立的 TCP Socket，音频流卡顿、拥塞或断网**不会对控制指令造成队头阻塞**。
2. **线程级完全隔离**：`MicStreamHandler` 直接在 `runTcpAcceptLoop()` 分配的连接线程内做 `AudioRecord.read()` → `OutputStream.write()`，**完全不经过 `BleControlService` 的 `worker` 线程**，亮度/音量/HDR/WebUI 响应零影响。
3. **零额外端口与安全能力复用**：
   - 对外依然只需 `TCP 27892` + `UDP 27893`，不增加新防火墙端口。
   - 直接复用 `LanControlServer` 的 Token 校验、IP 认证限流（`isAuthBlocked` / `recordAuthResult`，5 次失败冷却 15 秒）、连接总数上限（`MAX_TOTAL_SOCKETS` 适当 +2 给麦克风切换缓冲）。
4. **独立开关互不干扰**：
   - `LanControlServer.updateModes(lanEnabled, webEnabled, micEnabled)` 扩展为三路独立模式开关。
   - 关闭麦克风开关时，仅调用 `micHandler.disconnectActive()` 踢掉活跃推流并释放 `AudioRecord`，**不断开桌面控制和 WebUI 连接**。
   - 即使桌面 LAN 和 WebUI 都关闭、仅开启麦克风，监听服务仍可正常启动（`if (lanEnabled || webEnabled || micEnabled)`）。

---

## 2. 极简推流协议（复用 `TCP 27892`）

1. **连接与握手**：
   - 电脑端连接 `<显示器IP>:27892`（开启 `TCP_NODELAY`），立即发送首行：
     ```text
     MIC_STREAM <10位Token>\n
     ```
   - `LanControlServer.handleClient()` 读到首行后识别为 `MIC_STREAM ` 前缀，直接转交 `MicStreamHandler.handle(...)`（**绝不落入桌面控制或 HTTP 路径**）。
2. **状态与鉴权回复**：
   - 开关未开：回复 `GPMIC_DISABLED\n` 并断开。
   - IP 处于限流期：回复 `GPMIC_RATE_LIMITED\n` 并断开。
   - Token 错误：计入 `recordAuthResult(remoteIp, false)`，回复 `GPMIC_UNAUTHORIZED\n` 并断开（**不踢掉现有正常连接**）。
   - 缺少录音权限或初始化失败：回复 `GPMIC_UNAVAILABLE\n` 并断开。
   - 校验通过：计入 `recordAuthResult(remoteIp, true)`，顶掉旧麦克风连接（若有），启动 `AudioRecord`，返回 **10 字节固定音频头**：
     - `0..3`：魔数 `"GPMC"`（ASCII）
     - `4..7`：采样率 `int32`（大端序，`48000`）
     - `8`：声道数 `uint8`（`1`，单声道）
     - `9`：位深 `uint8`（`16`，Signed 16-bit LE PCM）
3. **持续推流与防卡死**：
   - 握手后连续发送 **20 ms 裸 PCM 块**（`48000 / 50 * 2 = 1920` 字节）。
   - 电视端尝试设置 `socket.setSendBufferSize(32768)`（约 16 块 20ms 音频），并挂一个轻量写超时看门狗：最近一次 `write` 完成时间超过 **5 秒** 无进展时，主动关闭 Socket 唤醒阻塞写线程并立即 `stop()` + `release()` 释放 `AudioRecord`。
   - 电脑端设置 `ReceiveTimeout = 5000ms`，断开后若开关仍开启则退避重连，关闭开关则立即断开退出。

---

## 3. 基于 v1.4.0 的各端接入点规划

### 3.1 Android 伴侣端（`android/`）

- **新增 1 个独立类**：`android/src/com/gprocontrol/ble/MicStreamHandler.java`
  - 只依赖回调接口（Token 获取、开关状态、限流器），不直接耦合 `MonitorController` 或 `WebPresetStore`。
  - 管理 `AudioRecord` 生命周期、单活连接互斥、5 秒写超时看门狗、连接状态文案（`BleControlService.micStatus`）。
- **轻量接线（极小改动）**：
  - `LanControlServer.java`：在 `handleClient()` 的 `isHttpRequestLine` 分支之后加一个 `MicStreamHandler.isMicStreamLine(firstLine)` 分支；`updateModes` 支持 `micEnabled`。
  - `BleControlService.java`：
    - `requestCheck()` 与 `checkHealth()` 将 `micEnabled` 纳入判断（`lanEnabled || webEnabled || micEnabled`）。
    - **Android 14 前台服务类型安全降级**：`targetSdkVersion=34` 下，仅当 `micEnabled && hasRecordAudioPermission(this)` 时才在 `startForeground` 尝试附加 `FOREGROUND_SERVICE_TYPE_MICROPHONE`，且必须包在 `try/catch` 中，失败时回退到原有 `CONNECTED_DEVICE / DATA_SYNC`，**确保绝不会因为麦克风权限导致主控前台服务启动失败**。
  - `MainActivity.java`：
    - 新增 `MIC_ENABLED_KEY = "mic_enabled"`（默认 `false`）。
    - 在现有「局域网 / 蓝牙 / 网页控制」按钮区域增加第 4 个开关「麦克风推流（默认关闭）」，状态栏同步显示 `micStatus`（未开启 / 监听中 / 推流中）。
  - `AndroidManifest.xml`：补充 `RECORD_AUDIO` 与 `FOREGROUND_SERVICE_MICROPHONE`，`BleControlService` 的 `foregroundServiceType` 改为 `connectedDevice|dataSync|microphone`。
  - 一键安装授权（`android/install-apk.sh`、`windows/Device.cpp`、`macos/Sources/Core/Device.swift`）：增加 `adb shell pm grant com.gprocontrol.ble android.permission.RECORD_AUDIO`（允许失败不阻断安装）。
- **单测扩展**：在 `android/tests/WebControlTests.java` 增加 3~4 条用例，验证 `MIC_STREAM` 首行路由隔离、关闭态拒绝、错误 Token 限流与不踢旧连接。

### 3.2 Windows 端（`windows/`）

- **新增 1 个独立模块**：`windows/MicClient.h`、`windows/MicClient.cpp`
  - 独立后台线程连接 `<lanIp>:27892`，发送 `MIC_STREAM <token>\n`，解析 `"GPMC"` 10 字节头后循环读取 20ms PCM。
  - 虚拟声卡输出：依赖 **VB-CABLE**，通过 `winmm.dll`（`waveOutOpen` / `waveOutWrite`）写入 `CABLE Input`（6 块 20ms 环形缓冲，满则丢包防延迟堆积），内置软件增益（`0.5x ~ 4.0x`）。
  - 未安装或禁用了 VB-CABLE 时仅更新状态文字并提示下载，不弹窗报错、不影响主程序。
- **配置与 UI 接入**：
  - `Config.h/.cpp`：新增 `micEnabled`（默认 `false`）、`micGain`（默认 `1.0f`）、`micDeviceName`（默认 `"CABLE Input"`）。
  - `SettingsWindow.cpp`：放在 v1.4.0 新增的 **「TV 专区」页签（`BuildTvTab()`）** 中作为独立卡片（总开关 + 虚拟声卡状态 + 连接状态 + 软件增益滑条），保持主面板和「连接设置 / 联动与系统」简洁。

### 3.3 macOS 端（`macos/`）

- **新增 1 个独立文件**：`macos/Sources/Core/MicClient.swift`
  - 独立连接 `<lanIp>:27892` 拉取 PCM 流。
  - 虚拟声卡输出：依赖 **BlackHole 2ch**（UID `BlackHole2ch_UID`），用 `CoreAudio` + `AVAudioEngine` / `AVAudioPlayerNode` 将单声道 16-bit PCM 转为双声道输出到 `BlackHole 2ch`，内置软件增益与驱动检测提示（`brew install blackhole-2ch`）。
- **配置与 UI 接入**：
  - `Config.swift` 新增 `micEnabled`、`micGain`。
  - `SettingsView.swift` 在「系统与机型」页签底部增加独立「显示器麦克风（实验性）」卡片（macOS 端暂未拆出单独的 TV 专区页签）。

### 3.4 WebUI（`web/`）

- **不改动 `web/`**：手机浏览器无法作为 PC 虚拟声卡，保持 `web/` 零侵入、零体积增加。

---

## 4. 实施前需实机验证的 2 个关键点

1. **非 Root 录音音量与音源选择**：
   - 小米电视/显示器声卡（如 `vocsndcard`）在部分固件上默认硬件增益（`Mic Gain Step`）为 `0`，打开录音时可能被系统重置。
   - 优先实测普通 App 下 `AudioRecord` 使用 `MIC` / `VOICE_RECOGNITION` / `VOICE_COMMUNICATION` / `UNPROCESSED` 四种音源的实际音量与底噪；若偏小，通过电脑端 `micGain` 软件增益补偿。
2. **Android 14 后台录音权限**：
   - 确认伴侣 App 退到后台（显示器切回 DP/HDMI 画面）后，`KeepAliveAccessibilityService` 激活状态下 `AudioRecord` 能否持续录到正常音频（非全 0 静音）。
