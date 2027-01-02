# 显示器麦克风推流模块设计方案（定稿）

> 状态：Android 伴侣端 + Windows 端已在 `feat/v1.5.1-mic-stream` 实现；macOS 端待后续补齐  
> 定位：按「物理 USB 麦克风」心智模型设计的低耦合独立模块。复用现有 `TCP 27892` 端口与安全 Token，默认完全关闭，开启后兼顾**绝对隐私、硬件断联感、快速开关麦、防多端互踢**，零侵入主控链路与 WebUI。

---

## 1. 三层开关与状态模型

| 层级 | 位置 | 物理类比 | 行为 | 持久化 |
| :--- | :--- | :--- | :--- | :--- |
| **L1：电视端总开关（隐私硬闸）** | **仅限**显示器伴侣 App 内手动点击 | 麦克风机身物理总电源 | 默认关闭。关闭时不申请/不使用 `RECORD_AUDIO`、不触碰 `AudioRecord`、拒绝一切接入；**无任何远程/广播开启通道** | 持久化（默认关） |
| **L2：电脑端启用开关** | 电脑「设置 → TV 专区」（**唯一 Toggle**） | 插拔 USB 麦克风 | 默认关闭。关闭时彻底断开 TCP、销毁后台线程与虚拟声卡输出句柄，电视端立即释放 `AudioRecord`（真正硬件断联，零后台占用） | 持久化（默认关） |
| **L3：静音 / 开麦（Mute）** | 状态栏按钮 + 可选固定快捷页 + 可选全局快捷键 + HUD | 硬件麦静音键 | 仅 L2 开启时生效。按下静音：电脑端 **< 20ms 立即清空/置零输出**，同时发 `PAUSE` 让电视端立刻 `stop() + release()` 释放麦克风（保留 TCP 长连接）；取消静音发 `RESUME` 热唤醒 | 持久化记忆上次状态（重启保持） |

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

## 3. 已落地模块清单（`feat/v1.5.1-mic-stream`）

- **Android 伴侣端**：
  - `MicStreamHandler.java`（纯 JDK 协议、私网校验、租约、4 字节分帧、`PAUSE/RESUME`）
  - `LanControlServer.java`（`TCP 27892` 三路复用）
  - `BleControlService.java`（锁定 `TYPE_BUILTIN_MIC` 内置 4 麦阵列、Android 14 `microphone` 前台服务安全升降级）
  - `MainActivity.java`（仅遥控器可开的 L1 开关，移除广播开启入口）
  - `WebControlTests.java`（120 项纯 Java 断言全覆盖）
- **Windows 端**：
  - `MicClient.h/.cpp`（MMDevice 完整设备名枚举 + 虚拟声卡识别置顶、4 字节分帧、`0..+36 dB` 增益 + `tanh` 软限幅、3 秒本地测音校准、即时静音/接管）
  - `Config.h/.cpp` / `AppState.h/.cpp` / `TrayProtocol.h` / `TrayHost.cpp` / `Hotkeys.cpp`（可选自定义静音快捷键，仅 L2 开启时注册；无屏幕灯耦合）
  - `SettingsWindow.h/.cpp`（TV 专区单开关可折叠卡片 + 下载 VB-CABLE 引导）
  - `MainWindow.h/.cpp`（主面板快捷页默认隐藏，仅开启且勾选「固定到快捷页」时显示 L3 静音行）
- **macOS 端（待补齐）**：复用同一套协议，对接开源 **BlackHole 2ch**，放入 macOS「TV 专区」。
