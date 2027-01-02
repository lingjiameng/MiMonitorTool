import AppKit
import Foundation
import ServiceManagement

@MainActor
final class AppState: ObservableObject {
    @Published var monitor = MonitorState()
    @Published var online = false
    @Published var adbMissing = false
    @Published var configured = false
    @Published var mode: ConnectionMode = Config.connectionMode
    @Published var transportStatus: TransportStatus = .stopped

    @Published var detectedModel: MonitorModel = .auto
    @Published var effectiveModel: MonitorModel = .auto
    @Published var capabilities = MonitorCapabilities()
    @Published var monitorName = "小米显示器"
    @Published var detectedModelDetail = "自动识别中..."
    @Published var displayWidth = 0
    @Published var displayHeight = 0
    @Published var displayRefreshHz = 0

    @Published var presets: [PresetGroup] = []
    @Published var activePresetId: String = ""

    @Published var discoveredLan: [DiscoveredLanDevice] = []
    @Published var scanningLan = false
    @Published var discoveredAdb: [String] = []
    @Published var scanningAdb = false
    @Published var installingCompanion = false
    @Published var installStatus = ""

    @Published var updateStatus: UpdateCheckStatus = .idle
    @Published var latestVersion = ""
    @Published var updateUrl = UpdateChecker.releasesPageURL.absoluteString
    @Published var updateMessage = ""
    @Published var updateBannerVisible = false
    @Published var settingsOpenNonce = 0
    @Published var settingsInitialTab = 0
    @Published var canRestoreSnapshot = false

    @Published var tvAdbBusy = false
    @Published var tvAdbOnline = false
    @Published var tvAdbStatus = ""
    @Published var tv4kStateText = "当前：未检测"
    @Published var tv4kEnabled: Bool? = nil
    @Published var tv4kStatus = ""
    @Published var tv4kStatusIsError = false
    @Published var tvApkStatus = ""
    @Published var tvApkStatusIsError = false

    // Independent far-field microphone streaming state
    @Published var micEnabled = Config.micStreamEnabled
    @Published var micStreaming = false
    @Published var micMuted = Config.micStreamMuted
    @Published var micBusy = false
    @Published var micRetryPaused = false
    @Published var micPinQuick = Config.micStreamPinQuick
    @Published var micGainDb = MicAudioDSP.gainPercentToDb(Config.micStreamGainPercent)
    @Published var micDevice = Config.micStreamDevice
    @Published var micStatus = "已关闭"
    @Published var micCalibrating = false
    @Published var micCalibMessage = ""
    @Published var micOutputDevices: [MicOutputDevice] = []

    var currentVersion: String {
        if let v = Bundle.main.infoDictionary?["CFBundleShortVersionString"] as? String, !v.isEmpty {
            return v
        }
        return "0.0.0"
    }

    var buildVersionLabel: String {
        if let c = Bundle.main.infoDictionary?["GProBuildCommit"] as? String, !c.isEmpty {
            return "v\(currentVersion) (\(c))"
        }
        return "v\(currentVersion)"
    }

    private let lanClient = LanClient()
    private let bleClient = BleClient()
    private var micClient: MicClient?
    private let presetStore = PresetStore()
    private let hotkeyManager = PresetHotkeyManager()
    private let volumeInterceptor = VolumeKeyInterceptor()
    private var volumeAccelerator = VolumeStepAccelerator()
    private let hud = VolumeHUD()

    private var androidModelId = ""
    private var androidProductModel = ""
    private var androidMarketName = ""
    private var edidProductCode = ""
    private var edidFriendlyName = ""
    private var lastHostHdr: Bool?
    private var pollTimer: Timer?
    private var hdrTimer: Timer?
    private var volumeDebounceWork: DispatchWorkItem?
    private var backlightDebounceWork: DispatchWorkItem?
    private var paramDebounceWork: [String: DispatchWorkItem] = [:]
    private var jarsDeployed = false
    private var adbRefreshInFlight = false
    private var updateCheckInFlight = false
    private var presetsAreUnsavedDefaults = false
    private var prePresetSnapshot: (payload: [String: Int], isHdr: Bool)?

    init() {
        pollHostDisplay()
        updateResolvedModel()

        let presetsURL = Config.presetsFileURL()
        let existed = FileManager.default.fileExists(atPath: presetsURL.path)
        let loadedFromDisk = presetStore.load(from: presetsURL, model: effectiveModel)
        if !loadedFromDisk && !existed {
            if effectiveModel != .auto {
                presetStore.save(to: presetsURL)
            } else {
                presetsAreUnsavedDefaults = true
            }
        }
        presets = presetStore.presets
        activePresetId = presetStore.activePresetId

        hotkeyManager.onTrigger = { [weak self] presetId in
            Task { @MainActor in
                guard let self else { return }
                if presetId == "__toggle_mic_mute__" {
                    self.toggleMicMute()
                    return
                }
                guard self.online else {
                    self.hud.show(title: "无法切换预设", subtitle: "显示器未连接")
                    return
                }
                self.applyPreset(id: presetId)
            }
        }
        syncHotkeys()

        lanClient.onStatus = { [weak self] status in
            Task { @MainActor in self?.handleTransportStatus(status, isLan: true) }
        }
        lanClient.onState = { [weak self] resp in
            Task { @MainActor in self?.applyCompanionResponse(resp) }
        }

        bleClient.onStatus = { [weak self] status in
            Task { @MainActor in self?.handleTransportStatus(status, isLan: false) }
        }
        bleClient.onRememberPeripheral = { uuid in
            Config.blePeripheralUUID = uuid
        }
        bleClient.onState = { [weak self] resp in
            Task { @MainActor in self?.applyCompanionResponse(resp) }
        }

        volumeInterceptor.shouldCapture = { [weak self] in
            guard let self else { return false }
            return Config.volumeKeyMode != .off && self.online
        }
        volumeInterceptor.captureMode = { Config.volumeKeyMode }
        volumeInterceptor.onAction = { [weak self] action in
            Task { @MainActor in self?.handleVolumeKey(action) }
        }
        if Config.volumeKeyMode != .off {
            _ = volumeInterceptor.start()
        }

        reconnect()

        let pt = Timer.scheduledTimer(withTimeInterval: 10, repeats: true) { [weak self] _ in
            Task { @MainActor in self?.refresh(full: false) }
        }
        pt.tolerance = 2.0
        pollTimer = pt

        let ht = Timer.scheduledTimer(withTimeInterval: 2.0, repeats: true) { [weak self] _ in
            Task { @MainActor in self?.pollHostDisplay() }
        }
        ht.tolerance = 0.5
        hdrTimer = ht

        if Config.autoCheckUpdates {
            Task { @MainActor [weak self] in
                try? await Task.sleep(nanoseconds: 6_000_000_000)
                guard let self, Config.autoCheckUpdates else { return }
                self.checkForUpdates(manual: false)
            }
        }

        NotificationCenter.default.addObserver(
            forName: NSApplication.willTerminateNotification,
            object: nil,
            queue: .main
        ) { [weak self] _ in
            Task { @MainActor in self?.stopMicClient() }
        }
    }

    var statusSummary: String {
        switch mode {
        case .lan: return transportStatus.label(isLan: true)
        case .bluetooth: return transportStatus.label(isLan: false)
        case .adb:
            if adbMissing { return "未找到 adb" }
            if !configured { return "未配置显示器 IP" }
            return online ? "ADB 已连接" : "ADB 未连接"
        }
    }

    var launchAtLogin: Bool {
        SMAppService.mainApp.status == .enabled
    }

    func setLaunchAtLogin(_ enabled: Bool) {
        do {
            if enabled { try SMAppService.mainApp.register() }
            else { try SMAppService.mainApp.unregister() }
            objectWillChange.send()
        } catch {}
    }

    @discardableResult
    func setVolumeKeyMode(_ newMode: VolumeKeyMode) -> Bool {
        if newMode != .off {
            let ok = volumeInterceptor.start()
            Config.volumeKeyMode = ok ? newMode : .off
            objectWillChange.send()
            return ok
        } else {
            volumeInterceptor.stop()
            Config.volumeKeyMode = .off
            objectWillChange.send()
            return true
        }
    }

    func reloadSettings() {
        updateResolvedModel()
        pollHostDisplay()
        syncMicClient()
        syncHotkeys()
    }

    func reconnect() {
        lanClient.stop()
        bleClient.stop()
        mode = Config.connectionMode
        online = false
        adbMissing = false

        switch mode {
        case .lan:
            if let endpoint = Config.lanAddress, !Config.bleToken.isEmpty {
                configured = true
                lanClient.start(endpoint: endpoint, token: Config.bleToken)
            } else {
                configured = false
                transportStatus = .stopped
            }
        case .bluetooth:
            if !Config.bleToken.isEmpty {
                configured = true
                bleClient.start(token: Config.bleToken, preferredID: Config.blePeripheralUUID)
            } else {
                configured = false
                transportStatus = .stopped
            }
        case .adb:
            jarsDeployed = false
            configured = Config.adbAddress != nil
            if configured {
                refresh(full: true)
            } else {
                adbMissing = false
            }
        }
        syncMicClient()
        syncHotkeys()
    }

    func refresh(full: Bool) {
        switch mode {
        case .lan:
            guard lanClient.status == .ready else { return }
            lanClient.send(full ? .fullState : .state) { [weak self] resp in
                Task { @MainActor in
                    if let resp, resp.ok { self?.applyCompanionResponse(resp) }
                }
            }
        case .bluetooth:
            guard bleClient.status == .ready else { return }
            bleClient.send(full ? .fullState : .state) { [weak self] resp in
                Task { @MainActor in
                    if let resp, resp.ok { self?.applyCompanionResponse(resp) }
                }
            }
        case .adb:
            guard configured, !adbRefreshInFlight else { return }
            adbRefreshInFlight = true
            let needDeploy = !jarsDeployed
            let baseState = monitor
            DispatchQueue.global(qos: .userInitiated).async { [weak self] in
                guard Adb.binary() != nil else {
                    DispatchQueue.main.async {
                        guard let self else { return }
                        self.adbRefreshInFlight = false
                        guard self.mode == .adb else { return }
                        if !self.adbMissing { self.adbMissing = true }
                        if self.online { self.online = false }
                    }
                    return
                }
                guard Adb.connect() else {
                    DispatchQueue.main.async {
                        guard let self else { return }
                        self.adbRefreshInFlight = false
                        guard self.mode == .adb else { return }
                        if self.adbMissing { self.adbMissing = false }
                        if self.online { self.online = false }
                    }
                    return
                }
                let deployedOk = needDeploy ? Device.deployJars() : true
                let queried = Device.quickQueryAdb(merging: baseState)
                DispatchQueue.main.async {
                    guard let self else { return }
                    self.adbRefreshInFlight = false
                    guard self.mode == .adb else { return }
                    if self.adbMissing { self.adbMissing = false }
                    if needDeploy && deployedOk { self.jarsDeployed = true }
                    if let queried {
                        if !self.online { self.online = true }
                        var next = self.monitor
                        if queried.state.source != baseState.source { next.source = queried.state.source }
                        if queried.state.pictureMode != baseState.pictureMode { next.pictureMode = queried.state.pictureMode }
                        if queried.state.localDimming != baseState.localDimming { next.localDimming = queried.state.localDimming }
                        if queried.state.osMajor != baseState.osMajor { next.osMajor = queried.state.osMajor }
                        if self.volumeDebounceWork == nil && queried.state.volume != baseState.volume {
                            next.volume = queried.state.volume
                        }
                        if self.backlightDebounceWork == nil && queried.state.backlight != baseState.backlight {
                            next.backlight = queried.state.backlight
                        }
                        if self.monitor != next { self.monitor = next }
                        if !queried.marketName.isEmpty && queried.marketName != self.androidMarketName {
                            self.androidMarketName = queried.marketName
                            self.updateResolvedModel()
                        }
                    } else {
                        if self.online { self.online = false }
                    }
                }
            }
        }
    }

    private func handleTransportStatus(_ status: TransportStatus, isLan: Bool) {
        guard (isLan && mode == .lan) || (!isLan && mode == .bluetooth) else { return }
        if transportStatus != status { transportStatus = status }
        let nowOnline = (status == .ready)
        if online != nowOnline { online = nowOnline }
        if status == .ready {
            refresh(full: true)
        }
    }

    private func applyCompanionResponse(_ resp: CompanionProtocol.Response) {
        var next = monitor
        resp.apply(to: &next)
        next.hostHdr = monitor.hostHdr
        if volumeDebounceWork != nil { next.volume = monitor.volume }
        if backlightDebounceWork != nil { next.backlight = monitor.backlight }
        if monitor != next { monitor = next }

        var identityChanged = false
        if let pm = resp.productModel, !pm.isEmpty, pm != androidProductModel { androidProductModel = pm; identityChanged = true }
        if let mn = resp.marketName, !mn.isEmpty, mn != androidMarketName { androidMarketName = mn; identityChanged = true }
        if let mid = resp.modelId, !mid.isEmpty, mid != androidModelId { androidModelId = mid; identityChanged = true }
        if identityChanged { updateResolvedModel() }
    }

    private func updateResolvedModel() {
        let detected = MonitorModel.detect(
            reportedModelId: androidModelId,
            androidMarketName: androidMarketName,
            edidProductCode: edidProductCode,
            edidFriendlyName: edidFriendlyName
        )
        let overrideModel = Config.monitorModelOverride
        let effective = (overrideModel != .auto) ? overrideModel : detected

        if detectedModel != detected { detectedModel = detected }
        if effectiveModel != effective { effectiveModel = effective }
        if presetsAreUnsavedDefaults && effectiveModel != .auto {
            presetStore.loadDefaults(for: effectiveModel)
            presets = presetStore.presets
            activePresetId = presetStore.activePresetId
            presetStore.save(to: Config.presetsFileURL())
            presetsAreUnsavedDefaults = false
        }
        let newCaps = effective.capabilities
        if capabilities != newCaps { capabilities = newCaps }

        let newName: String
        if overrideModel != .auto {
            newName = overrideModel.displayName
        } else if detected != .auto {
            newName = detected.displayName
        } else if !edidFriendlyName.isEmpty {
            newName = edidFriendlyName
        } else if !edidProductCode.isEmpty {
            newName = edidProductCode
        } else {
            newName = "小米显示器"
        }
        if monitorName != newName { monitorName = newName }

        var detail = detected != .auto ? detected.displayName : "未识别到已知机型（默认全功能）"
        var tags: [String] = []
        if !edidProductCode.isEmpty { tags.append("EDID: \(edidProductCode)") }
        if !androidProductModel.isEmpty { tags.append("设备: \(androidProductModel)") }
        if !tags.isEmpty { detail += "（\(tags.joined(separator: " · "))）" }
        if detectedModelDetail != detail { detectedModelDetail = detail }
    }

    func pollHostDisplay() {
        let snap = DisplayDetector.queryTargetDisplay()
        let edidChanged = (edidProductCode != snap.edidProductCode || edidFriendlyName != snap.friendlyName)
        edidProductCode = snap.edidProductCode
        edidFriendlyName = snap.friendlyName
        if displayWidth != snap.pixelWidth { displayWidth = snap.pixelWidth }
        if displayHeight != snap.pixelHeight { displayHeight = snap.pixelHeight }
        if displayRefreshHz != snap.refreshHz { displayRefreshHz = snap.refreshHz }
        if edidChanged { updateResolvedModel() }

        guard let hdr = snap.hdrEnabled else {
            lastHostHdr = nil
            if monitor.hostHdr { monitor.hostHdr = false }
            return
        }
        let changed = (lastHostHdr != nil && lastHostHdr != hdr)
        lastHostHdr = hdr
        if monitor.hostHdr != hdr { monitor.hostHdr = hdr }

        if changed && online && !monitor.screenOff && Config.hdrAutoFollowPreset,
           let preset = presetStore.find(id: activePresetId) {
            let payload = preset.composePictureSlotPayload(isHdr: hdr, model: effectiveModel)
            if !payload.isEmpty {
                applyPresetPayload(payload, presetName: preset.name, isHdr: hdr, showHud: true)
            }
        }
    }

    // MARK: - Controls

    private func sendCompanion(_ cmd: CompanionProtocol.Command, onReply: ((CompanionProtocol.Response?) -> Void)? = nil) {
        let handler: (CompanionProtocol.Response?) -> Void = { [weak self] resp in
            Task { @MainActor in
                if let resp, resp.ok { self?.applyCompanionResponse(resp) }
                onReply?(resp)
            }
        }
        switch mode {
        case .lan: lanClient.send(cmd, completion: handler)
        case .bluetooth: bleClient.send(cmd, completion: handler)
        case .adb: break
        }
    }

    func switchSource(_ id: Int) {
        monitor.source = id
        if mode == .adb {
            DispatchQueue.global(qos: .userInitiated).async { _ = Device.switchSourceAdb(id) }
        } else {
            sendCompanion(.source(id))
        }
    }

    func setBacklight(_ value: Int) {
        let v = max(1, min(100, value))
        monitor.backlight = v
        backlightDebounceWork?.cancel()
        let work = DispatchWorkItem { [weak self] in
            guard let self else { return }
            self.backlightDebounceWork = nil
            if self.mode == .adb {
                DispatchQueue.global(qos: .userInitiated).async { _ = Device.setBacklightAdb(v) }
            } else {
                self.sendCompanion(.backlight(v))
            }
        }
        backlightDebounceWork = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.08, execute: work)
    }

    func setVolume(_ value: Int, showHud: Bool = false) {
        let v = max(0, min(100, value))
        monitor.volume = v
        if v > 0 { monitor.muted = false }
        if showHud {
            hud.show(title: "\(monitorName) · 音量", subtitle: "\(v)%", progress: Double(v) / 100.0, muted: false)
        }
        volumeDebounceWork?.cancel()
        let work = DispatchWorkItem { [weak self] in
            guard let self else { return }
            self.volumeDebounceWork = nil
            if self.mode == .adb {
                DispatchQueue.global(qos: .userInitiated).async { _ = Device.setVolumeAdb(v) }
            } else {
                self.sendCompanion(.volume(v))
            }
        }
        volumeDebounceWork = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.08, execute: work)
    }

    func toggleMute(showHud: Bool = false) {
        monitor.muted.toggle()
        if showHud {
            hud.show(
                title: "\(monitorName) · 音量",
                subtitle: monitor.muted ? "已静音" : "\(monitor.volume)%",
                progress: Double(monitor.volume) / 100.0,
                muted: monitor.muted
            )
        }
        if mode == .adb {
            DispatchQueue.global(qos: .userInitiated).async { _ = Device.toggleMuteAdb() }
        } else {
            sendCompanion(.mute)
        }
    }

    private func handleVolumeKey(_ action: VolumeKeyAction) {
        switch action.key {
        case .mute:
            volumeAccelerator.reset()
            toggleMute(showHud: true)
        case .up:
            let step = volumeAccelerator.nextStep(direction: 1, isRepeat: action.isRepeat)
            setVolume(monitor.volume + step, showHud: true)
        case .down:
            let step = volumeAccelerator.nextStep(direction: -1, isRepeat: action.isRepeat)
            setVolume(monitor.volume - step, showHud: true)
        }
    }

    func setParam(_ key: String, value: Int) {
        if mode == .adb && !Device.adbSupportedParamKeys.contains(key) {
            return
        }
        switch key {
        case "picture_mode": monitor.pictureMode = value
        case "local_dimming": monitor.localDimming = value
        case "color_temp": monitor.colorTemp = value
        case "gamut": monitor.gamut = value
        case "response_time": monitor.responseTime = value
        case "memc": monitor.memc = value
        case "hdr_tone_mapping": monitor.hdrToneMapping = value
        case "light_sensor": monitor.lightSensor = value
        case "dynamic_definition": monitor.dynamicDefinition = value
        case "black_level": monitor.blackLevel = value
        case "contrast": monitor.contrast = value
        case "saturation": monitor.saturation = value
        case "hue": monitor.hue = value
        case "sharpness": monitor.sharpness = value
        case "freesync": monitor.freesync = value
        case "mode_320": monitor.mode320 = value
        case "crosshair": monitor.crosshair = value
        case "dynamic_crosshair": monitor.dynamicCrosshair = value
        case "sniper_scope": monitor.sniperScope = value
        case "sniper_night": monitor.sniperNight = value
        case "fps_counter": monitor.fpsCounter = value
        case "fps_counter_legacy": monitor.fpsCounterLegacy = value
        case "stopwatch": monitor.stopwatch = value
        case "game_timer": monitor.gameTimer = value
        case "black_stretch": monitor.blackStretch = value
        case "sound_output": monitor.soundOutput = value
        default: break
        }

        let debouncedKeys: Set<String> = ["black_level", "contrast", "saturation", "hue", "sharpness"]
        let schedulePostRefresh: () -> Void = { [weak self] in
            guard let self else { return }
            if key == "picture_mode" {
                DispatchQueue.main.asyncAfter(deadline: .now() + 0.25) { [weak self] in
                    self?.refresh(full: true)
                }
            } else if key == "freesync" || key == "mode_320" {
                DispatchQueue.main.asyncAfter(deadline: .now() + 2.5) { [weak self] in
                    self?.refresh(full: true)
                }
            }
        }
        let dispatchSend: () -> Void = { [weak self] in
            guard let self else { return }
            if self.mode == .adb {
                DispatchQueue.global(qos: .userInitiated).async {
                    let ok = Device.setParamAdb(key, value: value)
                    if ok {
                        DispatchQueue.main.async { schedulePostRefresh() }
                    }
                }
            } else {
                self.sendCompanion(.set(key, value)) { reply in
                    if reply?.ok == true { schedulePostRefresh() }
                }
            }
        }
        if debouncedKeys.contains(key) {
            paramDebounceWork[key]?.cancel()
            let work = DispatchWorkItem(block: dispatchSend)
            paramDebounceWork[key] = work
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.08, execute: work)
        } else {
            dispatchSend()
        }
    }

    func setColorGains(r: Int, g: Int, b: Int) {
        monitor.colorTemp = 3
        monitor.redGain = r
        monitor.greenGain = g
        monitor.blueGain = b
        if mode != .adb {
            paramDebounceWork["color_gains"]?.cancel()
            let work = DispatchWorkItem { [weak self] in
                self?.sendCompanion(.colorGains(r, g, b))
            }
            paramDebounceWork["color_gains"] = work
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.08, execute: work)
        }
    }

    func setScreenLight(mode lm: Int, brightness: Int, temp: Int, color: Int) {
        monitor.lightMode = lm
        monitor.lightBrightness = brightness
        monitor.lightTemp = temp
        monitor.lightColor = color
        if mode != .adb {
            paramDebounceWork["screen_light"]?.cancel()
            let work = DispatchWorkItem { [weak self] in
                self?.sendCompanion(.light(lm, brightness, temp, color))
            }
            paramDebounceWork["screen_light"] = work
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.08, execute: work)
        }
    }

    func setBackLight(mode blm: Int, color: Int) {
        let m = max(0, min(5, blm))
        let c = max(0, min(11, color))
        monitor.backLightMode = m
        monitor.backLightColor = c
        if mode == .adb {
            DispatchQueue.global(qos: .userInitiated).async { _ = Device.setBackLightAdb(mode: m, color: c) }
        } else {
            sendCompanion(.atmos(m, c))
        }
    }

    func sendRemoteKey(_ keycode: String) {
        if mode == .adb {
            DispatchQueue.global(qos: .userInitiated).async { _ = Device.sendKeyAdb(keycode) }
        } else {
            sendCompanion(.key(keycode))
        }
    }

    func resetPictureMode() {
        if mode != .adb {
            sendCompanion(.resetPic) { [weak self] _ in
                self?.refresh(full: true)
            }
        }
    }

    // MARK: - Presets

    func applyPreset(id: String) {
        guard let preset = presetStore.find(id: id) else { return }
        let isHdr = monitor.effectiveHdr
        if online {
            var snap = PresetStore.capturePictureSlot(from: monitor, isHdr: isHdr, model: effectiveModel)
            let shared = PresetStore.captureShared(from: monitor, model: effectiveModel)
            for (k, v) in shared {
                let group = PresetSchema.keyOptionGroup(k)
                if group != "picture" && preset.options.isEnabled(group: group) {
                    snap[k] = v
                }
            }
            if !snap.isEmpty {
                prePresetSnapshot = (payload: snap, isHdr: isHdr)
                canRestoreSnapshot = true
            }
        }
        presetStore.activePresetId = id
        activePresetId = id
        presetsAreUnsavedDefaults = false
        presetStore.save(to: Config.presetsFileURL())

        let payload = preset.composePayload(isHdr: isHdr, model: effectiveModel)

        var linkPayload: [String: Int] = [:]
        var remainingPayload: [String: Int] = [:]
        var willChangeLink = false
        for (k, v) in payload {
            if k == "source" || k == "mode_320" || k == "freesync" {
                linkPayload[k] = v
                let differs = !monitor.fullStateLoaded
                    || (k == "source" && v != monitor.source)
                    || (k == "mode_320" && v != monitor.mode320)
                    || (k == "freesync" && v != monitor.freesync)
                if differs { willChangeLink = true }
            } else {
                remainingPayload[k] = v
            }
        }

        if willChangeLink && !remainingPayload.isEmpty && mode != .adb,
           let linkJson = PresetStore.encodePayloadJson(linkPayload) {
            hud.show(title: "预设组 · \(preset.name)", subtitle: "正在切换刷新率/同步模式，随后应用画面参数…")
            sendCompanion(.preset(linkJson)) { [weak self] _ in
                DispatchQueue.main.asyncAfter(deadline: .now() + 2.2) { [weak self] in
                    self?.applyPresetPayload(remainingPayload, presetName: preset.name, isHdr: isHdr, showHud: true)
                }
            }
            return
        }

        applyPresetPayload(payload, presetName: preset.name, isHdr: isHdr, showHud: true)
    }

    func restorePrePresetSnapshot() {
        guard let snap = prePresetSnapshot, online else { return }
        prePresetSnapshot = nil
        canRestoreSnapshot = false
        applyPresetPayload(snap.payload, presetName: "切换前状态", isHdr: snap.isHdr, showHud: true)
    }

    private func applyPresetPayload(_ payload: [String: Int], presetName: String, isHdr: Bool, showHud: Bool) {
        guard !payload.isEmpty else { return }
        let slotLabel = isHdr ? "HDR" : "SDR"
        if mode == .adb {
            let orderedKeys = [
                "source", "picture_mode",
                "backlight", "black_level", "contrast", "saturation", "hue", "sharpness",
                "local_dimming", "hdr_tone_mapping", "black_stretch",
                "crosshair", "fps_counter", "fps_counter_legacy",
                "back_light_mode", "sound_output", "volume",
            ]
            DispatchQueue.global(qos: .userInitiated).async { [weak self] in
                var handledKeys = Set<String>()
                var applied = 0
                var failed = 0
                for key in orderedKeys {
                    guard let val = payload[key] else { continue }
                    handledKeys.insert(key)
                    if key == "source" {
                        if Device.switchSourceAdb(val) { applied += 1 } else { failed += 1 }
                    } else if key == "back_light_mode" {
                        let color = payload["back_light_color"] ?? 0
                        handledKeys.insert("back_light_color")
                        if Device.setBackLightAdb(mode: val, color: color) { applied += 1 } else { failed += 1 }
                    } else {
                        if Device.setParamAdb(key, value: val) { applied += 1 } else { failed += 1 }
                        if key == "picture_mode" {
                            Thread.sleep(forTimeInterval: 0.12)
                        }
                    }
                }
                let skipped = payload.keys.filter { !handledKeys.contains($0) }.count
                DispatchQueue.main.async {
                    guard let self else { return }
                    if showHud {
                        if failed == 0 && skipped == 0 {
                            self.hud.show(title: "已应用预设：\(presetName)", subtitle: slotLabel)
                        } else if applied == 0 {
                            self.hud.show(title: "预设未生效：\(presetName)", subtitle: "纯 ADB 不支持或执行失败")
                        } else {
                            var notes: [String] = [slotLabel]
                            if skipped > 0 { notes.append("跳过 \(skipped) 项（需伴侣模式）") }
                            if failed > 0 { notes.append("\(failed) 项失败") }
                            self.hud.show(title: "预设部分应用：\(presetName)", subtitle: notes.joined(separator: " · "))
                        }
                    }
                    self.refresh(full: true)
                }
            }
        } else if let json = PresetStore.encodePayloadJson(payload) {
            sendCompanion(.preset(json)) { [weak self] reply in
                guard let self else { return }
                guard let reply else {
                    if showHud {
                        self.hud.show(title: "预设应用失败：\(presetName)", subtitle: "未收到显示器响应")
                    }
                    return
                }
                if reply.ok {
                    if showHud {
                        if reply.failed.isEmpty {
                            self.hud.show(title: "已应用预设：\(presetName)", subtitle: slotLabel)
                        } else {
                            self.hud.show(
                                title: "预设部分生效：\(presetName)",
                                subtitle: "\(slotLabel) · \(reply.failed.count) 项未生效"
                            )
                        }
                    }
                    self.refresh(full: true)
                } else if showHud {
                    let reason = reply.error ?? "not_applied"
                    self.hud.show(title: "预设应用失败：\(presetName)", subtitle: reason)
                }
            }
        }
    }

    @discardableResult
    func captureCurrentAsPreset(name: String, options: PresetOptions = PresetOptions()) -> PresetGroup {
        let created = presetStore.captureNew(name: name, from: monitor, options: options, model: effectiveModel)
        presets = presetStore.presets
        activePresetId = presetStore.activePresetId
        presetsAreUnsavedDefaults = false
        presetStore.save(to: Config.presetsFileURL())
        return created
    }

    @discardableResult
    func overwritePresetSlot(id: String) -> Bool {
        guard online, presetStore.overwriteSlot(id: id, from: monitor, model: effectiveModel) else { return false }
        presets = presetStore.presets
        presetsAreUnsavedDefaults = false
        presetStore.save(to: Config.presetsFileURL())
        return true
    }

    @discardableResult
    func clonePreset(id: String) -> PresetGroup? {
        guard let copy = presetStore.clone(id: id) else { return nil }
        presets = presetStore.presets
        presetsAreUnsavedDefaults = false
        presetStore.save(to: Config.presetsFileURL())
        return copy
    }

    func movePreset(id: String, offset: Int) {
        guard presetStore.move(id: id, offset: offset) else { return }
        presets = presetStore.presets
        presetsAreUnsavedDefaults = false
        presetStore.save(to: Config.presetsFileURL())
    }

    func updatePreset(_ preset: PresetGroup) {
        guard presetStore.update(preset) else { return }
        presets = presetStore.presets
        presetsAreUnsavedDefaults = false
        presetStore.save(to: Config.presetsFileURL())
        syncHotkeys()
    }

    func updatePresetOptions(id: String, options: PresetOptions) {
        guard presetStore.updateOptions(id: id, options: options) else { return }
        presets = presetStore.presets
        presetsAreUnsavedDefaults = false
        presetStore.save(to: Config.presetsFileURL())
    }

    func exportPresetsJson() -> String {
        presetStore.exportPresetsToJson(sourceModel: effectiveModel, sourceOsMajor: monitor.osMajor)
    }

    func exportShareCode(id: String) -> String? {
        presetStore.exportShareCode(id: id, sourceModel: effectiveModel, sourceOsMajor: monitor.osMajor)
    }

    func exportShareText(id: String) -> String? {
        presetStore.exportShareText(id: id, sourceModel: effectiveModel, sourceOsMajor: monitor.osMajor)
    }

    func importPresetsFromJson(_ json: String) -> PresetImportResult {
        let result = presetStore.importFromJson(json, targetModel: effectiveModel, targetOsMajor: monitor.osMajor)
        if result.ok {
            presets = presetStore.presets
            activePresetId = presetStore.activePresetId
            presetsAreUnsavedDefaults = false
            presetStore.save(to: Config.presetsFileURL())
            syncHotkeys()
        }
        return result
    }

    func importPresetFromShareCode(_ text: String) -> PresetImportResult {
        let result = presetStore.importFromShareCode(text, targetModel: effectiveModel, targetOsMajor: monitor.osMajor)
        if result.ok {
            presets = presetStore.presets
            activePresetId = presetStore.activePresetId
            presetsAreUnsavedDefaults = false
            presetStore.save(to: Config.presetsFileURL())
            syncHotkeys()
        }
        return result
    }

    func deletePreset(id: String) {
        presetStore.delete(id: id)
        presets = presetStore.presets
        activePresetId = presetStore.activePresetId
        presetsAreUnsavedDefaults = false
        presetStore.save(to: Config.presetsFileURL())
        syncHotkeys()
    }

    // MARK: - Independent Far-Field Microphone Streaming (L2/L3)

    func syncHotkeys() {
        var extra: [(id: String, binding: HotkeyBinding)] = []
        if Config.micStreamEnabled {
            let mod = Config.micStreamHotkeyMod
            let vk = Config.micStreamHotkeyVk
            if mod != 0 && vk != 0 {
                extra.append(("__toggle_mic_mute__", HotkeyBinding(modifiers: mod, vk: vk)))
            }
        }
        hotkeyManager.sync(presets: presets, extra: extra)
    }

    func refreshMicOutputDevices() {
        micOutputDevices = MicDeviceDiscovery.listOutputDevices()
    }

    func setMicEnabled(_ enabled: Bool) {
        Config.micStreamEnabled = enabled
        micEnabled = enabled
        syncMicClient()
        syncHotkeys()
    }

    func setMicPinQuick(_ pin: Bool) {
        Config.micStreamPinQuick = pin
        micPinQuick = pin
    }

    func setMicGainDb(_ db: Int) {
        let clamped = min(max(db, 0), MicAudioDSP.maxGainDb)
        let pct = MicAudioDSP.gainDbToPercent(clamped)
        Config.micStreamGainPercent = pct
        micGainDb = clamped
        micClient?.setGain(Float(pct) / 100.0)
    }

    func setMicDevice(_ name: String) {
        Config.micStreamDevice = name
        micDevice = Config.micStreamDevice
        syncMicClient()
    }

    func setMicHotkey(modifiers: UInt32, vk: UInt32) {
        Config.micStreamHotkeyMod = modifiers
        Config.micStreamHotkeyVk = vk
        syncHotkeys()
    }

    func toggleMicMute() {
        guard Config.micStreamEnabled else { return }
        let nextMuted = !Config.micStreamMuted
        Config.micStreamMuted = nextMuted
        micMuted = nextMuted
        micClient?.setMuted(nextMuted)
        if nextMuted {
            hud.show(title: "显示器麦克风 · 已静音", subtitle: "电视端已停止录音，按快捷键可随时开麦", icon: "mic.slash.fill")
        } else {
            hud.show(title: "显示器麦克风 · 已开麦", subtitle: "正在恢复显示器麦克风收音", icon: "mic.fill")
        }
    }

    func forceTakeoverMic() {
        guard Config.micStreamEnabled, let client = micClient else { return }
        micBusy = false
        micRetryPaused = false
        micStatus = "正在接管显示器麦克风..."
        client.forceTakeover()
    }

    func retryMic() {
        guard Config.micStreamEnabled, let client = micClient else { return }
        micBusy = false
        micRetryPaused = false
        micStatus = "正在连接显示器麦克风..."
        client.retry()
    }

    func startMicCalibration() {
        guard Config.micStreamEnabled, let client = micClient else { return }
        if Config.micStreamMuted {
            Config.micStreamMuted = false
            micMuted = false
        }
        micCalibrating = true
        micCalibMessage = "校准中（3 秒）：请按平时坐姿正常说一句话…"
        client.startCalibration()
    }

    func stopMicClient() {
        micClient?.stop()
        micClient = nil
    }

    func syncMicClient() {
        let enabled = Config.micStreamEnabled
        micEnabled = enabled
        micMuted = Config.micStreamMuted
        micPinQuick = Config.micStreamPinQuick
        micGainDb = MicAudioDSP.gainPercentToDb(Config.micStreamGainPercent)
        micDevice = Config.micStreamDevice

        if !enabled {
            if let client = micClient {
                client.stop()
                micClient = nil
            }
            micStatus = "已关闭"
            micStreaming = false
            micBusy = false
            micRetryPaused = false
            micCalibrating = false
            micCalibMessage = ""
            return
        }

        if micClient == nil {
            let client = MicClient()
            client.onStatus = { [weak self] info in
                Task { @MainActor in
                    guard let self else { return }
                    self.micStatus = info.text
                    self.micStreaming = info.streaming
                    self.micBusy = info.busy
                    self.micRetryPaused = info.retryPaused
                }
            }
            client.onCalibration = { [weak self] res in
                Task { @MainActor in
                    guard let self else { return }
                    self.micCalibrating = false
                    self.micCalibMessage = res.message
                    if res.ok {
                        self.setMicGainDb(res.recommendedDb)
                    }
                }
            }
            micClient = client
        }

        let hostPort = Config.lanAddress ?? ""
        let gain = Float(Config.micStreamGainPercent) / 100.0
        micClient?.configure(
            enabled: true,
            hostPort: hostPort,
            token: Config.bleToken,
            clientId: Config.micStreamClientId,
            gain: gain,
            muted: Config.micStreamMuted,
            deviceName: Config.micStreamDevice
        )
    }

    // MARK: - TV Zone (ADB Maintenance: 4K UI & Third-Party APK)

    func probeTvAdb(address raw: String) {
        guard !tvAdbBusy else { return }
        guard let target = Config.normalizeAdb(raw) else {
            tvAdbOnline = false
            tvAdbStatus = "请输入有效的显示器 IP 地址（如 192.168.1.100）"
            return
        }
        tvAdbBusy = true
        tvAdbStatus = "正在检测 ADB 连接 (\(target))..."
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            guard Adb.binary() != nil else {
                DispatchQueue.main.async {
                    guard let self else { return }
                    self.tvAdbBusy = false
                    self.tvAdbOnline = false
                    self.tvAdbStatus = "未找到 adb 工具"
                }
                return
            }
            guard Adb.connectTo(target) else {
                DispatchQueue.main.async {
                    guard let self else { return }
                    self.tvAdbBusy = false
                    self.tvAdbOnline = false
                    self.tvAdbStatus = "ADB 连接失败：请确认显示器已开启「网络 ADB 调试」且与 Mac 在同一局域网。"
                    self.tv4kEnabled = nil
                    self.tv4kStateText = "当前：未连接"
                }
                return
            }
            let wmOut = Adb.shellOn(target, "wm size", timeout: 5) ?? ""
            var is4k: Bool? = nil
            if wmOut.contains("Override size:") {
                is4k = wmOut.contains("3840x2160")
            } else if wmOut.contains("Physical size:") {
                is4k = wmOut.contains("3840x2160")
            }
            DispatchQueue.main.async {
                guard let self else { return }
                self.tvAdbBusy = false
                self.tvAdbOnline = true
                self.tvAdbStatus = "ADB 已连接（\(target)）"
                self.tv4kEnabled = is4k
                if let is4k {
                    self.tv4kStateText = is4k ? "当前：4K UI" : "当前：1080p 默认"
                } else {
                    self.tv4kStateText = "当前：未知"
                }
            }
        }
    }

    func setTv4kMode(address raw: String, enable: Bool) {
        guard !tvAdbBusy else { return }
        guard let target = Config.normalizeAdb(raw) else {
            tv4kStatus = "请先填写有效的显示器 ADB 地址。"
            tv4kStatusIsError = true
            return
        }
        tvAdbBusy = true
        tv4kStatusIsError = false
        tv4kStatus = enable ? "正在写入 4K UI 参数并重启显示器..." : "正在恢复默认 1080p UI 并重启显示器..."
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            guard Adb.connectTo(target) else {
                DispatchQueue.main.async {
                    guard let self else { return }
                    self.tvAdbBusy = false
                    self.tvAdbOnline = false
                    self.tv4kStatus = "ADB 连接失败，无法修改分辨率。"
                    self.tv4kStatusIsError = true
                }
                return
            }
            let r1 = Adb.shellOn(target, enable ? "wm size 3840x2160" : "wm size reset", timeout: 5)
            let r2 = r1 != nil ? Adb.shellOn(target, enable ? "wm density 640" : "wm density reset", timeout: 5) : nil
            if r1 != nil && r2 != nil {
                _ = Adb.shellOn(target, "reboot", timeout: 4)
            }
            DispatchQueue.main.async {
                guard let self else { return }
                self.tvAdbBusy = false
                if r1 != nil && r2 != nil {
                    self.tv4kEnabled = enable
                    self.tv4kStateText = enable ? "当前：4K UI（重启后生效）" : "当前：1080p 默认（重启后生效）"
                    self.tv4kStatus = enable
                        ? "已下发 4K UI (3840×2160 / DPI 640)，显示器正在重启..."
                        : "已恢复默认 1080p UI，显示器正在重启..."
                    self.tv4kStatusIsError = false
                } else {
                    self.tv4kStatus = "下发失败，请检查 ADB 连接状态后重试。"
                    self.tv4kStatusIsError = true
                }
            }
        }
    }

    func installThirdPartyApk(address raw: String, fileURL: URL) {
        guard !tvAdbBusy else { return }
        guard fileURL.pathExtension.lowercased() == "apk" else {
            tvApkStatus = "请选择 .apk 格式的安装包文件。"
            tvApkStatusIsError = true
            return
        }
        guard let target = Config.normalizeAdb(raw) else {
            tvApkStatus = "请先填写有效的显示器 ADB 地址。"
            tvApkStatusIsError = true
            return
        }
        let fileName = fileURL.lastPathComponent
        let path = fileURL.path
        tvAdbBusy = true
        tvApkStatusIsError = false
        tvApkStatus = "正在安装 \(fileName)..."
        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            guard Adb.connectTo(target) else {
                DispatchQueue.main.async {
                    guard let self else { return }
                    self.tvAdbBusy = false
                    self.tvAdbOnline = false
                    self.tvApkStatus = "ADB 连接失败，请确认显示器已开启「网络 ADB 调试」。"
                    self.tvApkStatusIsError = true
                }
                return
            }
            let ok = Adb.installApkOn(target, path)
            DispatchQueue.main.async {
                guard let self else { return }
                self.tvAdbBusy = false
                self.tvAdbOnline = true
                if ok {
                    self.tvApkStatus = "安装成功：\(fileName)"
                    self.tvApkStatusIsError = false
                } else {
                    self.tvApkStatus = "安装失败：\(fileName)（请检查安装包签名或显示器存储空间）"
                    self.tvApkStatusIsError = true
                }
            }
        }
    }

    // MARK: - Discovery & One-Click Companion APK Install

    func discoverLanDevices() {
        guard !scanningLan else { return }
        scanningLan = true
        LanClient.discover { [weak self] devices in
            self?.scanningLan = false
            self?.discoveredLan = devices
        }
    }

    func scanAdbDevices(onFoundFirst: ((String?) -> Void)? = nil) {
        guard !scanningAdb else { return }
        scanningAdb = true
        installStatus = "正在扫描局域网内开放 ADB (5555) 的显示器..."
        LanClient.scanAdbDevices { [weak self] devices in
            guard let self else { return }
            self.scanningAdb = false
            self.discoveredAdb = devices
            if devices.isEmpty {
                self.installStatus = "未扫描到开放 ADB (5555) 的设备，请确认显示器已开启「网络 ADB 调试」且与 Mac 在同一局域网。"
            } else {
                self.installStatus = "扫描到 \(devices.count) 台开放 ADB 的设备，可点击下方地址选择。"
            }
            onFoundFirst?(devices.first)
        }
    }

    func installCompanionApp(adbAddress raw: String) {
        guard !installingCompanion else { return }
        guard let normalizedAdb = Config.normalizeAdb(raw) else {
            installStatus = "请输入有效的显示器 IP 地址"
            return
        }
        let hostOnly = String(normalizedAdb.split(separator: ":").first ?? "")
        let token = Config.bleToken.isEmpty ? Device.generateRandomToken() : Config.bleToken
        installingCompanion = true
        installStatus = "正在准备安装..."

        DispatchQueue.global(qos: .userInitiated).async { [weak self] in
            let result = Device.installCompanionApp(adbAddress: normalizedAdb, token: token) { step in
                DispatchQueue.main.async { self?.installStatus = step }
            }
            DispatchQueue.main.async {
                guard let self else { return }
                self.installingCompanion = false
                switch result {
                case .success:
                    Config.bleToken = token
                    Config.adbAddress = normalizedAdb
                    if let lanEp = Config.normalizeLan(hostOnly) {
                        Config.lanAddress = lanEp
                    }
                    Config.connectionMode = .lan
                    self.settingsOpenNonce += 1
                    self.installStatus = "伴侣 App 已配置，正在尝试局域网连接..."
                    self.reconnect()
                case .failure(let err):
                    self.installStatus = err.localizedDescription
                }
            }
        }
    }

    func checkForUpdates(manual: Bool) {
        guard !updateCheckInFlight else { return }
        updateCheckInFlight = true
        updateStatus = .checking
        updateMessage = "正在检查更新..."

        let current = currentVersion
        Task { @MainActor [weak self] in
            let result = await UpdateChecker.fetchLatestRelease(currentVersion: current)
            guard let self else { return }
            self.updateCheckInFlight = false
            switch result {
            case .failure(let err):
                if manual {
                    self.updateStatus = .failed
                    self.updateMessage = err.localizedDescription
                } else {
                    self.updateStatus = .idle
                    self.updateMessage = ""
                }
            case .success(let release):
                if !release.draft && !release.prerelease &&
                    SemVer.isNewer(current: current, candidate: release.version) {
                    self.updateStatus = .available
                    self.latestVersion = release.version
                    self.updateUrl = release.htmlUrl
                    self.updateMessage = "发现新版本 v\(release.version)"
                    self.updateBannerVisible = manual || (Config.ignoredUpdateVersion != release.version)
                } else {
                    self.updateStatus = .upToDate
                    self.latestVersion = release.version
                    self.updateUrl = UpdateChecker.releasesPageURL.absoluteString
                    self.updateMessage = "当前已是最新版本"
                    self.updateBannerVisible = false
                }
            }
        }
    }

    func ignoreAvailableUpdate() {
        if !latestVersion.isEmpty {
            Config.ignoredUpdateVersion = latestVersion
        }
        updateBannerVisible = false
    }

    func openUpdateReleasePage() {
        let target = URL(string: updateUrl) ?? UpdateChecker.releasesPageURL
        NSWorkspace.shared.open(target)
    }
}
