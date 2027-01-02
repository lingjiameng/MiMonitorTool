# 显示器麦克风推流设计说明

> 状态：Android 伴侣端 + Windows 端 + macOS 端已全部落地至 `main`  
> 定位：按「物理 USB 麦克风」心智模型设计的低耦合独立模块。复用现有 `TCP 27892` 端口与安全 Token，默认完全关闭，开启后兼顾**绝对隐私、硬件断联感、快速开关麦、防多端互踢、低后台打扰**，零侵入主控链路与 WebUI。

---

## 1. 三层开关与状态模型

| 层级 | 位置 | 物理类比 | 行为 | 持久化 |
| :--- | :--- | :--- | :--- | :--- |
| **L1：电视端总开关（隐私硬闸）** | **仅限**显示器伴侣 App 内手动点击 | 麦克风机身物理总电源 | 默认关闭。关闭时不申请/不使用 `RECORD_AUDIO`、不触碰 `AudioRecord`、拒绝一切接入；**无任何远程/广播开启通道** | 持久化（默认关） |
| **L2：电脑端启用开关** | 电脑「设置 → TV 专区」（**唯一 Toggle**） | 插拔 USB 麦克风 | 默认关闭。关闭时彻底断开 TCP、销毁后台线程与虚拟声卡输出句柄，电视端立即释放 `AudioRecord`（真正硬件断联，零后台占用） | 持久化（默认关） |
| **L3：静音 / 开麦（Mute）** | 状态栏按钮 + 托盘/菜单栏快捷入口 + 可选固定快捷页 + 可选全局快捷键 + HUD | 硬件麦静音键 | 仅 L2 开启时生效。按下静音：电脑端 **< 20ms 立即清空/置零输出**，同时发 `PAUSE` 让电视端立刻 `stop() + release()` 释放麦克风（保留 TCP 长连接）；取消静音发 `RESUME` 热唤醒 | 持久化记忆上次状态（重启保持） |

---

## 2. 复用 `TCP 27892` 极简分帧协议

复用 `LanControlServer` 首行路由，独立连接线程运行，**绝不进入 `BleControlService.worker`**：

1. **握手与单设备租约（防多端互踢）**
   - 首行：`MIC_STREAM <token> <clientId> <hostName> [FORCE]\n`
   - 仅允许私有局域网 / 回环 IP（`isPrivateOrLoopback`），拒绝一切公网 IP。
   - 校验顺序：L1 总开关 → IP 失败限流 → Token 常量时间比对 → 单设备租约。
   - 已有其他 `clientId` 占用时：
     - 无 `FORCE`：回复 `GPMIC_BUSY <已连接设备名>\n` 并关闭（不踢人）；新客户端暂停自动重连并展示「接管麦克风」按钮。
     - 带 `FORCE`：向旧客户端发送 `0x02`（`PREEMPTED`）帧后断开；被接管端立即停止自动重连，杜绝乒乓互踢。
   - 握手成功返回 10 字节头：`"GPMC"` (4B) + `sampleRate` (4B BE int) + `channels` (1B) + `bits` (1B)。
2. **4 字节双工分帧**：`[type:1B][length:3B BE][payload]`
   - 电视 → 电脑：`0x01` PCM、`0x00` 心跳（静音待机每 2 秒 1 帧）、`0x02` 被接管通知。
   - 电脑 → 电视：`0x10` 静音（`PAUSE`，释放 `AudioRecord`）、`0x11` 开麦（`RESUME`）、`0x00` 心跳。
   - 电视端限制发送缓冲 ~32 KB + 5 秒写阻塞看门狗；电脑端读超时 6 秒。

---

## 3. 音频处理与重连收敛机制

1. **软件增益与软限幅防爆音**
   - 增益范围：`0 ~ +48 dB`（线性倍率 `1x ~ 252x`），支持 **3 秒本地原始 PCM 测音校准** 自动推荐增益。
   - 内置 `tanh` 软限幅（`kKnee = 0.85f`、`kHeadroom = 0.13f`）：线性段保持透明音质，超过阈值后平滑压缩并将绝对峰值限制在 `±0.98 FS` 以内，避免爆音与数字削波。
2. **指数退避与 3 分钟自动重试上限**
   - **可自愈状态**（显示器离线、TV 端未开开关、缺少录音权限、虚拟声卡未就绪）：按 `3s → 5s → 10s → 15s → 20s → 30s × 3 → 37s`（合计 **180 秒 / 3 分钟**）递增间隔静默重试；重试期间保持当前诊断提示不闪烁。达到上限后线程进入休眠（0 CPU、0 网络包），提示「已暂停自动重试」。
   - **配置/协议错误与多端占用**（Token 校验失败、鉴权限流、伴侣协议过旧、`GPMIC_BUSY` / `PREEMPTED`）：立即暂停自动重试，避免无意义轮询或撞限流。
   - **手动恢复**：复用状态栏右侧同一操作按钮位（被占用时显示「接管麦克风」，暂停重试时显示「重试」，平时隐藏）；点击「重试」后清零计数，开启新一轮最长 3 分钟的自动重连。一旦成功连上过，失败计数自动归零。

---

## 4. 界面与状态反馈

- **Windows 托盘 / macOS 菜单栏图标**：
  - 关闭麦克风（L2 关）：保持原显示器图标（无角标，初次未配置同样显示正常显示器图标）。
  - 开启麦克风（L2 开）：在显示器图标右下角叠加带透明镂空描边的**绿点**（收音中）或**红点**（已静音），Windows 同步悬停提示与右键快捷 `麦克风：静音 / 开麦`。
- **桌面端设置与快捷页（Windows & macOS 一致）**：
  - TV 专区单开关可折叠卡片（默认收起），含输出设备选择（完整设备名、虚拟声卡置顶）、`0 ~ +48 dB` 增益滑块与软限幅提示、3 秒校准、可选固定快捷页、可选自定义全局快捷键，以及虚拟声卡安装引导（Windows：VB-CABLE；macOS：BlackHole 2ch）。
  - 主面板快捷页默认隐藏，仅开启且勾选「固定到快捷页」时显示 L3 静音控制行。
- **Android TV 伴侣页**：
  - 使用 `Theme.DeviceDefault.NoActionBar` 移除多余系统标题栏；右侧采用均衡 5 行遥控器布局（4 行两列网格 + 底部全宽自检），左侧 6 行运行状态，适配 16:9 电视屏不溢出。

---

## 5. 模块清单

- **Android 伴侣端**：
  - `android/src/com/gprocontrol/ble/MicStreamHandler.java`（纯 JDK 协议、私网校验、租约、4 字节分帧、`PAUSE/RESUME`）
  - `android/src/com/gprocontrol/ble/LanControlServer.java`（`TCP 27892` 三路复用）
  - `android/src/com/gprocontrol/ble/BleControlService.java`（锁定 `TYPE_BUILTIN_MIC` 内置 4 麦阵列、Android 14 `microphone` 前台服务安全升降级）
  - `android/src/com/gprocontrol/ble/MainActivity.java` & `android/AndroidManifest.xml`（仅遥控器可开的 L1 开关、无广播开启入口、5 行 TV 排版）
  - `android/tests/WebControlTests.java`（120 项纯 Java 断言全覆盖）
- **Windows 端**：
  - `windows/MicClient.h/.cpp`（MMDevice 完整设备名枚举 + 虚拟声卡置顶、4 字节分帧、`0..+48 dB` 增益 + `tanh` 软限幅、3 秒校准、3 分钟退避上限与手动重试/接管）
  - `windows/TrayIcon.h/.cpp` & `windows/TrayHost.cpp`（托盘绿/红点指示、悬停提示与右键快捷静音）
  - `windows/Config.h/.cpp` / `windows/AppState.h/.cpp` / `windows/TrayProtocol.h` / `windows/Hotkeys.cpp` / `windows/App.cpp`
  - `windows/SettingsWindow.h/.cpp` & `windows/MainWindow.h/.cpp`
- **macOS 端**：
  - `macos/Sources/Core/MicClient.swift`（CoreAudio 设备枚举 + 虚拟声卡置顶、AudioQueue 绑定设备 UID 输出、POSIX Socket 4 字节分帧、`0..+48 dB` 增益 + `tanh` 软限幅、3 秒校准、3 分钟退避上限与手动重试/接管）
  - `macos/Sources/Core/Config.swift` / `macos/Sources/App/AppState.swift` / `macos/Sources/App/PresetHotkeyManager.swift`
  - `macos/Sources/App/SettingsView.swift` / `macos/Sources/App/PanelContent.swift` / `macos/Sources/App/GProControlApp.swift`（TV 专区卡片、快捷页静音行、菜单栏绿/红点）
  - `macos/Tests/main.swift` & `macos/test.sh`（DSP、软限幅、分帧与虚拟声卡识别单测）
