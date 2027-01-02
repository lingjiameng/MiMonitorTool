# GProControl — Redmi G Pro 显示器多端控制中心

专为 **Redmi G Pro 智能显示器系列**（32U / 27U）打造的多端控制中心：**Windows 11 托盘面板 + macOS 原生菜单栏应用 + 手机/平板局域网 WebUI + 显示器端伴侣 App**。

不用摸显示器背后的摇杆或找遥控器，直接在电脑或手机上调节亮度、音量、信号源、分区控光、320Hz / FreeSync、游戏准星、底部屏幕灯与自定义 RGB 增益，并支持 **画质预设组 + 全局快捷键 + 系统 HDR / 亮度联动 + `GPROU:` 分享码跨端互通 + 显示器远场麦克风接入电脑**。

| Windows 桌面端（深色） | macOS 原生客户端（深色） | 手机端 WebUI（局域网扫码） |
| :---: | :---: | :---: |
| <img src="docs/images/windows-main.png" alt="GProControl Windows 主界面" width="280" /> | <img src="docs/images/macos-quick.png" alt="GProControl macOS 主界面" width="280" /> | <img src="docs/images/mobile-quick.png" alt="GProControl 手机端 WebUI 主界面" width="185" /> |

<details>
<summary><b>展开 Windows 桌面端更多截图（画面 / 游戏 / 灯效遥控 / 设置 4 页）</b></summary>

<br />

| 画面调节 | 游戏辅助 | 灯效与遥控 |
| :---: | :---: | :---: |
| <img src="docs/images/windows-picture.png" alt="Windows 画面页" width="250" /> | <img src="docs/images/windows-game.png" alt="Windows 游戏页" width="250" /> | <img src="docs/images/windows-light-remote.png" alt="Windows 灯效与遥控页" width="250" /> |

| 连接设置（一键安装伴侣 App） | 预设组管理（分享码 / 双槽位） |
| :---: | :---: |
| <img src="docs/images/windows-settings-connect.png" alt="Windows 连接设置" width="360" /> | <img src="docs/images/windows-settings-presets.png" alt="Windows 预设组管理" width="360" /> |

| 联动与系统 | TV 专区（4K UI / APK 拖拽安装） |
| :---: | :---: |
| <img src="docs/images/windows-settings-system.png" alt="Windows 联动与系统" width="360" /> | <img src="docs/images/windows-settings-tv.png" alt="Windows TV 专区" width="360" /> |

</details>

<details>
<summary><b>展开 macOS 原生客户端更多截图（深色全套 + 浅色 Liquid Glass 亮点）</b></summary>

<br />

| 画面调节 | 游戏辅助 | 灯效与遥控 |
| :---: | :---: | :---: |
| <img src="docs/images/macos-picture.png" alt="macOS 画面页" width="250" /> | <img src="docs/images/macos-game.png" alt="macOS 游戏页" width="250" /> | <img src="docs/images/macos-light-remote.png" alt="macOS 灯效与遥控页" width="250" /> |

| 连接设置 | 预设组管理（含全局快捷键） |
| :---: | :---: |
| <img src="docs/images/macos-settings-connect.png" alt="macOS 连接设置" width="360" /> | <img src="docs/images/macos-settings-presets.png" alt="macOS 预设组管理" width="360" /> |

| 联动与系统 | TV 专区（4K UI / APK 拖拽安装） |
| :---: | :---: |
| <img src="docs/images/macos-settings-system.png" alt="macOS 联动与系统" width="360" /> | <img src="docs/images/macos-settings-tv.png" alt="macOS TV 专区" width="360" /> |

**浅色模式外观（原生跟随系统 · macOS 26 Liquid Glass）**

| 浅色主面板（快捷与预设） | 浅色画面调节 |
| :---: | :---: |
| <img src="docs/images/macos-light-quick.png" alt="macOS 浅色快捷页" width="280" /> | <img src="docs/images/macos-light-picture.png" alt="macOS 浅色画面页" width="280" /> |

</details>

<details>
<summary><b>展开手机端 WebUI 更多截图（画面 / 游戏 / 灯效 / 设置与预设）</b></summary>

<br />

| 画面调节 | 游戏与同步 | 灯效与遥控入口 | 设置与预设管理 |
| :---: | :---: | :---: | :---: |
| <img src="docs/images/mobile-picture.png" alt="手机端画面页" width="190" /> | <img src="docs/images/mobile-game.png" alt="手机端游戏页" width="190" /> | <img src="docs/images/mobile-light.png" alt="手机端灯效页" width="190" /> | <img src="docs/images/mobile-settings.png" alt="手机端设置与预设管理" width="190" /> |

</details>

---

## 兼容性与实测状态

### 支持的显示器型号
支持基于 **EDID 产品码 + 设备信息自动识别**，也可在桌面端「设置 → 连接设置」或手机端「设置」顶部随时 **手动指定型号**：

| 显示器型号 | EDID 特征码 | 适配特性 | 实测状态 |
| --- | --- | --- | --- |
| **Redmi G Pro 32U (2026 款)** | `XMI300A` | 全功能支持（USB-C、HDMI eARC、1152 分区控光、320Hz 双模、屏幕灯） | ✅ **Windows + macOS + 手机端已完全实测** |
| **Redmi G Pro 27U (2026 款)** | `XMI3009` | 与 32U 主板与命令集同源，全功能支持 | 🔶 理论完全兼容，欢迎实机反馈 |
| **Redmi G Pro 27U (2025 款)** | `XMI27B3` | 专属背部氛围灯（6 模式含屏幕同色 + 12 色预设）、FPS 帧率开关；自动裁剪无硬件项 | ✅ **Windows 端已完全实测** |

### 多端平台说明
- **Windows（Win10 1809+ / Win11 x64）**：原生 C++/WinRT + WinUI 3，已内置官方 `adb`，支持单屏 HDR 联动与系统亮度滑块联动。
- **macOS（macOS 13+ · Apple Silicon & Intel 通用包）**：原生 SwiftUI + AppKit（采用 macOS 26 SDK 编译，原生适配 Liquid Glass 并向下兼容 macOS 13+），已内置官方 `adb`，功能与 Windows 基本全面对齐（含免辅助功能权限的全局预设快捷键与 TV 专区；因系统未开放主动开关 HDR API，支持自动检测外接屏 HDR 状态跟随预设槽位）。
- **手机 / 平板 WebUI（Android / iOS 浏览器）**：内置在显示器端伴侣 App 中，**目前仅支持局域网控制**（同一 Wi-Fi / 路由器下），扫码免输 Token 直连。

---

## 快速上手（桌面端 · 3 步搞定）

> 推荐使用 **局域网直连模式**：响应最快（毫秒级）、无需电脑带蓝牙，也无需命令行操作。

1. **下载并启动客户端**：前往 [GitHub Releases](https://github.com/lingjiameng/MiMonitorTool/releases) 下载最新版本：
   - **Windows**：安装 `GProControl-*-Windows-x64-Setup.exe`（或解压便携版 `GProControl-*-Windows-x64.zip` 运行 `GProControl.exe`）。
   - **macOS**：打开通用包 `GProControl-*-macOS-universal.dmg`，将 `GProControl.app` 拖入「应用程序」并启动（由于未做 Apple 付费公证，首次打开被拦截时请前往 **「系统设置 → 隐私与安全性」点击「仍要打开」**，或在终端执行 `xattr -cr /Applications/GProControl.app` 解除隔离）。
2. **显示器开启一次「网络 ADB 调试」**：用遥控器进入显示器设置 → **关于** → 连续点击 **「产品型号」** 开启开发者模式 → 打开 **网络 ADB 调试**（仅首次一键安装/升级伴侣 App 时需要，装完可随时关闭）。
3. **一键安装伴侣 App 并自动连接**：
   - 点击任务栏 / 菜单栏图标 → **「设置与预设...」** → 保持 **「局域网直连（推荐）」**；
   - 点击 **「扫描 ADB」**（或手动填入显示器 IP）→ 点击 **「一键安装 App」**；
   - 客户端将自动推送安装伴侣 App、授权保活、**生成 10 位随机安全 Token 并双向同步**，完成后即自动连接。

> **macOS 老版本升级提示**：若此前安装过 v1.4.0 及更早版本的 macOS 客户端，请先退出并彻底删除旧版 `GProControl.app` 再安装新版，安装后在「连接设置」重新配对一次即可。

---

## 只想用手机端控制？（无需电脑客户端）

> ⚠️ 手机端 WebUI **目前仅支持局域网控制**，请确保手机与显示器连接在同一个 Wi-Fi / 路由器下。

1. 前往 [GitHub Releases](https://github.com/lingjiameng/MiMonitorTool/releases) 单独下载伴侣 APK（`GProControlBLE-*.apk`）。
2. 通过 U 盘（显示器自带「高清播放器 / 文件管理」）或命令行 `adb install` 安装到显示器。
3. 在显示器上打开 **GProControl 伴侣服务**，按提示确认权限，保持 **「手机网页控制」** 开启，屏幕左侧将显示 **局域网二维码** 与地址（默认端口 `27892`）。
4. 手机相机或浏览器扫码即可免输 Token 直连（首次连接会弹窗确认显示器型号）。
5. **添加到手机桌面（可选）**：局域网为 `http://` 协议，浏览器不会自动弹出 PWA 安装提示，可在浏览器菜单中点击 **「添加快捷方式」**（iPhone Safari 为「分享 → 添加到主屏幕」）。

---

## 核心功能亮点

### 1. 三种独立连接模式（按需切换）
| 连接模式 | 适用场景 | 特点 |
| --- | --- | --- |
| **局域网直连（推荐）** | 电脑与显示器在同一局域网 | 毫秒级响应、滑条跟手、免蓝牙、UDP 自动发现，与手机 WebUI 共用 `27892` 端口 |
| **蓝牙直连（BLE）** | 显示器断网 / 跨网段使用 | 低功耗蓝牙直连，无网络也能控制全部功能 |
| **纯 ADB 模式** | 不想在显示器安装任何 App | 直接走显示器 5555 端口控制，支持局域网扫描发现 |

> 显示器端伴侣 App 采用横屏双栏 TV 界面（支持遥控器焦点导航），首次启动生成 **10 位随机 Token**，支持随时重置 Token、刷新一次性扫码配对码，以及分别开关局域网 / 蓝牙 / 手机网页控制服务。

### 2. 画质预设组 + 全局快捷键 + HDR 联动 + 分享码
- **一键切换场景**：内置 `日常办公`、`FPS 竞技`、`HDR 影院`、`夜间护眼`（均可自由编辑与删除），**Windows 与 macOS 均支持全局预设快捷键**（macOS 基于 Carbon 热键，无需开启辅助功能权限）。
- **SDR / HDR 双槽位与差量更新**：每个预设独立保存 SDR 与 HDR 参数，应用时自动跳过未改动项，避免重复写入与闪屏。
- **系统 HDR 联动**：Windows 端支持按预设定向开关目标红米显示器 HDR（不影响副屏；纯远程控制未直连时自动跳过本机检测）；macOS 端支持自动检测外接屏 HDR 状态跟随对应预设槽位。
- **三端 `GPROU:` 分享码互通**：支持一键生成/导入紧凑分享码或 JSON 文件，Windows / macOS / 手机 WebUI 预设完全互通。

### 3. 全功能硬件控制、精准数值校色与 TV 专区
- **画面调节**：画面模式、精密控光、色温（**全端自定义色温支持直接输入红/绿/蓝增益数值 `524–1524`**，与滑条双向同步）、色域、灰阶响应、运动补偿（MEMC）、HDR 色调映射、自动光感、动态清晰度、黑色级别 / 对比度 / 饱和度 / 色调 / 锐度、一键恢复默认。
- **游戏辅助**：320Hz 竞技模式、FreeSync Pro、游戏准星与动态准星、狙击镜与狙击夜视、暗场增强 Pro、FPS 计数器、秒表、游戏定时器。
- **灯效与虚拟遥控**：底部炫彩灯（2025 款 27U 自动切为背部氛围灯）、信号源、声音输出，以及 **桌面端可拖动置顶虚拟遥控器**（支持方向键 / 回车 / Esc）与 **手机端全屏虚拟遥控器**。
- **TV 专区（Windows & macOS）**：独立虚线拖拽区一键安装第三方 TV APK、实验性 4K UI 模式切换（带风险二次确认与一键恢复 1080p），以及独立的「显示器远场麦克风」模块。
- **系统级联动**：接管键盘音量键直控显示器音量（Windows 按住 `Alt` / macOS 按住 `Option` 临时调系统音量）、Windows 系统亮度滑块 / 笔记本快捷键联动显示器背光、开机自启、悬浮 HUD。

### 4. 显示器远场麦克风（Windows & macOS · 独立模块）
将显示器内置的 4 麦远场阵列以虚拟麦克风形式接入电脑（复用现有局域网连接与安全 Token），默认完全关闭、零侵入主控链路（详见 [设计说明](docs/mic-stream-design.md)）：
- **三层开关与绝对隐私**：电视端总开关**仅限显示器伴侣 App 遥控器手动开启**（无任何远程开启通道）；电脑端「设置 → TV 专区」单开关可折叠卡片，关闭即彻底断联、零后台占用；按下静音 `< 20ms` 立即清空本地输出并通知电视端释放录音硬件。
- **便捷开关麦与状态反馈**：记忆上次开关麦状态，支持可选**固定到主面板快捷页**、可选**全局静音快捷键**（macOS 免辅助功能权限）与 HUD 提示；开启功能后 Windows 托盘与 macOS 菜单栏显示器图标右下角自动显示 **绿点（收音中）** / **红点（已静音）**，Windows 托盘右键支持快捷静音/开麦。
- **增益校准、软限幅防爆音与智能重连**：支持 `0 ~ +48 dB` 软件增益 + **3 秒本地测音一键校准**，内置 `tanh` 软限幅防爆音；单设备租约防多端互踢（支持手动「接管麦克风」）；断连按 3 分钟指数退避后自动休眠零打扰，支持手动「重试」。
- **不限虚拟声卡驱动**：支持任意虚拟声卡驱动（Windows 推荐免费 [VB-CABLE](https://vb-audio.com/Cable/)，macOS 推荐开源 [BlackHole 2ch](https://existential.audio/blackhole/)，同样兼容 VoiceMeeter / Loopback 等），自动枚举完整设备名并将虚拟声卡置顶。

---

## 常见问题（FAQ）

<details>
<summary><b>Q1：一键安装伴侣 App 或扫描 ADB 时提示无法连接 / 扫不到设备？</b></summary>

1. 请确认电脑与显示器在同一个局域网（同一路由器下）。
2. **检查是否开启了本地代理 / TUN 虚拟网卡**（如 Clash、v2rayN 等）：代理可能劫持局域网流量导致 ADB 扫描不全或连不上，建议暂时关闭代理或将局域网网段加入直连绕过。
3. 确认显示器已开启「网络 ADB 调试」，首次连接时用遥控器在显示器屏幕勾选「始终允许」并确认。
4. 安装包已内置官方 `adb`，若便携版提示未找到 `adb`，请检查 `Assets` 目录是否完整或被安全软件误删。
</details>

<details>
<summary><b>Q2：只用局域网或手机端控制，可以关掉显示器的蓝牙广播吗？</b></summary>

可以。在显示器上打开 **GProControl 伴侣服务**，用遥控器关闭 **「蓝牙控制」** 即可，后续覆盖升级伴侣 App 会保留你的开关设置。
</details>

<details>
<summary><b>Q3：自动识别型号不对，或手里是其他红米型号怎么办？</b></summary>

桌面端「设置与预设 → 连接设置」或手机端「设置」顶部均可随时手动指定型号；桌面端下方会显示当前读取到的设备码，欢迎在 Issue 反馈新机型信息。
</details>

<details>
<summary><b>Q4：为什么手机浏览器打开 WebUI 没有自动提示「安装应用」？</b></summary>

浏览器自动弹出 PWA 安装提示需要 `HTTPS`，局域网地址（`http://192.168.x.x:27892/`）无法签发受信任的 HTTPS 证书。如需桌面图标，直接在手机浏览器菜单点 **「添加快捷方式」**（iPhone Safari 为「分享 → 添加到主屏幕」）即可。
</details>

<details>
<summary><b>Q5：macOS 打开时提示“无法验证开发者”或“已损坏，无法打开”怎么办？</b></summary>

macOS 通用包采用免费持久自签名证书（未经 Apple 付费公证），从浏览器下载的新版本会被系统打上隔离标记，在 macOS 15 / 26 上首次打开会被 Gatekeeper 拦截（不是安装包损坏）。任选以下一种方式放行一次即可：

1. **系统设置放行**：双击触发一次拦截弹窗后，打开 **「系统设置 → 隐私与安全性」**，滚动到最下方点击 **「仍要打开」** 并输入密码确认。
2. **终端一行命令解除隔离（推荐，最省事）**：
   ```bash
   xattr -cr /Applications/GProControl.app
   ```

> 说明：通过浏览器下载每个新版本后首次启动都需按上述方式放行一次；由于安装包使用固定自签名证书，已授予的蓝牙与辅助功能等系统权限在升级后会自动保留，无需重新授权。
</details>

<details>
<summary><b>Q6：切换 FreeSync 或待机唤醒后，画面模式或 Windows 色彩状态变化怎么办？</b></summary>

1. **画面模式与锐度/色域变化（显示器固件行为）**：部分机型开启 FreeSync 或唤醒后固件会自动切至「游戏模式」并加载该模式独立记忆的参数。在游戏模式下把锐度调为 `0` 一次固件即可记住；或新建包含 FreeSync + 标准模式的预设组一键切换。
2. **Windows HDR / 自动色彩管理（ACM）变化**：切换 FreeSync / 320Hz 会触发 EDID 变更重连，Windows 会按 EDID 分别记忆色彩开关。Windows 端 GProControl 已在切模/应用预设后自动保持切换前的系统色彩状态（`SDR` / `SDR ACM` / `HDR`）或按预设同步到新 EDID。
</details>

<details>
<summary><b>Q7：如何使用「显示器远场麦克风」？需要安装什么虚拟声卡？</b></summary>

1. 确保显示器伴侣 App 已升级至 `v1.5.1+`，用遥控器打开显示器端 **GProControl 伴侣服务**，手动开启 **「麦克风推流」**。弹出录音权限时，**务必选择「仅在使用该应用时允许」**（切勿选「仅这一次」）。
2. 在电脑端安装任意一款虚拟声卡驱动（Windows 推荐免费 [VB-CABLE](https://vb-audio.com/Cable/)，macOS 推荐开源 [BlackHole 2ch](https://existential.audio/blackhole/)，也支持 VoiceMeeter / Loopback 等其他驱动）。
3. 打开电脑端 **「设置 → TV 专区 → 显示器远场麦克风」**，打开开关并确认虚拟声卡已就绪（首次使用建议点一次 **「3 秒校准」**），最后在会议/语音软件的麦克风输入中选择对应的虚拟麦克风（如 VB-CABLE 选 `CABLE Output`，BlackHole 选 `BlackHole 2ch`）即可。

> 注：部分显示器固件/系统版本（如将远场麦隔离至私有通道 `AUDIO_DEVICE_IN_FAR_MIC` 的 HyperOS 4 固件）可能限制第三方 App 采集机身远场麦，实际可用性以实机为准。
</details>

<details>
<summary><b>Q8：误选了「仅这一次」录音权限，或伴侣 App 切回电脑画面后每分钟反复断连怎么办？</b></summary>

如果在授权录音时误选了「仅这一次」，切回电脑画面 1~2 分钟后系统会自动收回权限并结束伴侣进程，可能导致无障碍保活被系统关闭，从而出现每分钟反复断连。按以下步骤用遥控器即可手动恢复（无需任何命令行）：

1. **修改录音权限**：
   - **方法 A（推荐）**：在显示器进入 **系统设置 → 应用管理 → GProControl → 权限 → 麦克风**，改为 **「仅在使用该应用时允许」**（若在伴侣 App 内开启开关时系统已不再弹窗，App 也会自动帮你跳转到该权限页）。
   - **方法 B（彻底重装）**：在显示器 **应用管理** 中卸载 **GProControl**，然后回到电脑端「设置 → 连接设置」重新点击 **「一键安装 App」**，再回显示器伴侣 App 开启「麦克风推流」重新授权。
2. **恢复无障碍保活（解决切回电脑画面后频繁断连）**：
   - 用遥控器打开显示器端 **GProControl 伴侣服务** → 点击 **「打开无障碍设置」** → 将 **GProControl** 关闭再重新打开；
   - 或直接在电脑端重新点击一次 **「一键安装 App」**，会自动恢复无障碍保活与电池优化白名单。
</details>

---

## 开发者构建指南

<details>
<summary>点击展开目录结构与本地编译步骤</summary>

### 目录结构
```text
MiMonitorTool/
├─ Assets/                         # 设备端运行 JAR
├─ docs/                           # 设计说明与 README 界面截图
├─ web/                            # 手机/平板局域网 WebUI（Vue 3 + TypeScript + Tailwind）
├─ android/                        # 显示器端伴侣 APK（纯 Java，零第三方依赖，内嵌 web/dist）
├─ windows/                        # Windows 原生 C++/WinRT + WinUI 3 应用（x64）
├─ macos/                          # macOS 原生 SwiftUI + AppKit 菜单栏应用（Universal arm64 + x86_64）
│  ├─ Sources/Core/                # MonitorTypes / Config / Protocol / PresetEngine / LanClient / BleClient / MicClient / Adb / Device
│  ├─ Sources/App/                 # GProControlApp / AppState / Theme / PanelContent / SettingsView / RemotePanel / PresetHotkeyManager
│  ├─ Tests/main.swift             # macOS Core Swift 单元测试
│  └─ build.sh & test.sh           # Universal Binary 编译与测试脚本
└─ .github/workflows/              # Windows + macOS Universal + Android + WebUI 自动构建与发布 CI
```

### 1. 构建手机端 WebUI 与显示器端伴侣 APK（Linux / macOS）
```bash
cd web && npm ci && npm run typecheck && npm test && npm run build && cd ..
./android/build-apk.sh
# 产物：android/build/GProControlBLE.apk
```

### 2. 构建 Windows 客户端（Windows 10/11 x64）
```powershell
cd windows
.\build.ps1
.\package.ps1
```

### 3. 构建与测试 macOS 通用包（macOS 13+ Apple Silicon & Intel）
```bash
./macos/test.sh
./macos/build.sh
# 产物：macos/build/GProControl.app（arm64 + x86_64 Universal）
```

### 4. 运行 C++ 核心单元测试
```bash
g++ -std=c++17 -O2 -Wall -Wextra \
  windows/tests/CoreTests.cpp windows/PresetEngine.cpp \
  windows/BleProtocolCore.cpp windows/VolumeSyncQueue.cpp windows/UpdateCore.cpp \
  -pthread -o /tmp/CoreTests && /tmp/CoreTests
```
</details>

---

## 致谢

本项目底层寄存器、设备控制工具及架构设计参考并致谢以下开源项目：
- [YiHoooong/Mimonitor_Toolbox](https://github.com/YiHoooong/Mimonitor_Toolbox)（GPL-3.0）
- [HanHan666666/redmi-g-pro-27u-monitorswitch](https://github.com/HanHan666666/redmi-g-pro-27u-monitorswitch)（MIT）

## 开源协议

本项目采用 [GNU General Public License v3.0 (GPL-3.0)](LICENSE) 开源协议；第三方组件版权声明与致谢清单请参见 [NOTICE](NOTICE)。
