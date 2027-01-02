import AppKit
import SwiftUI
import UniformTypeIdentifiers

struct SettingsView: View {
    @ObservedObject var state: AppState
    let onTitleChange: (String) -> Void
    let onClose: () -> Void

    @State private var selectedTab = 0
    @State private var mode: ConnectionMode = Config.connectionMode
    @State private var lanAddress: String = Config.lanAddress ?? ""
    @State private var token: String = Config.bleToken
    @State private var adbAddress: String = Config.adbAddress ?? ""
    @State private var installIp: String = ""
    @State private var tvAdbAddress: String = ""
    @State private var modelOverride: MonitorModel = Config.monitorModelOverride
    @State private var errorMsg: String = ""

    // Preset Manager state
    @State private var selectedPresetId: String = ""
    @State private var editingSlotTab: Int = 0 // 0 = SDR, 1 = HDR
    @State private var showNewPresetRow: Bool = false
    @State private var newPresetName: String = ""
    @State private var showShareImport: Bool = false
    @State private var shareCodeInput: String = ""
    @State private var presetFeedback: String = ""
    @State private var presetFeedbackIsError: Bool = false
    @State private var presetFeedbackIsWarning: Bool = false

    // TV Zone state
    @State private var isDropTargeted: Bool = false
    @State private var pending4kAction: Bool? = nil // true = enable 4K, false = reset 1080p
    @State private var micHkMod: Int = Int(Config.micStreamHotkeyMod)
    @State private var micHkVk: Int = Int(Config.micStreamHotkeyVk)

    private let panes: [GProSettingsPaneItem] = [
        GProSettingsPaneItem(id: 0, title: "连接设置", icon: "wifi"),
        GProSettingsPaneItem(id: 1, title: "预设组管理", icon: "sparkles"),
        GProSettingsPaneItem(id: 2, title: "联动与系统", icon: "gearshape"),
        GProSettingsPaneItem(id: 3, title: "TV 专区", icon: "tv"),
    ]

    var body: some View {
        VStack(spacing: 0) {
            GProSettingsPaneBar(items: panes, selection: $selectedTab)

            ScrollView(.vertical, showsIndicators: true) {
                VStack(alignment: .leading, spacing: 14) {
                    switch selectedTab {
                    case 0: connectionTab
                    case 1: presetsTab
                    case 2: systemTab
                    default: tvZoneTab
                    }
                }
                .padding(18)
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)

            if !errorMsg.isEmpty {
                HStack(spacing: 6) {
                    Image(systemName: "exclamationmark.triangle.fill")
                        .font(.system(size: 12))
                    Text(errorMsg)
                        .font(.system(size: 12.5))
                }
                .foregroundStyle(.red)
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.horizontal, 18)
                .padding(.bottom, 8)
            }

            Divider().opacity(0.75)

            HStack {
                Text("GProControl \(state.buildVersionLabel)")
                    .font(.system(size: 12))
                    .foregroundStyle(.secondary)
                Spacer()
                Button("关闭") { onClose() }
                    .buttonStyle(.bordered)
                    .keyboardShortcut("w", modifiers: .command)
                if selectedTab == 0 {
                    Button("保存连接设置") { saveConnection(closeAfter: true) }
                        .buttonStyle(.borderedProminent)
                        .keyboardShortcut(.defaultAction)
                }
            }
            .padding(.horizontal, 18)
            .padding(.vertical, 12)
            .background(Color(nsColor: .windowBackgroundColor))
        }
        .frame(width: 580, height: 640)
        .onAppear {
            syncFromConfig()
            updateWindowTitle()
        }
        .onChange(of: state.settingsOpenNonce) { _ in
            syncFromConfig()
            updateWindowTitle()
        }
        .onChange(of: selectedTab) { _ in
            updateWindowTitle()
        }
    }

    private func updateWindowTitle() {
        let paneTitle = panes.first(where: { $0.id == selectedTab })?.title ?? "设置"
        onTitleChange("\(paneTitle) · GProControl")
    }

    private func syncFromConfig() {
        selectedTab = state.settingsInitialTab
        mode = Config.connectionMode
        lanAddress = Config.lanAddress ?? ""
        token = Config.bleToken
        adbAddress = Config.adbAddress ?? ""
        modelOverride = Config.monitorModelOverride
        let seed = !adbAddress.isEmpty ? adbAddress : lanAddress
        let hostOnly = String(seed.split(separator: ":").first ?? "")
        installIp = hostOnly
        if tvAdbAddress.isEmpty {
            tvAdbAddress = !adbAddress.isEmpty ? adbAddress : hostOnly
        }
        if selectedPresetId.isEmpty || !state.presets.contains(where: { $0.id == selectedPresetId }) {
            selectedPresetId = state.presets.first(where: { $0.id == state.activePresetId })?.id ?? state.presets.first?.id ?? ""
        }
        presetFeedback = ""
        presetFeedbackIsError = false
        presetFeedbackIsWarning = false
        showShareImport = false
        showNewPresetRow = false
        pending4kAction = nil
    }

    // MARK: - Tab 0: Connection

    private var connectionTab: some View {
        VStack(alignment: .leading, spacing: 14) {
            GProGroupBox {
                VStack(alignment: .leading, spacing: 6) {
                    Text("显示器型号（支持自动识别或手动指定）")
                        .font(.system(size: 13, weight: .medium))
                    GProNativePopUp(
                        selection: $modelOverride,
                        options: MonitorModel.allCases.map { ($0, $0.pickerLabel) }
                    )
                    .frame(maxWidth: .infinity)
                    .frame(height: 26)
                    .onChange(of: modelOverride) { newValue in
                        Config.monitorModelOverride = newValue
                        state.reloadSettings()
                    }
                    Text("当前自动识别：\(state.detectedModelDetail)")
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)
                }

                Divider().opacity(0.6)

                VStack(alignment: .leading, spacing: 6) {
                    Text("连接方式")
                        .font(.system(size: 13, weight: .medium))
                    GProNativePopUp(
                        selection: $mode,
                        options: ConnectionMode.allCases.map { ($0, $0.label) }
                    )
                    .frame(maxWidth: .infinity)
                    .frame(height: 26)
                }

                if mode == .lan {
                    Divider().opacity(0.6)
                    VStack(alignment: .leading, spacing: 6) {
                        HStack {
                            Text("显示器局域网地址")
                                .font(.system(size: 13, weight: .medium))
                            Spacer()
                            Text("同局域网直连伴侣 App · 默认端口 27892")
                                .font(.system(size: 11.5))
                                .foregroundStyle(.secondary)
                        }
                        HStack(spacing: 8) {
                            TextField("IP 地址或 IP:端口（如 192.168.1.100）", text: $lanAddress)
                                .textFieldStyle(.roundedBorder)
                            Button(state.scanningLan ? "搜索中..." : "自动发现") {
                                state.discoverLanDevices()
                            }
                            .buttonStyle(.bordered)
                            .disabled(state.scanningLan)
                        }
                        if !state.discoveredLan.isEmpty {
                            VStack(alignment: .leading, spacing: 4) {
                                ForEach(state.discoveredLan) { dev in
                                    Button("选择 \(dev.model)（\(dev.endpoint)）") {
                                        lanAddress = dev.endpoint
                                        installIp = dev.ip
                                        tvAdbAddress = dev.ip
                                    }
                                    .buttonStyle(.link)
                                    .font(.system(size: 12))
                                }
                            }
                        }
                    }
                }

                if mode == .lan || mode == .bluetooth {
                    Divider().opacity(0.6)
                    VStack(alignment: .leading, spacing: 6) {
                        Text("伴侣 App 配对 Token")
                            .font(.system(size: 13, weight: .medium))
                        SecureField("在显示器伴侣 App 首页查看，或由下方一键安装自动同步", text: $token)
                            .textFieldStyle(.roundedBorder)
                    }
                }

                if mode == .adb {
                    Divider().opacity(0.6)
                    VStack(alignment: .leading, spacing: 6) {
                        Text("显示器无线 ADB 地址")
                            .font(.system(size: 13, weight: .medium))
                        HStack(spacing: 8) {
                            TextField("如 192.168.1.100:5555", text: $adbAddress)
                                .textFieldStyle(.roundedBorder)
                            Button(state.scanningAdb ? "扫描中..." : "扫描局域网") {
                                state.scanAdbDevices { first in
                                    if let first, adbAddress.trimmingCharacters(in: .whitespaces).isEmpty {
                                        adbAddress = first
                                    }
                                }
                            }
                            .buttonStyle(.bordered)
                            .disabled(state.scanningAdb)
                        }
                        if !state.discoveredAdb.isEmpty {
                            VStack(alignment: .leading, spacing: 4) {
                                ForEach(state.discoveredAdb, id: \.self) { addr in
                                    Button("选择 \(addr)") {
                                        adbAddress = addr
                                    }
                                    .buttonStyle(.link)
                                    .font(.system(size: 12))
                                }
                            }
                        }
                    }
                }

                Divider().opacity(0.6)

                HStack(spacing: 8) {
                    Circle()
                        .fill(state.online ? Color.green : Color.orange)
                        .frame(width: 8, height: 8)
                    Text("连接状态：\(state.statusSummary)")
                        .font(.system(size: 12.5))
                        .foregroundStyle(.secondary)
                    Spacer()
                    Button("应用并重连") {
                        saveConnection(closeAfter: false)
                    }
                    .buttonStyle(.bordered)
                }
            }

            if mode == .lan || mode == .bluetooth {
                GProGroupBox {
                    Text("首次使用 / 升级：通过 ADB 一键安装显示器伴侣 App")
                        .font(.system(size: 13, weight: .semibold))
                    Text("已内置官方 ADB。在显示器「设置 → 关于 → 连续点击产品型号」开启开发者模式并打开「网络 ADB 调试」后，扫描或填入 IP 一键安装，将自动推送安装伴侣 App 并同步 Token。")
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)
                    HStack(spacing: 8) {
                        TextField("显示器 IP（如 192.168.1.100）", text: $installIp)
                            .textFieldStyle(.roundedBorder)
                        Button(state.scanningAdb ? "扫描中..." : "扫描 ADB") {
                            state.scanAdbDevices { first in
                                if let first, installIp.trimmingCharacters(in: .whitespaces).isEmpty {
                                    installIp = String(first.split(separator: ":").first ?? "")
                                }
                            }
                        }
                        .buttonStyle(.bordered)
                        .disabled(state.scanningAdb || state.installingCompanion)
                        Button(state.installingCompanion ? "安装中..." : "一键安装 App") {
                            state.installCompanionApp(adbAddress: installIp)
                        }
                        .buttonStyle(.borderedProminent)
                        .disabled(state.installingCompanion || installIp.trimmingCharacters(in: .whitespaces).isEmpty)
                    }
                    if !state.discoveredAdb.isEmpty {
                        VStack(alignment: .leading, spacing: 4) {
                            ForEach(state.discoveredAdb, id: \.self) { addr in
                                let ipOnly = String(addr.split(separator: ":").first ?? "")
                                Button("发现设备：\(addr) — 点击填入") {
                                    installIp = ipOnly
                                    tvAdbAddress = addr
                                }
                                .buttonStyle(.link)
                                .font(.system(size: 12))
                            }
                        }
                    }
                    if !state.installStatus.isEmpty {
                        Text(state.installStatus)
                            .font(.system(size: 12))
                            .foregroundStyle(.secondary)
                    }
                }
            }
        }
    }

    // MARK: - Tab 1: Preset Manager (Windows-aligned Top-Bottom Layout)

    private var selectedPreset: PresetGroup? {
        state.presets.first(where: { $0.id == selectedPresetId })
    }

    private var selectedPresetIndex: Int? {
        state.presets.firstIndex(where: { $0.id == selectedPresetId })
    }

    private var presetsTab: some View {
        VStack(alignment: .leading, spacing: 12) {
            if state.effectiveModel == .auto {
                HStack(spacing: 8) {
                    Image(systemName: "info.circle.fill")
                        .foregroundStyle(Color.accentColor)
                    Text("暂未自动识别到显示器型号，建议先连接显示器或在「连接设置」中手动指定型号。")
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)
                    Spacer()
                    Button("前往连接设置") { selectedTab = 0 }
                        .buttonStyle(.bordered)
                        .controlSize(.small)
                }
                .padding(10)
                .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(Color.accentColor.opacity(0.08)))
            }

            // Native macOS 2-row action toolbar
            VStack(alignment: .leading, spacing: 7) {
                HStack(spacing: 6) {
                    Button(showNewPresetRow ? "取消新建" : "+ 快照新建") {
                        withAnimation(.easeInOut(duration: 0.14)) { showNewPresetRow.toggle() }
                    }
                    .buttonStyle(.borderedProminent)
                    .controlSize(.small)
                    .disabled(!state.online)

                    Button("覆盖当前槽位") {
                        if let p = selectedPreset, state.overwritePresetSlot(id: p.id) {
                            let slotName = state.monitor.effectiveHdr ? "HDR" : "SDR"
                            showPresetFeedback("已用当前显示器状态覆盖「\(p.name)」的 \(slotName) 槽位。")
                        }
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                    .disabled(!state.online || selectedPreset == nil)

                    Button("应用") {
                        if let p = selectedPreset { state.applyPreset(id: p.id) }
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                    .disabled(!state.online || selectedPreset == nil)

                    Button("克隆") {
                        if let p = selectedPreset, let copy = state.clonePreset(id: p.id) {
                            selectedPresetId = copy.id
                            showPresetFeedback("已克隆为「\(copy.name)」。")
                        }
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                    .disabled(selectedPreset == nil)

                    Button("↑") {
                        if let p = selectedPreset { state.movePreset(id: p.id, offset: -1) }
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                    .disabled((selectedPresetIndex ?? 0) <= 0)

                    Button("↓") {
                        if let p = selectedPreset { state.movePreset(id: p.id, offset: 1) }
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                    .disabled(selectedPresetIndex == nil || (selectedPresetIndex ?? 0) >= state.presets.count - 1)

                    Spacer(minLength: 4)

                    Button("删除", role: .destructive) {
                        if let p = selectedPreset {
                            let idx = selectedPresetIndex ?? 0
                            state.deletePreset(id: p.id)
                            if state.presets.isEmpty {
                                selectedPresetId = ""
                            } else {
                                let nextIdx = min(idx, state.presets.count - 1)
                                selectedPresetId = state.presets[nextIdx].id
                            }
                            showPresetFeedback("已删除预设「\(p.name)」。")
                        }
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                    .disabled(selectedPreset == nil)
                }

                HStack(spacing: 6) {
                    Button("复制分享码") {
                        if let p = selectedPreset { copyShareCode(for: p) }
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                    .disabled(selectedPreset == nil)

                    Button("导入分享码") {
                        showShareImport.toggle()
                        if showShareImport && shareCodeInput.isEmpty,
                           let clip = NSPasteboard.general.string(forType: .string),
                           clip.range(of: "GPROU:", options: .caseInsensitive) != nil {
                            shareCodeInput = clip
                        }
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)

                    Button("导出文件") { exportPresetsFile() }
                        .buttonStyle(.bordered)
                        .controlSize(.small)
                        .disabled(state.presets.isEmpty)

                    Button("导入文件") { importPresetsFile() }
                        .buttonStyle(.bordered)
                        .controlSize(.small)

                    Spacer()
                }
            }

            if showNewPresetRow {
                HStack(spacing: 8) {
                    TextField("输入新预设名称（留空自动命名）", text: $newPresetName)
                        .textFieldStyle(.roundedBorder)
                    Button("保存快照") {
                        let created = state.captureCurrentAsPreset(name: newPresetName.trimmingCharacters(in: .whitespacesAndNewlines))
                        selectedPresetId = created.id
                        newPresetName = ""
                        showNewPresetRow = false
                        showPresetFeedback("已新建预设「\(created.name)」。")
                    }
                    .buttonStyle(.borderedProminent)
                    .disabled(!state.online)
                }
            }

            if showShareImport {
                GProGroupBox(padding: 10) {
                    Text("粘贴预设分享码（支持整段评论，也支持一次粘贴多条 GPROU:... 批量导入）")
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)
                    TextEditor(text: $shareCodeInput)
                        .font(.system(size: 12, design: .monospaced))
                        .frame(height: 60)
                        .overlay(RoundedRectangle(cornerRadius: 6).stroke(Color.primary.opacity(0.15)))
                    HStack(spacing: 8) {
                        Button("确认导入") { importShareCode() }
                            .buttonStyle(.borderedProminent)
                        Button("从剪贴板粘贴") {
                            if let clip = NSPasteboard.general.string(forType: .string), !clip.isEmpty {
                                shareCodeInput = clip
                            } else {
                                showPresetFeedback("剪贴板中没有文本内容。", isWarning: true)
                            }
                        }
                        .buttonStyle(.bordered)
                        Button("取消") {
                            shareCodeInput = ""
                            showShareImport = false
                        }
                        .buttonStyle(.bordered)
                        Spacer()
                    }
                }
            }

            if !presetFeedback.isEmpty {
                Text(presetFeedback)
                    .font(.system(size: 12))
                    .foregroundStyle(presetFeedbackIsError ? .red : (presetFeedbackIsWarning ? .orange : .green))
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(.horizontal, 10)
                    .padding(.vertical, 7)
                    .background(
                        RoundedRectangle(cornerRadius: 7, style: .continuous)
                            .fill((presetFeedbackIsError ? Color.red : (presetFeedbackIsWarning ? Color.orange : Color.green)).opacity(0.10))
                    )
            }

            // Preset List Box (top section, matching Windows)
            GProGroupBox(padding: 6) {
                if state.presets.isEmpty {
                    Text("暂无预设，点击上方「+ 快照新建」或「导入分享码」添加。")
                        .font(.system(size: 12.5))
                        .foregroundStyle(.secondary)
                        .frame(maxWidth: .infinity, alignment: .center)
                        .padding(.vertical, 14)
                } else {
                    VStack(spacing: 2) {
                        ForEach(state.presets) { preset in
                            PresetListRow(
                                preset: preset,
                                selected: selectedPresetId == preset.id,
                                isActive: state.activePresetId == preset.id
                            ) {
                                selectedPresetId = preset.id
                            }
                        }
                    }
                }
            }

            // Full-width Preset Editor (bottom section, matching Windows)
            if let preset = selectedPreset {
                GProGroupBox(padding: 13) {
                    presetDetailEditor(preset)
                }
            }
        }
    }

    private func presetDetailEditor(_ preset: PresetGroup) -> some View {
        let isHdrSlot = editingSlotTab == 1
        let slotMap = isHdrSlot ? preset.hdr : preset.sdr
        let sharedMap = preset.shared

        return VStack(alignment: .leading, spacing: 12) {
            // Name + Quick Panel Visibility on the same row (matching Windows)
            VStack(alignment: .leading, spacing: 5) {
                Text("预设名称").font(.system(size: 12.5, weight: .semibold)).foregroundStyle(.secondary)
                HStack(spacing: 12) {
                    TextField("预设名称", text: Binding(
                        get: { preset.name },
                        set: { newName in
                            var copy = preset
                            copy.name = newName
                            state.updatePreset(copy)
                        }
                    ))
                    .textFieldStyle(.roundedBorder)

                    Toggle("在首页快捷面板显示", isOn: Binding(
                        get: { preset.showInQuickPanel != false },
                        set: { show in
                            var copy = preset
                            copy.showInQuickPanel = show
                            state.updatePreset(copy)
                        }
                    ))
                    .font(.system(size: 12.5))
                    .toggleStyle(.checkbox)
                    .fixedSize()
                }
            }

            // Global Hotkey (Carbon RegisterEventHotKey, no Accessibility permission required)
            HStack(spacing: 12) {
                GProPickerColumn(
                    title: "全局快捷键修饰键",
                    selection: Binding(
                        get: { Int(preset.hotkey?.modifiers ?? 0) },
                        set: { newMod in
                            var copy = preset
                            let mod = UInt32(max(0, newMod))
                            if mod == 0 {
                                copy.hotkey = nil
                            } else {
                                let existingVk = copy.hotkey?.vk ?? 0
                                copy.hotkey = HotkeyBinding(modifiers: mod, vk: existingVk)
                            }
                            state.updatePreset(copy)
                        }
                    ),
                    options: PresetHotkeyHelper.modifierOptions
                )
                GProPickerColumn(
                    title: "快捷键按键",
                    selection: Binding(
                        get: { Int(preset.hotkey?.vk ?? 0) },
                        set: { newVk in
                            var copy = preset
                            let vk = UInt32(max(0, newVk))
                            if vk == 0 {
                                copy.hotkey = nil
                            } else {
                                let existingMod = copy.hotkey?.modifiers ?? 0
                                let effectiveMod = existingMod != 0 ? existingMod : (PresetHotkeyHelper.modControl | PresetHotkeyHelper.modAlt)
                                copy.hotkey = HotkeyBinding(modifiers: effectiveMod, vk: vk)
                            }
                            state.updatePreset(copy)
                        }
                    ),
                    options: PresetHotkeyHelper.keyOptions
                )
            }

            // 6 Group Checkboxes
            VStack(alignment: .leading, spacing: 6) {
                Text("切换该预设时包含的参数大项：")
                    .font(.system(size: 12.5, weight: .semibold))
                    .foregroundStyle(.secondary)
                LazyVGrid(columns: [GridItem(.flexible()), GridItem(.flexible()), GridItem(.flexible())], alignment: .leading, spacing: 6) {
                    Toggle("画面参数", isOn: presetOptionBinding(id: preset.id, keyPath: \.picture, fallback: true))
                    Toggle("320Hz/同步", isOn: presetOptionBinding(id: preset.id, keyPath: \.displaySync, fallback: false))
                    Toggle("游戏工具", isOn: presetOptionBinding(id: preset.id, keyPath: \.gameTools, fallback: false))
                    Toggle(state.capabilities.hasBackRgbLight ? "氛围灯" : "屏幕灯", isOn: presetOptionBinding(id: preset.id, keyPath: \.screenLight, fallback: false))
                    Toggle("音频设置", isOn: presetOptionBinding(id: preset.id, keyPath: \.audio, fallback: false))
                    Toggle("信号源", isOn: presetOptionBinding(id: preset.id, keyPath: \.inputSource, fallback: false))
                }
                .font(.system(size: 12.5))
                .toggleStyle(.checkbox)
            }

            // 1. Picture Parameters (SDR / HDR Slots)
            if preset.options.picture {
                presetSectionBox("画面参数（SDR / HDR 独立槽位）") {
                    GProSegmentedControl(
                        selection: $editingSlotTab,
                        options: [(0, "编辑 SDR 画面槽位"), (1, "编辑 HDR 画面槽位")]
                    )

                    HStack(spacing: 12) {
                        GProPickerColumn(
                            title: "画面模式",
                            selection: slotBinding(preset: preset, isHdr: isHdrSlot, key: "picture_mode", defaultValue: isHdrSlot ? 18 : 14),
                            options: isHdrSlot
                                ? [(18, "标准 (HDR)"), (16, "游戏 (HDR)"), (17, "电影 (HDR)")]
                                : [(14, "标准"), (10, "游戏"), (9, "电影")]
                        )
                        GProPickerColumn(
                            title: "精密控光",
                            selection: slotBinding(preset: preset, isHdr: isHdrSlot, key: "local_dimming", defaultValue: isHdrSlot ? 3 : 2),
                            options: [(0, "关"), (1, "低"), (2, "中"), (3, "高")]
                        )
                    }

                    HStack(spacing: 12) {
                        GProPickerColumn(
                            title: "色温",
                            selection: slotBinding(preset: preset, isHdr: isHdrSlot, key: "color_temp", defaultValue: 1),
                            options: [(0, "冷"), (1, "标准"), (2, "暖"), (8, "原色"), (3, "自定义")]
                        )
                        GProPickerColumn(
                            title: "色域",
                            selection: slotBinding(preset: preset, isHdr: isHdrSlot, key: "gamut", defaultValue: 0),
                            options: [(0, "自动"), (3, "sRGB"), (6, "DCI-P3"), (4, "AdobeRGB"), (5, "BT2020"), (7, "BT709")]
                        )
                    }

                    if (slotMap["color_temp"] ?? 1) == 3 {
                        VStack(alignment: .leading, spacing: 6) {
                            GProEditableSliderRow(
                                title: "红增益",
                                value: slotBinding(preset: preset, isHdr: isHdrSlot, key: "red_gain", defaultValue: 1024),
                                range: 524...1524
                            )
                            GProEditableSliderRow(
                                title: "绿增益",
                                value: slotBinding(preset: preset, isHdr: isHdrSlot, key: "green_gain", defaultValue: 1024),
                                range: 524...1524
                            )
                            GProEditableSliderRow(
                                title: "蓝增益",
                                value: slotBinding(preset: preset, isHdr: isHdrSlot, key: "blue_gain", defaultValue: 1024),
                                range: 524...1524
                            )
                        }
                        .padding(8)
                        .background(RoundedRectangle(cornerRadius: 7, style: .continuous).fill(Color.primary.opacity(0.04)))
                    }

                    HStack(spacing: 12) {
                        GProPickerColumn(
                            title: "灰阶响应",
                            selection: slotBinding(preset: preset, isHdr: isHdrSlot, key: "response_time", defaultValue: 2),
                            options: [(1, "普通"), (2, "快速"), (3, "高速")]
                        )
                        GProPickerColumn(
                            title: "运动补偿",
                            selection: slotBinding(preset: preset, isHdr: isHdrSlot, key: "memc", defaultValue: 0),
                            options: [(0, "关"), (1, "低"), (2, "中"), (3, "高")]
                        )
                    }

                    if isHdrSlot {
                        GProPickerColumn(
                            title: "HDR 色调映射",
                            selection: slotBinding(preset: preset, isHdr: true, key: "hdr_tone_mapping", defaultValue: 0),
                            options: [(0, "HGIG"), (1, "层次"), (2, "动态"), (3, "明亮")]
                        )
                    }

                    HStack(spacing: 12) {
                        GProSwitchRowTile(
                            title: "自动光感",
                            isOn: slotBoolBinding(preset: preset, isHdr: isHdrSlot, key: "light_sensor", defaultValue: false)
                        )
                        if state.capabilities.hasDynamicDefinition {
                            GProSwitchRowTile(
                                title: "动态清晰度",
                                isOn: slotBoolBinding(preset: preset, isHdr: isHdrSlot, key: "dynamic_definition", defaultValue: false)
                            )
                        } else {
                            Spacer().frame(maxWidth: .infinity)
                        }
                    }

                    VStack(alignment: .leading, spacing: 6) {
                        GProInlineSliderRow(
                            title: "背光亮度",
                            value: slotDoubleBinding(preset: preset, isHdr: isHdrSlot, key: "backlight", defaultValue: isHdrSlot ? 100 : 50),
                            range: 1...100, display: "\(slotMap["backlight"] ?? (isHdrSlot ? 100 : 50))%"
                        )
                        GProInlineSliderRow(
                            title: "黑色级别",
                            value: slotDoubleBinding(preset: preset, isHdr: isHdrSlot, key: "black_level", defaultValue: 50),
                            range: 0...100, display: "\(slotMap["black_level"] ?? 50)"
                        )
                        GProInlineSliderRow(
                            title: "对比度",
                            value: slotDoubleBinding(preset: preset, isHdr: isHdrSlot, key: "contrast", defaultValue: 50),
                            range: 0...100, display: "\(slotMap["contrast"] ?? 50)"
                        )
                        GProInlineSliderRow(
                            title: "饱和度",
                            value: slotDoubleBinding(preset: preset, isHdr: isHdrSlot, key: "saturation", defaultValue: 50),
                            range: 0...100, display: "\(slotMap["saturation"] ?? 50)"
                        )
                        GProInlineSliderRow(
                            title: "色调",
                            value: slotDoubleBinding(preset: preset, isHdr: isHdrSlot, key: "hue", defaultValue: 50),
                            range: 0...100, display: "\(slotMap["hue"] ?? 50)"
                        )
                        GProInlineSliderRow(
                            title: "锐度",
                            value: slotDoubleBinding(preset: preset, isHdr: isHdrSlot, key: "sharpness", defaultValue: 0),
                            range: 0...100, display: "\(slotMap["sharpness"] ?? 0)"
                        )
                    }
                }
            }

            // 2. Display Sync (320Hz / FreeSync Pro)
            if preset.options.displaySync {
                presetSectionBox("320Hz / 刷新同步") {
                    HStack(spacing: 12) {
                        GProSwitchRowTile(
                            title: "320Hz 竞技模式",
                            isOn: sharedBoolBinding(preset: preset, key: "mode_320", defaultValue: false)
                        )
                        GProSwitchRowTile(
                            title: "FreeSync Pro",
                            isOn: sharedBoolBinding(preset: preset, key: "freesync", defaultValue: false)
                        )
                    }
                }
            }

            // 3. Game Tools
            if preset.options.gameTools {
                presetSectionBox("游戏工具") {
                    HStack(alignment: .bottom, spacing: 12) {
                        GProPickerColumn(
                            title: "游戏准星",
                            selection: sharedIntBinding(preset: preset, key: "crosshair", defaultValue: 0),
                            options: [(0, "关"), (1, "准星 1"), (2, "准星 2"), (3, "准星 3"), (4, "准星 4"), (5, "准星 5")]
                        )
                        GProSwitchRowTile(
                            title: "动态准星",
                            isOn: sharedBoolBinding(preset: preset, key: "dynamic_crosshair", defaultValue: false)
                        )
                    }

                    HStack(alignment: .bottom, spacing: 12) {
                        GProPickerColumn(
                            title: "狙击镜",
                            selection: sharedIntBinding(preset: preset, key: "sniper_scope", defaultValue: 0),
                            options: [(0, "关"), (1, "1.1x"), (3, "1.3x"), (5, "1.5x"), (7, "1.7x"), (10, "2.0x")]
                        )
                        GProSwitchRowTile(
                            title: "狙击夜视",
                            isOn: sharedBoolBinding(preset: preset, key: "sniper_night", defaultValue: false)
                        )
                    }

                    HStack(alignment: .bottom, spacing: 12) {
                        if state.capabilities.fpsBinaryOnly {
                            GProSwitchRowTile(
                                title: "FPS 帧率显示",
                                isOn: sharedBoolBinding(preset: preset, key: "fps_counter_legacy", defaultValue: false)
                            )
                        } else {
                            GProPickerColumn(
                                title: "FPS 计数器",
                                selection: sharedIntBinding(preset: preset, key: "fps_counter", defaultValue: 0),
                                options: [(0, "关"), (1, "刷新率"), (2, "柱状图")]
                            )
                        }
                        if state.capabilities.hasGameTimer {
                            GProPickerColumn(
                                title: "游戏定时器",
                                selection: sharedIntBinding(preset: preset, key: "game_timer", defaultValue: 0),
                                options: [(0, "关"), (60, "1 分钟"), (300, "5 分钟"), (1800, "30 分钟"), (3600, "60 分钟")]
                            )
                        } else {
                            Spacer().frame(maxWidth: .infinity)
                        }
                    }

                    if state.capabilities.hasBlackStretch || state.capabilities.hasStopwatch {
                        HStack(alignment: .bottom, spacing: 12) {
                            if state.capabilities.hasBlackStretch {
                                GProPickerColumn(
                                    title: "暗场增强 Pro",
                                    selection: sharedIntBinding(preset: preset, key: "black_stretch", defaultValue: 0),
                                    options: [(0, "关闭"), (1, "低"), (2, "中"), (3, "高")]
                                )
                            } else {
                                Spacer().frame(maxWidth: .infinity)
                            }
                            if state.capabilities.hasStopwatch {
                                GProSwitchRowTile(
                                    title: "屏幕秒表",
                                    isOn: sharedBoolBinding(preset: preset, key: "stopwatch", defaultValue: false)
                                )
                            } else {
                                Spacer().frame(maxWidth: .infinity)
                            }
                        }
                    }
                }
            }

            // 4. Screen Light / Back RGB Light
            if preset.options.screenLight {
                if state.capabilities.hasBackRgbLight {
                    presetSectionBox("背部氛围灯") {
                        let blMode = sharedMap["back_light_mode"] ?? 0
                        HStack(spacing: 12) {
                            GProPickerColumn(
                                title: "氛围灯模式",
                                selection: sharedIntBinding(preset: preset, key: "back_light_mode", defaultValue: 0),
                                options: [(0, "关"), (1, "常亮"), (2, "呼吸"), (3, "七彩梦境"), (4, "七彩跑马灯"), (5, "屏幕同色")]
                            )
                            if blMode == 1 || blMode == 2 {
                                GProPickerColumn(
                                    title: "预设颜色",
                                    selection: sharedIntBinding(preset: preset, key: "back_light_color", defaultValue: 0),
                                    options: [
                                        (0, "深蓝"), (1, "天蓝"), (2, "青色"), (3, "绿色"),
                                        (4, "浅黄"), (5, "黄色"), (6, "橙黄"), (7, "橙红"),
                                        (8, "红色"), (9, "玫红"), (10, "粉紫"), (11, "紫色"),
                                    ]
                                )
                            } else {
                                Spacer().frame(maxWidth: .infinity)
                            }
                        }
                    }
                } else {
                    presetSectionBox("屏幕炫彩灯") {
                        let lm = sharedMap["light_mode"] ?? 4
                        HStack(spacing: 12) {
                            GProPickerColumn(
                                title: "灯效模式",
                                selection: sharedIntBinding(preset: preset, key: "light_mode", defaultValue: 4),
                                options: [(0, "照明"), (1, "氛围"), (2, "纯色"), (3, "七彩"), (4, "关")]
                            )
                            if lm == 0 {
                                GProPickerColumn(
                                    title: "照明色温",
                                    selection: sharedIntBinding(preset: preset, key: "light_temp", defaultValue: 1),
                                    options: [(2, "冷白"), (1, "标准"), (0, "暖光")]
                                )
                            } else if lm == 2 {
                                GProPickerColumn(
                                    title: "纯色预设",
                                    selection: sharedIntBinding(preset: preset, key: "light_color", defaultValue: 0),
                                    options: [(0, "青"), (1, "橙"), (2, "绿"), (3, "黄"), (4, "红")]
                                )
                            } else {
                                Spacer().frame(maxWidth: .infinity)
                            }
                        }
                        if lm == 0 || lm == 2 {
                            let lb = sharedMap["light_brightness"] ?? 9
                            GProInlineSliderRow(
                                title: "灯效亮度",
                                value: Binding(
                                    get: { Double(lb + 1) },
                                    set: { newVal in
                                        var copy = preset
                                        copy.shared["light_brightness"] = max(0, min(14, Int(newVal.rounded()) - 1))
                                        state.updatePreset(copy)
                                    }
                                ),
                                range: 1...15,
                                display: "\(lb + 1)"
                            )
                        }
                    }
                }
            }

            // 5. Audio Settings
            if preset.options.audio {
                presetSectionBox("音频设置") {
                    var outputs: [(Int, String)] = [(0, "扬声器")]
                    let _ = state.capabilities.hasEarc ? outputs.append((8, "HDMI eARC")) : ()
                    let _ = outputs.append((5, "耳机孔"))
                    HStack(alignment: .bottom, spacing: 12) {
                        GProPickerColumn(
                            title: "声音输出",
                            selection: sharedIntBinding(preset: preset, key: "sound_output", defaultValue: 0),
                            options: outputs
                        )
                        GProSwitchRowTile(
                            title: "静音",
                            isOn: sharedBoolBinding(preset: preset, key: "muted", defaultValue: false)
                        )
                    }
                    let vol = sharedMap["volume"] ?? 30
                    GProInlineSliderRow(
                        title: "音量",
                        value: Binding(
                            get: { Double(vol) },
                            set: { newVal in
                                var copy = preset
                                copy.shared["volume"] = max(0, min(100, Int(newVal.rounded())))
                                state.updatePreset(copy)
                            }
                        ),
                        range: 0...100,
                        display: "\(vol)%"
                    )
                }
            }

            // 6. Input Source
            if preset.options.inputSource {
                presetSectionBox("信号源") {
                    let sources = SourceItem.all
                        .filter { $0.id != 30 || state.capabilities.hasUsbC }
                        .map { ($0.id, $0.name) }
                    GProPickerColumn(
                        title: "目标信号源",
                        selection: sharedIntBinding(preset: preset, key: "source", defaultValue: 29),
                        options: sources
                    )
                }
            }
        }
    }

    private func presetSectionBox<Content: View>(_ title: String, @ViewBuilder content: () -> Content) -> some View {
        VStack(alignment: .leading, spacing: 9) {
            Text(title)
                .font(.system(size: 13, weight: .semibold))
                .foregroundStyle(.primary)
            content()
        }
        .padding(11)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(
            RoundedRectangle(cornerRadius: 8, style: .continuous)
                .fill(GProTheme.subtleFill)
        )
        .overlay(
            RoundedRectangle(cornerRadius: 8, style: .continuous)
                .strokeBorder(GProTheme.hairlineBorder, lineWidth: 0.5)
        )
    }

    private func slotBinding(preset: PresetGroup, isHdr: Bool, key: String, defaultValue: Int) -> Binding<Int> {
        Binding(
            get: { (isHdr ? preset.hdr[key] : preset.sdr[key]) ?? defaultValue },
            set: { newVal in
                var copy = preset
                if isHdr {
                    copy.hdr[key] = newVal
                    copy.hdrPopulated = true
                } else {
                    copy.sdr[key] = newVal
                    copy.sdrPopulated = true
                }
                state.updatePreset(copy)
            }
        )
    }

    private func slotBoolBinding(preset: PresetGroup, isHdr: Bool, key: String, defaultValue: Bool) -> Binding<Bool> {
        Binding(
            get: { ((isHdr ? preset.hdr[key] : preset.sdr[key]) ?? (defaultValue ? 1 : 0)) != 0 },
            set: { newVal in
                var copy = preset
                if isHdr {
                    copy.hdr[key] = newVal ? 1 : 0
                    copy.hdrPopulated = true
                } else {
                    copy.sdr[key] = newVal ? 1 : 0
                    copy.sdrPopulated = true
                }
                state.updatePreset(copy)
            }
        )
    }

    private func slotDoubleBinding(preset: PresetGroup, isHdr: Bool, key: String, defaultValue: Int) -> Binding<Double> {
        Binding(
            get: { Double((isHdr ? preset.hdr[key] : preset.sdr[key]) ?? defaultValue) },
            set: { newVal in
                var copy = preset
                let intVal = Int(newVal.rounded())
                if isHdr {
                    copy.hdr[key] = intVal
                    copy.hdrPopulated = true
                } else {
                    copy.sdr[key] = intVal
                    copy.sdrPopulated = true
                }
                state.updatePreset(copy)
            }
        )
    }

    private func sharedIntBinding(preset: PresetGroup, key: String, defaultValue: Int) -> Binding<Int> {
        Binding(
            get: { preset.shared[key] ?? defaultValue },
            set: { newVal in
                var copy = preset
                copy.shared[key] = newVal
                state.updatePreset(copy)
            }
        )
    }

    private func sharedBoolBinding(preset: PresetGroup, key: String, defaultValue: Bool) -> Binding<Bool> {
        Binding(
            get: { (preset.shared[key] ?? (defaultValue ? 1 : 0)) != 0 },
            set: { newVal in
                var copy = preset
                copy.shared[key] = newVal ? 1 : 0
                state.updatePreset(copy)
            }
        )
    }

    // MARK: - Tab 2: Linkage & System

    private var systemTab: some View {
        VStack(alignment: .leading, spacing: 14) {
            GProGroupBox {
                Text("显示与按键联动")
                    .font(.system(size: 13.5, weight: .semibold))

                HStack {
                    Text("macOS 外接屏切换 SDR / HDR 时自动应用当前预设对应槽位")
                        .font(.system(size: 13))
                    Spacer()
                    Toggle("", isOn: Binding(
                        get: { Config.hdrAutoFollowPreset },
                        set: { Config.hdrAutoFollowPreset = $0; state.objectWillChange.send() }
                    ))
                    .labelsHidden()
                    .toggleStyle(.switch)
                    .controlSize(.small)
                }

                Divider().opacity(0.6)

                VStack(alignment: .leading, spacing: 6) {
                    Text("键盘音量键控制模式")
                        .font(.system(size: 13, weight: .medium))
                    GProNativePopUp(
                        selection: Binding(
                            get: { Config.volumeKeyMode },
                            set: { mode in
                                if !state.setVolumeKeyMode(mode) && mode != .off {
                                    errorMsg = "请在「系统设置 → 隐私与安全性 → 辅助功能」中授权 GProControl。"
                                } else {
                                    errorMsg = ""
                                }
                            }
                        ),
                        options: VolumeKeyMode.allCases.map { ($0, $0.displayName) }
                    )
                    .frame(maxWidth: .infinity)
                    .frame(height: 26)
                    Text("开启接管后，按住 Option 键可临时调节 Mac 系统音量。")
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)
                }
            }

            GProGroupBox {
                Text("系统与更新")
                    .font(.system(size: 13.5, weight: .semibold))

                HStack {
                    Text("登录时自动启动 GProControl")
                        .font(.system(size: 13))
                    Spacer()
                    Toggle("", isOn: Binding(
                        get: { state.launchAtLogin },
                        set: { state.setLaunchAtLogin($0) }
                    ))
                    .labelsHidden()
                    .toggleStyle(.switch)
                    .controlSize(.small)
                }

                Divider().opacity(0.6)

                HStack {
                    Text("启动时自动检查新版本（仅正式版）")
                        .font(.system(size: 13))
                    Spacer()
                    Toggle("", isOn: Binding(
                        get: { Config.autoCheckUpdates },
                        set: { Config.autoCheckUpdates = $0; state.objectWillChange.send() }
                    ))
                    .labelsHidden()
                    .toggleStyle(.switch)
                    .controlSize(.small)
                }

                Divider().opacity(0.6)

                HStack(spacing: 8) {
                    VStack(alignment: .leading, spacing: 3) {
                        Text("当前版本 v\(state.currentVersion)")
                            .font(.system(size: 13, weight: .medium))
                        if !state.updateMessage.isEmpty {
                            Text(state.updateMessage)
                                .font(.system(size: 12))
                                .foregroundStyle(state.updateStatus == .failed ? .red : .secondary)
                        }
                    }
                    Spacer()
                    if state.updateStatus == .available {
                        Button("前往下载") {
                            state.openUpdateReleasePage()
                        }
                        .buttonStyle(.borderedProminent)
                    }
                    Button(state.updateStatus == .checking ? "检查中…" : "检查更新") {
                        state.checkForUpdates(manual: true)
                    }
                    .buttonStyle(.bordered)
                    .disabled(state.updateStatus == .checking)
                }
            }
        }
    }

    // MARK: - Tab 3: TV Zone (Aligned with Windows order: ADB -> 4K UI -> Third-Party APK)

    private var tvZoneTab: some View {
        VStack(alignment: .leading, spacing: 14) {
            GProGroupBox {
                HStack {
                    Text("TV 系统 ADB 连接")
                        .font(.system(size: 13.5, weight: .semibold))
                    Spacer()
                    GProStatusPill(
                        text: state.tvAdbOnline ? "已连接" : "未检测",
                        highlighted: state.tvAdbOnline
                    )
                }
                Text("TV 专区功能通过无线 ADB 直接与显示器 Android 系统通信，需先在显示器开启「网络 ADB 调试」。")
                    .font(.system(size: 12))
                    .foregroundStyle(.secondary)
                HStack(spacing: 8) {
                    TextField("显示器 IP 或 IP:5555（如 192.168.1.100）", text: $tvAdbAddress)
                        .textFieldStyle(.roundedBorder)
                    Button(state.scanningAdb ? "扫描中..." : "扫描") {
                        state.scanAdbDevices { first in
                            if let first, tvAdbAddress.trimmingCharacters(in: .whitespaces).isEmpty {
                                tvAdbAddress = first
                            }
                        }
                    }
                    .buttonStyle(.bordered)
                    .disabled(state.scanningAdb || state.tvAdbBusy)
                    Button(state.tvAdbBusy ? "检测中..." : "检测连接") {
                        state.probeTvAdb(address: tvAdbAddress)
                    }
                    .buttonStyle(.borderedProminent)
                    .disabled(state.tvAdbBusy || tvAdbAddress.trimmingCharacters(in: .whitespaces).isEmpty)
                }
                if !state.discoveredAdb.isEmpty {
                    HStack(spacing: 8) {
                        ForEach(state.discoveredAdb, id: \.self) { addr in
                            Button("选择 \(addr)") {
                                tvAdbAddress = addr
                            }
                            .buttonStyle(.link)
                            .font(.system(size: 12))
                        }
                    }
                }
                if !state.tvAdbStatus.isEmpty {
                    Text(state.tvAdbStatus)
                        .font(.system(size: 12))
                        .foregroundStyle(state.tvAdbOnline ? .green : .secondary)
                }
            }

            // Section A: 4K UI Mode (Matches Windows order!)
            GProGroupBox {
                HStack {
                    Text("4K UI 模式")
                        .font(.system(size: 13.5, weight: .semibold))
                    Spacer()
                    Text(state.tv4kStateText)
                        .font(.system(size: 12, weight: .medium))
                        .foregroundStyle(.secondary)
                }
                Text("实验性功能：设为 3840×2160 / DPI 640，会显著增加 TV 系统负载，可能导致卡顿、黑屏或死机（需重启）。")
                    .font(.system(size: 12))
                    .foregroundStyle(.secondary)

                HStack(spacing: 8) {
                    Button("开启 4K UI") {
                        withAnimation(.easeInOut(duration: 0.14)) { pending4kAction = true }
                    }
                    .buttonStyle(.bordered)
                    .disabled(state.tvAdbBusy || tvAdbAddress.trimmingCharacters(in: .whitespaces).isEmpty)

                    Button("恢复 1080p") {
                        withAnimation(.easeInOut(duration: 0.14)) { pending4kAction = false }
                    }
                    .buttonStyle(.bordered)
                    .disabled(state.tvAdbBusy || tvAdbAddress.trimmingCharacters(in: .whitespaces).isEmpty)

                    Spacer()
                }

                if let enable4k = pending4kAction {
                    VStack(alignment: .leading, spacing: 8) {
                        Text(enable4k
                             ? "风险提示与免责声明：开启 4K UI 属于实验性修改，可能因芯片/内存负载过高导致系统卡顿、应用异常、黑屏或死机（异常时需断电重启或通过「恢复 1080p」还原）。继续操作即表示你已明确知晓风险并自行承担后果，是否继续并重启显示器？"
                             : "将把显示器系统 UI 恢复为默认 1080p 分辨率与密度，并立即重启显示器，是否继续？")
                            .font(.system(size: 12))
                            .foregroundStyle(.orange)
                        HStack(spacing: 8) {
                            Button(enable4k ? "我已知晓风险，确认开启并重启" : "确认恢复并重启") {
                                let action = enable4k
                                pending4kAction = nil
                                state.setTv4kMode(address: tvAdbAddress, enable: action)
                            }
                            .buttonStyle(.borderedProminent)
                            .tint(.orange)
                            Button("取消") {
                                pending4kAction = nil
                            }
                            .buttonStyle(.bordered)
                            Spacer()
                        }
                    }
                    .padding(10)
                    .background(
                        RoundedRectangle(cornerRadius: 8, style: .continuous)
                            .fill(Color.orange.opacity(0.10))
                    )
                    .overlay(
                        RoundedRectangle(cornerRadius: 8, style: .continuous)
                            .strokeBorder(Color.orange.opacity(0.4), lineWidth: 0.7)
                    )
                }

                if !state.tv4kStatus.isEmpty {
                    Text(state.tv4kStatus)
                        .font(.system(size: 12))
                        .foregroundStyle(state.tv4kStatusIsError ? .red : .secondary)
                }
            }

            // Section B: Third-Party APK Install (Matches Windows order!)
            GProGroupBox {
                Text("安装第三方 TV 应用（APK）")
                    .font(.system(size: 13.5, weight: .semibold))
                VStack(spacing: 8) {
                    Image(systemName: isDropTargeted ? "arrow.down.circle.fill" : "arrow.down.doc")
                        .font(.system(size: 24))
                        .foregroundStyle(isDropTargeted ? Color.accentColor : .secondary)
                    Text(isDropTargeted ? "松开即可通过 ADB 安装此 APK" : "将 .apk 文件拖拽到此处，或点击下方按钮选择安装包")
                        .font(.system(size: 12.5, weight: .medium))
                        .foregroundStyle(isDropTargeted ? Color.accentColor : .primary)
                    Button("选择 .apk 文件...") {
                        pickApkFile()
                    }
                    .buttonStyle(.bordered)
                    .disabled(state.tvAdbBusy)
                }
                .frame(maxWidth: .infinity)
                .padding(.vertical, 14)
                .background(
                    RoundedRectangle(cornerRadius: 8, style: .continuous)
                        .fill(isDropTargeted ? Color.accentColor.opacity(0.12) : GProTheme.subtleFill)
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 8, style: .continuous)
                        .strokeBorder(
                            isDropTargeted ? Color.accentColor : GProTheme.hairlineBorder,
                            style: StrokeStyle(lineWidth: isDropTargeted ? 1.5 : 1, dash: [5, 4])
                        )
                )
                .onDrop(of: [.fileURL], isTargeted: $isDropTargeted) { providers in
                    handleApkDrop(providers)
                }

                if !state.tvApkStatus.isEmpty {
                    Text(state.tvApkStatus)
                        .font(.system(size: 12))
                        .foregroundStyle(state.tvApkStatusIsError ? .red : .green)
                }
            }

            // Section C: Far-Field Microphone Streaming (Independent Module)
            micZoneCard
        }
        .onAppear {
            state.refreshMicOutputDevices()
            micHkMod = Int(Config.micStreamHotkeyMod)
            micHkVk = Int(Config.micStreamHotkeyVk)
        }
    }

    private var micZoneCard: some View {
        GProGroupBox {
            HStack(spacing: 8) {
                Text("显示器远场麦克风")
                    .font(.system(size: 13.5, weight: .semibold))
                Text("独立模块")
                    .font(.system(size: 11, weight: .medium))
                    .foregroundStyle(.secondary)
                    .padding(.horizontal, 6)
                    .padding(.vertical, 2)
                    .background(Capsule().fill(GProTheme.subtleFill))
                Spacer()
                Toggle("", isOn: Binding(
                    get: { state.micEnabled },
                    set: { enabled in
                        state.setMicEnabled(enabled)
                        if enabled { state.refreshMicOutputDevices() }
                    }
                ))
                .labelsHidden()
                .toggleStyle(.switch)
            }

            Text("将显示器内置 4 麦阵列以虚拟麦克风接入本机。需先在显示器伴侣 App 手动开启「麦克风推流」总开关；关闭本开关即彻底断联，零后台占用。")
                .font(.system(size: 12))
                .foregroundStyle(.secondary)

            if state.micEnabled {
                Divider().opacity(0.45)

                // Row 1: Live status + dynamic Takeover/Retry + Mute
                HStack(spacing: 8) {
                    Text("状态：\(state.micStatus)")
                        .font(.system(size: 12))
                        .foregroundStyle(state.micStreaming && !state.micMuted ? .green : .secondary)
                        .frame(maxWidth: .infinity, alignment: .leading)

                    if state.micBusy {
                        Button("接管麦克风") {
                            state.forceTakeoverMic()
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.small)
                    } else if state.micRetryPaused {
                        Button("重试") {
                            state.retryMic()
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.small)
                    }

                    Button(state.micMuted ? "开麦" : "静音") {
                        state.toggleMicMute()
                    }
                    .buttonStyle(.borderedProminent)
                    .controlSize(.small)
                    .disabled(state.micBusy || state.micCalibrating)
                }

                // Row 2: Software gain (0..+48 dB) + 3-second calibration
                HStack(spacing: 8) {
                    Text("软件增益")
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)
                    Slider(
                        value: Binding(
                            get: { Double(state.micGainDb) },
                            set: { state.setMicGainDb(Int($0.rounded())) }
                        ),
                        in: 0...48,
                        step: 1
                    )
                    .help("已内置软限幅防爆音；增益过高会同步放大环境底噪，建议优先使用「3 秒校准」")
                    Text("+\(state.micGainDb) dB")
                        .font(.system(size: 12).monospacedDigit())
                        .foregroundStyle(.secondary)
                        .frame(width: 48, alignment: .trailing)
                    Button(state.micCalibrating ? "校准中…" : "3 秒校准") {
                        state.startMicCalibration()
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)
                    .disabled(state.micBusy || state.micCalibrating)
                }

                if !state.micCalibMessage.isEmpty {
                    Text(state.micCalibMessage)
                        .font(.system(size: 11.5))
                        .foregroundStyle(.secondary)
                }

                // Row 3: Virtual cable picker (auto-match + all CoreAudio devices) + Refresh + Download
                HStack(spacing: 8) {
                    Text("虚拟声卡")
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)
                    Picker("", selection: Binding(
                        get: { state.micDevice },
                        set: { state.setMicDevice($0) }
                    )) {
                        Text("自动匹配虚拟声卡").tag("")
                        let names = state.micOutputDevices.map(\.name)
                        if !state.micDevice.isEmpty
                            && !names.contains(where: { $0.caseInsensitiveCompare(state.micDevice) == .orderedSame }) {
                            Text("\(state.micDevice)（当前未连接）").tag(state.micDevice)
                        }
                        ForEach(state.micOutputDevices) { dev in
                            Text(dev.isVirtual ? "\(dev.name)（虚拟声卡）" : "\(dev.name)（实体设备，慎选）")
                                .tag(dev.name)
                        }
                    }
                    .labelsHidden()
                    .frame(maxWidth: .infinity)

                    Button("刷新") {
                        state.refreshMicOutputDevices()
                    }
                    .buttonStyle(.bordered)
                    .controlSize(.small)

                    if let url = URL(string: "https://existential.audio/blackhole/") {
                        Button("下载 BlackHole") {
                            NSWorkspace.shared.open(url)
                        }
                        .buttonStyle(.bordered)
                        .controlSize(.small)
                    }
                }

                // Row 4: Optional global mute hotkey (left) + Pin to quick panel (right)
                HStack(spacing: 8) {
                    Text("静音快捷键")
                        .font(.system(size: 12))
                        .foregroundStyle(.secondary)
                    Picker("", selection: $micHkMod) {
                        ForEach(PresetHotkeyHelper.modifierOptions, id: \.0) { opt in
                            Text(opt.1).tag(opt.0)
                        }
                    }
                    .labelsHidden()
                    .frame(width: 135)
                    .onChange(of: micHkMod) { newVal in
                        let vk = newVal == 0 ? 0 : micHkVk
                        if newVal == 0 { micHkVk = 0 }
                        state.setMicHotkey(modifiers: UInt32(max(0, newVal)), vk: UInt32(max(0, vk)))
                    }

                    Picker("", selection: $micHkVk) {
                        ForEach(PresetHotkeyHelper.keyOptions, id: \.0) { opt in
                            Text(opt.1).tag(opt.0)
                        }
                    }
                    .labelsHidden()
                    .frame(width: 68)
                    .disabled(micHkMod == 0)
                    .onChange(of: micHkVk) { newVal in
                        state.setMicHotkey(modifiers: UInt32(max(0, micHkMod)), vk: UInt32(max(0, newVal)))
                    }

                    Spacer()

                    Toggle("固定到快捷页", isOn: Binding(
                        get: { state.micPinQuick },
                        set: { state.setMicPinQuick($0) }
                    ))
                    .toggleStyle(.checkbox)
                    .font(.system(size: 12))
                }

                // Row 5: Virtual cable readiness status + detailed usage/privacy note
                let matchedDev = MicDeviceDiscovery.matchVirtualCable(in: state.micOutputDevices, preferredName: state.micDevice)
                Text(matchedDev != nil
                     ? "虚拟声卡：已就绪（\(matchedDev!.name)）"
                     : "虚拟声卡：未检测到（请安装任意虚拟声卡驱动，如 BlackHole 2ch，然后点击「刷新」）")
                    .font(.system(size: 12))
                    .foregroundStyle(matchedDev != nil ? Color.secondary : Color.orange)

                Text("使用方式：本软件会将音频输出至所选虚拟声卡（推荐使用开源 BlackHole 2ch，也支持 Loopback / VB-Cable 等任意虚拟声卡）；请在会议/语音软件的麦克风输入中选择对应的虚拟麦克风（如「BlackHole 2ch」）。已内置软限幅防爆音（增益过高会放大环境底噪，建议优先使用「3 秒校准」）；建议仅在可信局域网内使用。")
                    .font(.system(size: 11))
                    .foregroundStyle(.secondary)
            }
        }
    }

    // MARK: - Helpers

    private func pickApkFile() {
        let panel = NSOpenPanel()
        if let apkType = UTType(filenameExtension: "apk") {
            panel.allowedContentTypes = [apkType]
        }
        panel.allowsMultipleSelection = false
        panel.canChooseDirectories = false
        guard panel.runModal() == .OK, let url = panel.url else { return }
        state.installThirdPartyApk(address: tvAdbAddress, fileURL: url)
    }

    private func handleApkDrop(_ providers: [NSItemProvider]) -> Bool {
        guard let provider = providers.first(where: { $0.hasItemConformingToTypeIdentifier(UTType.fileURL.identifier) }) else {
            return false
        }
        provider.loadItem(forTypeIdentifier: UTType.fileURL.identifier, options: nil) { item, _ in
            var resolvedURL: URL?
            if let data = item as? Data {
                resolvedURL = URL(dataRepresentation: data, relativeTo: nil)
            } else if let url = item as? URL {
                resolvedURL = url
            }
            guard let url = resolvedURL else { return }
            DispatchQueue.main.async {
                state.installThirdPartyApk(address: tvAdbAddress, fileURL: url)
            }
        }
        return true
    }

    private func presetOptionBinding(
        id: String,
        keyPath: WritableKeyPath<PresetOptions, Bool>,
        fallback: Bool
    ) -> Binding<Bool> {
        Binding(
            get: { state.presets.first(where: { $0.id == id })?.options[keyPath: keyPath] ?? fallback },
            set: { newValue in
                guard var opts = state.presets.first(where: { $0.id == id })?.options else { return }
                opts[keyPath: keyPath] = newValue
                state.updatePresetOptions(id: id, options: opts)
            }
        )
    }

    private func showPresetFeedback(_ message: String, isError: Bool = false, isWarning: Bool = false) {
        presetFeedback = message
        presetFeedbackIsError = isError
        presetFeedbackIsWarning = isWarning
    }

    private func formatImportMessage(_ res: PresetImportResult) -> String {
        var msg = "已导入 \(res.importedIds.count) 条预设"
        if res.importedNames.count == 1 {
            msg += "「\(res.importedNames[0])」"
        }
        if res.modelMismatch || res.osMismatch {
            let modelLabel: String
            if res.unknownSourceModel {
                modelLabel = "未知新款机型"
            } else if res.sourceModel != .auto {
                modelLabel = res.sourceModel.displayName
            } else {
                modelLabel = ""
            }
            let osLabel = res.sourceOsMajor > 0 ? "OS\(res.sourceOsMajor)" : ""
            if !modelLabel.isEmpty && !osLabel.isEmpty {
                msg += "（来源：\(modelLabel) · \(osLabel)）"
            } else if !modelLabel.isEmpty {
                msg += "（来源机型：\(modelLabel)）"
            } else if !osLabel.isEmpty {
                msg += "（来源系统：\(osLabel)）"
            }
        }
        if res.droppedUnsupportedKeys > 0 {
            msg += "，已自动跳过 \(res.droppedUnsupportedKeys) 项当前机型不支持的参数"
        }
        return msg + "。"
    }

    private func copyShareCode(for preset: PresetGroup) {
        guard let text = state.exportShareText(id: preset.id), !text.isEmpty else {
            showPresetFeedback("生成分享码失败。", isError: true)
            return
        }
        let pb = NSPasteboard.general
        pb.clearContents()
        pb.setString(text, forType: .string)
        showPresetFeedback("已复制「\(preset.name)」分享码（\(text.count) 字），可直接粘贴到评论区或群聊。")
    }

    private func importShareCode() {
        let res = state.importPresetFromShareCode(shareCodeInput)
        guard res.ok else {
            showPresetFeedback(res.error, isError: true)
            return
        }
        if let firstId = res.importedIds.first { selectedPresetId = firstId }
        shareCodeInput = ""
        showShareImport = false
        showPresetFeedback(formatImportMessage(res), isWarning: res.modelMismatch || res.osMismatch || res.droppedUnsupportedKeys > 0)
    }

    private func exportPresetsFile() {
        let panel = NSSavePanel()
        panel.allowedContentTypes = [.json]
        panel.nameFieldStringValue = "gpro-presets.json"
        panel.canCreateDirectories = true
        guard panel.runModal() == .OK, let url = panel.url else { return }
        let json = state.exportPresetsJson()
        do {
            try Data(json.utf8).write(to: url, options: .atomic)
            showPresetFeedback("已导出 \(state.presets.count) 条预设至：\(url.lastPathComponent)")
        } catch {
            showPresetFeedback("写入导出文件失败：\(error.localizedDescription)", isError: true)
        }
    }

    private func importPresetsFile() {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [.json]
        panel.allowsMultipleSelection = false
        panel.canChooseDirectories = false
        guard panel.runModal() == .OK, let url = panel.url else { return }
        do {
            let attrs = try FileManager.default.attributesOfItem(atPath: url.path)
            if let size = attrs[.size] as? NSNumber, size.intValue > 1_048_576 {
                showPresetFeedback("文件过大（上限 1 MB），请选择有效的预设 JSON 文件。", isError: true)
                return
            }
            let data = try Data(contentsOf: url)
            guard let text = String(data: data, encoding: .utf8) else {
                showPresetFeedback("预设文件不是有效的 UTF-8 文本。", isError: true)
                return
            }
            let res = state.importPresetsFromJson(text)
            guard res.ok else {
                showPresetFeedback(res.error, isError: true)
                return
            }
            if let firstId = res.importedIds.first { selectedPresetId = firstId }
            showPresetFeedback(formatImportMessage(res), isWarning: res.modelMismatch || res.osMismatch || res.droppedUnsupportedKeys > 0)
        } catch {
            showPresetFeedback("无法读取预设文件：\(error.localizedDescription)", isError: true)
        }
    }

    private func saveConnection(closeAfter: Bool) {
        errorMsg = ""
        switch mode {
        case .lan:
            guard let ep = Config.normalizeLan(lanAddress) else {
                errorMsg = "请输入有效的局域网 IPv4 地址（端口默认 27892）。"
                return
            }
            guard CompanionProtocol.Command.auth(token).encodeLine() != nil else {
                errorMsg = "Token 需为 1–113 字节且不含控制字符。"
                return
            }
            Config.lanAddress = ep
            Config.bleToken = token
            Config.connectionMode = .lan
        case .bluetooth:
            guard CompanionProtocol.Command.auth(token).encodeLine() != nil else {
                errorMsg = "Token 需为 1–113 字节且不含控制字符。"
                return
            }
            Config.bleToken = token
            Config.connectionMode = .bluetooth
        case .adb:
            guard let ep = Config.normalizeAdb(adbAddress) else {
                errorMsg = "请输入有效的 IPv4 地址，端口 1–65535。"
                return
            }
            Config.adbAddress = ep
            Config.connectionMode = .adb
        }
        state.reconnect()
        if closeAfter { onClose() }
    }
}

private struct PresetListRow: View {
    let preset: PresetGroup
    let selected: Bool
    let isActive: Bool
    let action: () -> Void
    @State private var isHovered = false

    var body: some View {
        Button(action: action) {
            HStack(spacing: 8) {
                Image(systemName: GProPresetIcons.sfSymbol(for: preset))
                    .font(.system(size: 13, weight: .semibold))
                    .foregroundStyle(selected ? Color.white : .secondary)
                    .frame(width: 18)
                Text(preset.name)
                    .font(.system(size: 13, weight: selected ? .semibold : .regular))
                    .foregroundStyle(selected ? Color.white : .primary)
                    .lineLimit(1)
                let hkText = PresetHotkeyHelper.formatDisplay(preset.hotkey)
                if !hkText.isEmpty {
                    Text(hkText)
                        .font(.system(size: 11, weight: .medium).monospaced())
                        .foregroundStyle(selected ? Color.white.opacity(0.85) : .secondary)
                        .padding(.horizontal, 6)
                        .padding(.vertical, 1.5)
                        .background(
                            RoundedRectangle(cornerRadius: 4, style: .continuous)
                                .fill(selected ? Color.white.opacity(0.18) : Color.primary.opacity(0.06))
                        )
                }
                Spacer(minLength: 4)
                if isActive {
                    Text("当前")
                        .font(.system(size: 11, weight: .medium))
                        .foregroundStyle(selected ? Color.white : Color.accentColor)
                        .padding(.horizontal, 6)
                        .padding(.vertical, 2)
                        .background(Capsule().fill(selected ? Color.white.opacity(0.22) : Color.accentColor.opacity(0.14)))
                }
            }
            .padding(.horizontal, 10)
            .padding(.vertical, 7)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(
                RoundedRectangle(cornerRadius: 7, style: .continuous)
                    .fill(selected ? Color.accentColor : (isHovered ? GProTheme.subtleHoverFill : Color.clear))
            )
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { isHovered = $0 }
    }
}
