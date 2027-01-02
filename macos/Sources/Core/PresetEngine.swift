import Foundation

enum SystemHdrAction: String, Codable, CaseIterable, Identifiable {
    case unchanged = "unchanged"
    case forceSdr = "sdr"
    case forceHdr = "hdr"

    var id: String { rawValue }
    var label: String {
        switch self {
        case .unchanged: return "保持不变"
        case .forceSdr: return "关闭系统 HDR（切回 SDR）"
        case .forceHdr: return "开启系统 HDR"
        }
    }
}

struct PresetOptions: Codable, Equatable {
    var picture: Bool = true
    var displaySync: Bool = false
    var gameTools: Bool = false
    var screenLight: Bool = false
    var audio: Bool = false
    var inputSource: Bool = false

    enum CodingKeys: String, CodingKey {
        case picture, displaySync, gameTools, screenLight, audio, inputSource
    }

    init(
        picture: Bool = true,
        displaySync: Bool = false,
        gameTools: Bool = false,
        screenLight: Bool = false,
        audio: Bool = false,
        inputSource: Bool = false
    ) {
        self.picture = picture
        self.displaySync = displaySync
        self.gameTools = gameTools
        self.screenLight = screenLight
        self.audio = audio
        self.inputSource = inputSource
    }

    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        picture = try c.decodeIfPresent(Bool.self, forKey: .picture) ?? true
        displaySync = try c.decodeIfPresent(Bool.self, forKey: .displaySync) ?? false
        gameTools = try c.decodeIfPresent(Bool.self, forKey: .gameTools) ?? false
        screenLight = try c.decodeIfPresent(Bool.self, forKey: .screenLight) ?? false
        audio = try c.decodeIfPresent(Bool.self, forKey: .audio) ?? false
        inputSource = try c.decodeIfPresent(Bool.self, forKey: .inputSource) ?? false
    }

    func isEnabled(group: String) -> Bool {
        switch group {
        case "picture": return picture
        case "display_sync": return displaySync
        case "game_tools": return gameTools
        case "screen_light": return screenLight
        case "audio": return audio
        case "input_source": return inputSource
        default: return true
        }
    }

    var summaryText: String {
        var parts: [String] = []
        if picture { parts.append("画面") }
        if displaySync { parts.append("同步") }
        if gameTools { parts.append("游戏") }
        if screenLight { parts.append("灯光") }
        if audio { parts.append("音频") }
        if inputSource { parts.append("信号源") }
        return parts.isEmpty ? "未勾选分组" : parts.joined(separator: "·")
    }
}

struct HotkeyBinding: Codable, Equatable {
    var modifiers: UInt32 = 0
    var vk: UInt32 = 0

    enum CodingKeys: String, CodingKey {
        case modifiers, vk
    }

    init(modifiers: UInt32 = 0, vk: UInt32 = 0) {
        self.modifiers = modifiers
        self.vk = vk
    }

    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        modifiers = try c.decodeIfPresent(UInt32.self, forKey: .modifiers) ?? 0
        vk = try c.decodeIfPresent(UInt32.self, forKey: .vk) ?? 0
    }
}

struct ShareCodeMetadata: Equatable {
    var sourceModel: MonitorModel = .auto
    var sourceOsMajor: Int = 0
    var unknownSourceModel: Bool = false
}

struct PresetImportResult: Equatable {
    var ok: Bool = false
    var error: String = ""
    var importedIds: [String] = []
    var importedNames: [String] = []
    var sourceModel: MonitorModel = .auto
    var sourceOsMajor: Int = 0
    var modelMismatch: Bool = false
    var osMismatch: Bool = false
    var unknownSourceModel: Bool = false
    var droppedUnsupportedKeys: Int = 0
}

enum PresetSchema {
    static let validColorTemps: Set<Int> = [0, 1, 2, 3, 4, 5, 8]
    static let validSniperScopes: Set<Int> = [0, 1, 3, 5, 7, 10]
    static let validGameTimers: Set<Int> = [0, 60, 300, 1800, 3600]
    static let validSoundOutputs: Set<Int> = [0, 5, 8]

    static func keyOptionGroup(_ key: String) -> String {
        switch key {
        case "source":
            return "input_source"
        case "freesync", "mode_320":
            return "display_sync"
        case "crosshair", "dynamic_crosshair", "sniper_scope", "sniper_night",
             "fps_counter", "fps_counter_legacy", "black_stretch", "stopwatch", "game_timer":
            return "game_tools"
        case "light_mode", "light_brightness", "light_temp", "light_color",
             "back_light_mode", "back_light_color":
            return "screen_light"
        case "sound_output", "volume", "muted":
            return "audio"
        default:
            return "picture"
        }
    }

    static func isPictureKey(_ key: String) -> Bool {
        keyOptionGroup(key) == "picture"
    }

    static func systemHdrString(fromInt value: Int) -> String {
        switch value {
        case 1: return "sdr"
        case 2: return "hdr"
        default: return "unchanged"
        }
    }

    static func systemHdrInt(fromString value: String) -> Int {
        switch value {
        case "sdr": return 1
        case "hdr": return 2
        default: return 0
        }
    }

    static func primaryPictureMode(_ mode: Int) -> Int? {
        if mode == 14 || mode == 18 || (mode >= 69 && mode <= 73) || (mode >= 30 && mode <= 34) {
            return 14
        }
        if MonitorMappings.isGamePictureMode(mode) {
            return 10
        }
        if mode == 9 || mode == 17 {
            return 9
        }
        return nil
    }

    static func resolveTargetPictureMode(_ mode: Int, isHdr: Bool) -> Int {
        guard let primary = primaryPictureMode(mode) else { return mode }
        if isHdr {
            if MonitorMappings.isHdrPictureMode(mode) { return mode }
            if primary == 14 { return 18 }
            if primary == 10 { return 16 }
            if primary == 9 { return 17 }
        } else {
            if !MonitorMappings.isHdrPictureMode(mode) { return mode }
            return primary
        }
        return mode
    }

    private static func clamp(_ value: Int, _ low: Int, _ high: Int) -> Int {
        min(max(value, low), high)
    }

    static func sanitizeValue(key: String, value: Int) -> Int? {
        switch key {
        case "picture_mode":
            return (0...76).contains(value) ? value : nil
        case "light_sensor", "dynamic_definition", "freesync", "mode_320",
             "dynamic_crosshair", "sniper_night", "fps_counter_legacy", "stopwatch", "muted":
            return clamp(value, 0, 1)
        case "backlight":
            return clamp(value, 1, 100)
        case "black_level", "contrast", "saturation", "hue", "sharpness", "volume":
            return clamp(value, 0, 100)
        case "color_temp":
            return validColorTemps.contains(value) ? value : nil
        case "red_gain", "green_gain", "blue_gain":
            return clamp(value, 524, 1524)
        case "local_dimming", "hdr_tone_mapping", "black_stretch":
            return clamp(value, 0, 3)
        case "memc", "light_mode", "light_color":
            return clamp(value, 0, 4)
        case "response_time":
            return clamp(value, 1, 3)
        case "gamut":
            return clamp(value, 0, 7)
        case "source":
            return SourceItem.isValid(value) ? value : nil
        case "crosshair", "back_light_mode":
            return clamp(value, 0, 5)
        case "sniper_scope":
            return validSniperScopes.contains(value) ? value : nil
        case "fps_counter", "light_temp":
            return clamp(value, 0, 2)
        case "game_timer":
            return validGameTimers.contains(value) ? value : nil
        case "light_brightness":
            return clamp(value, 0, 14)
        case "back_light_color":
            return clamp(value, 0, 11)
        case "sound_output":
            return validSoundOutputs.contains(value) ? value : nil
        default:
            return nil
        }
    }

    static func isKeySupported(key: String, value: Int, model: MonitorModel) -> Bool {
        if model == .auto { return true }
        let caps = model.capabilities
        switch key {
        case "dynamic_definition": return caps.hasDynamicDefinition
        case "black_stretch": return caps.hasBlackStretch
        case "game_timer": return caps.hasGameTimer
        case "stopwatch": return caps.hasStopwatch
        case "fps_counter": return !caps.fpsBinaryOnly
        case "fps_counter_legacy": return caps.fpsBinaryOnly
        case "light_mode", "light_brightness", "light_temp", "light_color":
            return !caps.hasBackRgbLight
        case "back_light_mode", "back_light_color":
            return caps.hasBackRgbLight
        case "source":
            return value == 30 ? caps.hasUsbC : true
        case "sound_output":
            return value == 8 ? caps.hasEarc : true
        default:
            return true
        }
    }

    static func inferOptions(sdr: [String: Int], hdr: [String: Int], shared: [String: Int]) -> PresetOptions {
        var opts = PresetOptions(
            picture: !sdr.isEmpty || !hdr.isEmpty,
            displaySync: false,
            gameTools: false,
            screenLight: false,
            audio: false,
            inputSource: false
        )
        for key in shared.keys {
            switch keyOptionGroup(key) {
            case "display_sync": opts.displaySync = true
            case "game_tools": opts.gameTools = true
            case "screen_light": opts.screenLight = true
            case "audio": opts.audio = true
            case "input_source": opts.inputSource = true
            default: break
            }
        }
        if !opts.picture && !opts.displaySync && !opts.gameTools &&
            !opts.screenLight && !opts.audio && !opts.inputSource {
            opts.picture = true
        }
        return opts
    }

    static func sanitizePictureSlot(_ src: [String: Int], isHdr: Bool, sourceModel: MonitorModel = .auto) -> [String: Int] {
        var dst: [String: Int] = [:]
        for (k, v) in src where isPictureKey(k) {
            if let clamped = sanitizeValue(key: k, value: v),
               isKeySupported(key: k, value: clamped, model: sourceModel) {
                dst[k] = clamped
            }
        }
        if !isHdr {
            dst.removeValue(forKey: "hdr_tone_mapping")
        }
        if dst["color_temp"] != 3 {
            dst.removeValue(forKey: "red_gain")
            dst.removeValue(forKey: "green_gain")
            dst.removeValue(forKey: "blue_gain")
        }
        return dst
    }

    static func defaultPictureSlotValues(model: MonitorModel, isHdr: Bool) -> [String: Int] {
        var out: [String: Int] = [
            "picture_mode": isHdr ? 18 : 14,
            "light_sensor": 0,
            "backlight": isHdr ? 80 : 50,
            "black_level": 50,
            "contrast": 50,
            "saturation": 50,
            "hue": 50,
            "sharpness": 0,
            "color_temp": 1,
            "local_dimming": isHdr ? 2 : 0,
            "memc": 0,
            "response_time": 2,
            "gamut": 0,
        ]
        if isHdr {
            out["hdr_tone_mapping"] = 0
        }
        if model != .auto && model.capabilities.hasDynamicDefinition {
            out["dynamic_definition"] = 0
        }
        return out
    }

    static func defaultSharedValues(model: MonitorModel, options: PresetOptions) -> [String: Int] {
        var out: [String: Int] = [:]
        if options.displaySync {
            out["freesync"] = 0
            out["mode_320"] = 0
        }
        if options.gameTools {
            out["crosshair"] = 0
            out["dynamic_crosshair"] = 0
            out["sniper_scope"] = 0
            out["sniper_night"] = 0
            if model != .auto {
                let caps = model.capabilities
                if !caps.fpsBinaryOnly { out["fps_counter"] = 0 }
                if caps.fpsBinaryOnly { out["fps_counter_legacy"] = 0 }
                if caps.hasGameTimer { out["game_timer"] = 0 }
                if caps.hasBlackStretch { out["black_stretch"] = 0 }
                if caps.hasStopwatch { out["stopwatch"] = 0 }
            }
        }
        if options.screenLight && model != .auto {
            if model.capabilities.hasBackRgbLight {
                out["back_light_mode"] = 0
            } else {
                out["light_mode"] = 4
            }
        }
        if options.audio {
            out["sound_output"] = 0
            out["volume"] = 20
            out["muted"] = 0
        }
        if options.inputSource {
            out["source"] = 29
        }
        return out
    }

    static func pruneInactiveSharedSubkeys(_ shared: inout [String: Int]) {
        if let lm = shared["light_mode"] {
            if lm != 0 && lm != 2 { shared.removeValue(forKey: "light_brightness") }
            if lm != 0 { shared.removeValue(forKey: "light_temp") }
            if lm != 2 { shared.removeValue(forKey: "light_color") }
        } else {
            shared.removeValue(forKey: "light_brightness")
            shared.removeValue(forKey: "light_temp")
            shared.removeValue(forKey: "light_color")
        }

        if let blm = shared["back_light_mode"] {
            if blm != 1 && blm != 2 { shared.removeValue(forKey: "back_light_color") }
        } else {
            shared.removeValue(forKey: "back_light_color")
        }
    }

    static func sanitizeForExport(_ preset: PresetGroup, sourceModel: MonitorModel = .auto) -> PresetGroup {
        var out = preset
        out.id = ""
        out.hotkey = nil
        out.showInQuickPanel = nil
        out.sdrPopulated = nil
        out.hdrPopulated = nil

        if out.options.picture {
            out.sdr = sanitizePictureSlot(out.sdr, isHdr: false, sourceModel: sourceModel)
            out.hdr = sanitizePictureSlot(out.hdr, isHdr: true, sourceModel: sourceModel)
        } else {
            out.sdr = [:]
            out.hdr = [:]
        }

        var sharedClean: [String: Int] = [:]
        for (k, v) in out.shared {
            let group = keyOptionGroup(k)
            guard group != "picture", out.options.isEnabled(group: group) else { continue }
            if let clamped = sanitizeValue(key: k, value: v),
               isKeySupported(key: k, value: clamped, model: sourceModel) {
                sharedClean[k] = clamped
            }
        }
        pruneInactiveSharedSubkeys(&sharedClean)
        out.shared = sharedClean
        return out
    }
}

private struct AnyCodingKey: CodingKey {
    var stringValue: String
    var intValue: Int? { nil }
    init?(stringValue: String) { self.stringValue = stringValue }
    init?(intValue: Int) { return nil }
}

private func decodeLossyIntMap<K: CodingKey>(from container: KeyedDecodingContainer<K>, forKey key: K) -> [String: Int] {
    guard let nested = try? container.nestedContainer(keyedBy: AnyCodingKey.self, forKey: key) else {
        return [:]
    }
    var result: [String: Int] = [:]
    for k in nested.allKeys {
        if let v = try? nested.decode(Int.self, forKey: k) {
            result[k.stringValue] = v
        } else if let b = try? nested.decode(Bool.self, forKey: k) {
            result[k.stringValue] = b ? 1 : 0
        }
    }
    return result
}

struct PresetGroup: Codable, Identifiable, Equatable {
    var id: String
    var name: String
    var icon: String? = nil
    var showInQuickPanel: Bool? = nil
    var systemHdr: String = "unchanged"
    var options: PresetOptions = PresetOptions()
    var hotkey: HotkeyBinding? = nil
    var sdr: [String: Int] = [:]
    var hdr: [String: Int] = [:]
    var shared: [String: Int] = [:]
    var sdrPopulated: Bool? = nil
    var hdrPopulated: Bool? = nil

    enum CodingKeys: String, CodingKey {
        case id, name, icon, showInQuickPanel, systemHdr, options, hotkey
        case sdr, hdr, shared
        case sdrPicture, hdrPicture, sdrPopulated, hdrPopulated
    }

    init(
        id: String,
        name: String,
        icon: String? = nil,
        showInQuickPanel: Bool? = nil,
        systemHdr: String = "unchanged",
        options: PresetOptions = PresetOptions(),
        hotkey: HotkeyBinding? = nil,
        sdr: [String: Int] = [:],
        hdr: [String: Int] = [:],
        shared: [String: Int] = [:],
        sdrPopulated: Bool? = nil,
        hdrPopulated: Bool? = nil
    ) {
        self.id = id
        self.name = name
        self.icon = icon
        self.showInQuickPanel = showInQuickPanel
        self.systemHdr = systemHdr
        self.options = options
        self.hotkey = hotkey
        self.sdr = sdr
        self.hdr = hdr
        self.shared = shared
        self.sdrPopulated = sdrPopulated
        self.hdrPopulated = hdrPopulated
    }

    init(from decoder: Decoder) throws {
        let c = try decoder.container(keyedBy: CodingKeys.self)
        id = try c.decodeIfPresent(String.self, forKey: .id) ?? ""
        name = try c.decodeIfPresent(String.self, forKey: .name) ?? "导入预设"
        icon = try c.decodeIfPresent(String.self, forKey: .icon)
        showInQuickPanel = try c.decodeIfPresent(Bool.self, forKey: .showInQuickPanel)

        if let strHdr = try? c.decode(String.self, forKey: .systemHdr) {
            systemHdr = SystemHdrAction(rawValue: strHdr)?.rawValue ?? "unchanged"
        } else if let intHdr = try? c.decode(Int.self, forKey: .systemHdr) {
            systemHdr = PresetSchema.systemHdrString(fromInt: intHdr)
        } else {
            systemHdr = "unchanged"
        }

        hotkey = try c.decodeIfPresent(HotkeyBinding.self, forKey: .hotkey)

        if c.contains(.sdr) {
            sdr = decodeLossyIntMap(from: c, forKey: .sdr)
        } else if c.contains(.sdrPicture) {
            sdr = decodeLossyIntMap(from: c, forKey: .sdrPicture)
        } else {
            sdr = [:]
        }

        if c.contains(.hdr) {
            hdr = decodeLossyIntMap(from: c, forKey: .hdr)
        } else if c.contains(.hdrPicture) {
            hdr = decodeLossyIntMap(from: c, forKey: .hdrPicture)
        } else {
            hdr = [:]
        }

        if c.contains(.shared) {
            shared = decodeLossyIntMap(from: c, forKey: .shared)
        } else {
            shared = [:]
        }

        sdrPopulated = try c.decodeIfPresent(Bool.self, forKey: .sdrPopulated)
        hdrPopulated = try c.decodeIfPresent(Bool.self, forKey: .hdrPopulated)

        if c.contains(.options), let decodedOpts = try? c.decode(PresetOptions.self, forKey: .options) {
            options = decodedOpts
        } else {
            options = PresetSchema.inferOptions(sdr: sdr, hdr: hdr, shared: shared)
        }
    }

    func encode(to encoder: Encoder) throws {
        var c = encoder.container(keyedBy: CodingKeys.self)
        if !id.isEmpty { try c.encode(id, forKey: .id) }
        try c.encode(name, forKey: .name)
        if let icon, !icon.isEmpty { try c.encode(icon, forKey: .icon) }
        if let showInQuickPanel { try c.encode(showInQuickPanel, forKey: .showInQuickPanel) }
        try c.encode(systemHdr, forKey: .systemHdr)
        try c.encode(options, forKey: .options)
        if let hotkey { try c.encode(hotkey, forKey: .hotkey) }
        try c.encode(sdr, forKey: .sdr)
        try c.encode(hdr, forKey: .hdr)
        try c.encode(shared, forKey: .shared)
    }

    var systemHdrAction: SystemHdrAction {
        get { SystemHdrAction(rawValue: systemHdr) ?? .unchanged }
        set { systemHdr = newValue.rawValue }
    }

    func composePayload(isHdr: Bool, model: MonitorModel = .auto) -> [String: Int] {
        var out: [String: Int] = [:]

        for (key, value) in shared {
            let group = PresetSchema.keyOptionGroup(key)
            if group != "picture" && options.isEnabled(group: group) {
                out[key] = value
            }
        }

        if options.picture {
            let preferred = isHdr ? hdr : sdr
            let preferredPop = (isHdr ? hdrPopulated : sdrPopulated) ?? !preferred.isEmpty
            let fallback = isHdr ? sdr : hdr
            let fallbackPop = (isHdr ? sdrPopulated : hdrPopulated) ?? !fallback.isEmpty

            if preferredPop && !preferred.isEmpty {
                for (k, v) in preferred where PresetSchema.isPictureKey(k) {
                    out[k] = (k == "picture_mode") ? PresetSchema.resolveTargetPictureMode(v, isHdr: isHdr) : v
                }
            } else if fallbackPop && !fallback.isEmpty {
                if let pm = fallback["picture_mode"] {
                    out["picture_mode"] = PresetSchema.resolveTargetPictureMode(pm, isHdr: isHdr)
                }
            }
        }

        if out["color_temp"] != 3 {
            out.removeValue(forKey: "red_gain")
            out.removeValue(forKey: "green_gain")
            out.removeValue(forKey: "blue_gain")
        }

        let effectiveMode = out["picture_mode"] ?? (isHdr ? 18 : 14)
        if !MonitorMappings.isHdrPictureMode(effectiveMode) {
            out.removeValue(forKey: "hdr_tone_mapping")
        }

        if model != .auto {
            out = out.filter { PresetSchema.isKeySupported(key: $0.key, value: $0.value, model: model) }
        }
        return out
    }

    func composePictureSlotPayload(isHdr: Bool, model: MonitorModel = .auto) -> [String: Int] {
        var picOnly = self
        picOnly.options.displaySync = false
        picOnly.options.gameTools = false
        picOnly.options.screenLight = false
        picOnly.options.audio = false
        picOnly.options.inputSource = false
        return picOnly.composePayload(isHdr: isHdr, model: model)
    }
}

enum PresetShareCodec {
    private static let keyTable: [(id: UInt8, name: String)] = [
        (1,  "picture_mode"),
        (2,  "light_sensor"),
        (3,  "backlight"),
        (4,  "black_level"),
        (5,  "contrast"),
        (6,  "saturation"),
        (7,  "hue"),
        (8,  "sharpness"),
        (9,  "color_temp"),
        (10, "red_gain"),
        (11, "green_gain"),
        (12, "blue_gain"),
        (13, "local_dimming"),
        (14, "hdr_tone_mapping"),
        (15, "dynamic_definition"),
        (16, "black_stretch"),
        (17, "memc"),
        (18, "response_time"),
        (19, "gamut"),
        (32, "source"),
        (33, "freesync"),
        (34, "mode_320"),
        (35, "crosshair"),
        (36, "dynamic_crosshair"),
        (37, "sniper_scope"),
        (38, "sniper_night"),
        (39, "fps_counter"),
        (40, "fps_counter_legacy"),
        (41, "stopwatch"),
        (42, "game_timer"),
        (43, "light_mode"),
        (44, "light_brightness"),
        (45, "light_temp"),
        (46, "light_color"),
        (47, "back_light_mode"),
        (48, "back_light_color"),
        (49, "sound_output"),
        (50, "volume"),
        (51, "muted"),
    ]

    private static let keyToId: [String: UInt8] = Dictionary(uniqueKeysWithValues: keyTable.map { ($0.name, $0.id) })
    private static let idToKey: [UInt8: String] = Dictionary(uniqueKeysWithValues: keyTable.map { ($0.id, $0.name) })
    private static let b64Alphabet: [UInt8] = Array("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_".utf8)
    private static let prefixLower: [UInt8] = Array("gprou:".utf8)

    private static func modelToCode(_ model: MonitorModel) -> UInt8 {
        switch model {
        case .redmiGPro27U_2025: return 1
        case .redmiGPro27U_2026: return 2
        case .redmiGPro32U_2026: return 3
        case .auto: return 0
        }
    }

    private static func codeToModel(_ code: UInt8) -> (model: MonitorModel, unknown: Bool) {
        switch code {
        case 0: return (.auto, false)
        case 1: return (.redmiGPro27U_2025, false)
        case 2: return (.redmiGPro27U_2026, false)
        case 3: return (.redmiGPro32U_2026, false)
        default: return (.auto, code != 255)
        }
    }

    private static func truncateUtf8Bytes(_ text: String, maxBytes: Int) -> [UInt8] {
        let bytes = Array(text.utf8)
        guard bytes.count > maxBytes else { return bytes }
        var len = maxBytes
        while len > 0 && (bytes[len] & 0xC0) == 0x80 {
            len -= 1
        }
        return Array(bytes[0..<len])
    }

    private static func crc16CcittFalse(_ bytes: [UInt8], length: Int) -> UInt16 {
        var crc: UInt16 = 0xFFFF
        for i in 0..<length {
            crc ^= UInt16(bytes[i]) << 8
            for _ in 0..<8 {
                if (crc & 0x8000) != 0 {
                    crc = (crc << 1) ^ 0x1021
                } else {
                    crc = crc << 1
                }
            }
        }
        return crc
    }

    private static func appendVarint(_ out: inout [UInt8], value: UInt32) {
        var v = value
        while v >= 0x80 {
            out.append(UInt8((v & 0x7F) | 0x80))
            v >>= 7
        }
        out.append(UInt8(v))
    }

    private static func readVarint(_ data: [UInt8], pos: inout Int, end: Int) -> UInt32? {
        var result: UInt32 = 0
        var shift: UInt32 = 0
        for _ in 0..<5 {
            guard pos < end else { return nil }
            let b = data[pos]
            pos += 1
            if shift == 28 && (b & 0xF0) != 0 { return nil }
            result |= UInt32(b & 0x7F) << shift
            if (b & 0x80) == 0 { return result }
            shift += 7
        }
        return nil
    }

    private static func base64UrlEncode(_ data: [UInt8]) -> String {
        var out: [UInt8] = []
        out.reserveCapacity((data.count * 4 + 2) / 3)
        var i = 0
        while i + 3 <= data.count {
            let triple = (UInt32(data[i]) << 16) | (UInt32(data[i + 1]) << 8) | UInt32(data[i + 2])
            out.append(b64Alphabet[Int((triple >> 18) & 0x3F)])
            out.append(b64Alphabet[Int((triple >> 12) & 0x3F)])
            out.append(b64Alphabet[Int((triple >> 6) & 0x3F)])
            out.append(b64Alphabet[Int(triple & 0x3F)])
            i += 3
        }
        let rem = data.count - i
        if rem == 1 {
            let triple = UInt32(data[i]) << 16
            out.append(b64Alphabet[Int((triple >> 18) & 0x3F)])
            out.append(b64Alphabet[Int((triple >> 12) & 0x3F)])
        } else if rem == 2 {
            let triple = (UInt32(data[i]) << 16) | (UInt32(data[i + 1]) << 8)
            out.append(b64Alphabet[Int((triple >> 18) & 0x3F)])
            out.append(b64Alphabet[Int((triple >> 12) & 0x3F)])
            out.append(b64Alphabet[Int((triple >> 6) & 0x3F)])
        }
        return String(decoding: out, as: UTF8.self)
    }

    private static func b64CharValue(_ b: UInt8) -> Int? {
        if b >= 65 && b <= 90 { return Int(b - 65) }       // A-Z
        if b >= 97 && b <= 122 { return Int(b - 97 + 26) } // a-z
        if b >= 48 && b <= 57 { return Int(b - 48 + 52) }  // 0-9
        if b == 45 { return 62 }                           // -
        if b == 95 { return 63 }                           // _
        return nil
    }

    private static func isB64UrlOrPad(_ b: UInt8) -> Bool {
        b64CharValue(b) != nil || b == 61 // '='
    }

    private static func base64UrlDecode(_ raw: [UInt8]) -> [UInt8]? {
        var bytes = raw
        while let last = bytes.last, last == 61 {
            bytes.removeLast()
        }
        guard !bytes.isEmpty, bytes.count % 4 != 1 else { return nil }
        var out: [UInt8] = []
        out.reserveCapacity((bytes.count * 3) / 4)
        var i = 0
        while i + 4 <= bytes.count {
            guard let a = b64CharValue(bytes[i]),
                  let b = b64CharValue(bytes[i + 1]),
                  let c = b64CharValue(bytes[i + 2]),
                  let d = b64CharValue(bytes[i + 3]) else { return nil }
            let triple = (UInt32(a) << 18) | (UInt32(b) << 12) | (UInt32(c) << 6) | UInt32(d)
            out.append(UInt8((triple >> 16) & 0xFF))
            out.append(UInt8((triple >> 8) & 0xFF))
            out.append(UInt8(triple & 0xFF))
            i += 4
        }
        let rem = bytes.count - i
        if rem == 2 {
            guard let a = b64CharValue(bytes[i]),
                  let b = b64CharValue(bytes[i + 1]) else { return nil }
            let triple = (UInt32(a) << 18) | (UInt32(b) << 12)
            out.append(UInt8((triple >> 16) & 0xFF))
        } else if rem == 3 {
            guard let a = b64CharValue(bytes[i]),
                  let b = b64CharValue(bytes[i + 1]),
                  let c = b64CharValue(bytes[i + 2]) else { return nil }
            let triple = (UInt32(a) << 18) | (UInt32(b) << 12) | (UInt32(c) << 6)
            out.append(UInt8((triple >> 16) & 0xFF))
            out.append(UInt8((triple >> 8) & 0xFF))
        }
        return out
    }

    private static func writeSection(_ out: inout [UInt8], map: [String: Int]) {
        var entries: [(keyId: UInt8, keyName: String, value: UInt32)] = []
        entries.reserveCapacity(map.count)
        for (k, v) in map where v >= 0 {
            let kid = keyToId[k] ?? 0xFF
            entries.append((kid, k, UInt32(v)))
        }
        entries.sort {
            if $0.keyId != $1.keyId { return $0.keyId < $1.keyId }
            return $0.keyName < $1.keyName
        }
        if entries.count > 64 { entries = Array(entries.prefix(64)) }
        out.append(UInt8(entries.count))
        for e in entries {
            out.append(e.keyId)
            if e.keyId == 0xFF {
                let keyBytes = truncateUtf8Bytes(e.keyName, maxBytes: 255)
                out.append(UInt8(keyBytes.count))
                out.append(contentsOf: keyBytes)
            }
            appendVarint(&out, value: e.value)
        }
    }

    private static func readSection(_ data: [UInt8], pos: inout Int, end: Int) -> [String: Int]? {
        guard pos < end else { return nil }
        let count = Int(data[pos])
        pos += 1
        guard count <= 64 else { return nil }
        var out: [String: Int] = [:]
        for _ in 0..<count {
            guard pos < end else { return nil }
            let keyId = data[pos]
            pos += 1
            var keyName: String?
            if keyId == 0xFF {
                guard pos < end else { return nil }
                let keyLen = Int(data[pos])
                pos += 1
                guard pos + keyLen <= end else { return nil }
                keyName = String(decoding: data[pos..<(pos + keyLen)], as: UTF8.self)
                pos += keyLen
            } else {
                keyName = idToKey[keyId]
            }
            guard let val = readVarint(data, pos: &pos, end: end) else { return nil }
            if let keyName, val <= UInt32(Int32.max) {
                out[keyName] = Int(val)
            }
        }
        return out
    }

    private enum BinaryDecodeResult {
        case ok(PresetGroup, ShareCodeMetadata)
        case corrupt
        case futureVersion
    }

    private static func decodeBinary(_ data: [UInt8]) -> BinaryDecodeResult {
        guard data.count >= 10 else { return .corrupt }
        let end = data.count - 2
        let expectedCrc = (UInt16(data[end]) << 8) | UInt16(data[end + 1])
        let actualCrc = crc16CcittFalse(data, length: end)
        guard actualCrc == expectedCrc else { return .corrupt }

        var pos = 0
        let header = data[pos]; pos += 1
        let version = (header >> 4) & 0x0F
        if version == 0 { return .corrupt }
        if version > 1 { return .futureVersion }

        let hasExt = (header & 0x08) != 0
        let sysHdr = Int(header & 0x03)
        guard sysHdr <= 2 else { return .corrupt }

        let modelCode = data[pos]; pos += 1
        let osMajor = data[pos]; pos += 1
        let optMask = data[pos]; pos += 1
        let nameLen = Int(data[pos]); pos += 1
        guard nameLen <= 60, pos + nameLen <= end else { return .corrupt }

        let nameStr = String(decoding: data[pos..<(pos + nameLen)], as: UTF8.self)
        pos += nameLen

        guard let sdrDiff = readSection(data, pos: &pos, end: end),
              let hdrDiff = readSection(data, pos: &pos, end: end),
              let sharedDiff = readSection(data, pos: &pos, end: end) else {
            return .corrupt
        }

        if hasExt {
            while pos < end {
                pos += 1 // TLV tag (unknown tags safely skipped)
                guard let extLen = readVarint(data, pos: &pos, end: end),
                      UInt64(extLen) <= UInt64(end - pos) else {
                    return .corrupt
                }
                pos += Int(extLen)
            }
        } else if pos != end {
            return .corrupt
        }

        let opts = PresetOptions(
            picture: (optMask & 0x01) != 0,
            displaySync: (optMask & 0x02) != 0,
            gameTools: (optMask & 0x04) != 0,
            screenLight: (optMask & 0x08) != 0,
            audio: (optMask & 0x10) != 0,
            inputSource: (optMask & 0x20) != 0
        )

        let (srcModel, unknownModel) = codeToModel(modelCode)
        var sdr: [String: Int] = [:]
        var hdr: [String: Int] = [:]
        if opts.picture {
            sdr = PresetSchema.defaultPictureSlotValues(model: srcModel, isHdr: false)
            for (k, v) in sdrDiff { sdr[k] = v }
            hdr = PresetSchema.defaultPictureSlotValues(model: srcModel, isHdr: true)
            for (k, v) in hdrDiff { hdr[k] = v }
        }
        var shared = PresetSchema.defaultSharedValues(model: srcModel, options: opts)
        for (k, v) in sharedDiff { shared[k] = v }

        let preset = PresetGroup(
            id: "",
            name: nameStr.isEmpty ? "导入预设" : nameStr,
            systemHdr: PresetSchema.systemHdrString(fromInt: sysHdr),
            options: opts,
            sdr: sdr,
            hdr: hdr,
            shared: shared
        )
        let meta = ShareCodeMetadata(
            sourceModel: srcModel,
            sourceOsMajor: Int(osMajor),
            unknownSourceModel: unknownModel
        )
        return .ok(preset, meta)
    }

    private static func diffFromDefaults(_ full: [String: Int], defaults: [String: Int]) -> [String: Int] {
        var diff: [String: Int] = [:]
        for (k, v) in full {
            if defaults[k] != v {
                diff[k] = v
            }
        }
        return diff
    }

    static func encode(_ preset: PresetGroup, sourceModel: MonitorModel, sourceOsMajor: Int = 0) -> String {
        let clean = PresetSchema.sanitizeForExport(preset, sourceModel: sourceModel)
        var bin: [UInt8] = []
        bin.reserveCapacity(128)

        // Byte 0: [version:4=1][hasExt:1=0][reserved:1=0][sysHdr:2]
        let sysHdr = UInt8(PresetSchema.systemHdrInt(fromString: clean.systemHdr) & 0x03)
        let header = UInt8((1 << 4) | sysHdr)
        bin.append(header)

        // Byte 1: modelCode (0..255), Byte 2: osMajor (0..255)
        bin.append(modelToCode(sourceModel))
        bin.append(UInt8(min(max(sourceOsMajor, 0), 255)))

        // Byte 3: optionsMask
        var optMask: UInt8 = 0
        if clean.options.picture { optMask |= 0x01 }
        if clean.options.displaySync { optMask |= 0x02 }
        if clean.options.gameTools { optMask |= 0x04 }
        if clean.options.screenLight { optMask |= 0x08 }
        if clean.options.audio { optMask |= 0x10 }
        if clean.options.inputSource { optMask |= 0x20 }
        bin.append(optMask)

        let nameBytes = truncateUtf8Bytes(clean.name, maxBytes: 60)
        bin.append(UInt8(nameBytes.count))
        bin.append(contentsOf: nameBytes)

        let sdrDiff = clean.options.picture
            ? diffFromDefaults(clean.sdr, defaults: PresetSchema.defaultPictureSlotValues(model: sourceModel, isHdr: false))
            : [:]
        let hdrDiff = clean.options.picture
            ? diffFromDefaults(clean.hdr, defaults: PresetSchema.defaultPictureSlotValues(model: sourceModel, isHdr: true))
            : [:]
        let sharedDiff = diffFromDefaults(clean.shared, defaults: PresetSchema.defaultSharedValues(model: sourceModel, options: clean.options))

        writeSection(&bin, map: sdrDiff)
        writeSection(&bin, map: hdrDiff)
        writeSection(&bin, map: sharedDiff)

        let crc = crc16CcittFalse(bin, length: bin.count)
        bin.append(UInt8((crc >> 8) & 0xFF))
        bin.append(UInt8(crc & 0xFF))

        return "GPROU:" + base64UrlEncode(bin)
    }

    static func formatShareText(presetName: String, shareCode: String, sourceModel: MonitorModel) -> String {
        guard !shareCode.isEmpty else { return "" }
        let singleLine = presetName
            .replacingOccurrences(of: "\r", with: " ")
            .replacingOccurrences(of: "\n", with: " ")
            .trimmingCharacters(in: .whitespacesAndNewlines)
        let cleanName = singleLine.isEmpty ? "未命名预设" : singleLine
        if sourceModel != .auto {
            return "【\(sourceModel.displayName) · \(cleanName)】 \(shareCode)"
        }
        return "【\(cleanName)】 \(shareCode)"
    }

    private static func matchesPrefix(in bytes: [UInt8], at idx: Int) -> Bool {
        let pLen = prefixLower.count
        guard idx + pLen <= bytes.count else { return false }
        for j in 0..<pLen {
            var b = bytes[idx + j]
            if b >= 65 && b <= 90 { b += 32 } // ASCII lowercase
            if b != prefixLower[j] { return false }
        }
        return true
    }

    static func decodeAll(_ text: String) -> (results: [(PresetGroup, ShareCodeMetadata)], error: String) {
        let bytes = Array(text.utf8)
        let pLen = prefixLower.count
        var results: [(PresetGroup, ShareCodeMetadata)] = []
        var foundPrefix = false
        var sawFutureVersion = false

        var searchPos = 0
        while searchPos + pLen <= bytes.count {
            var matchIdx: Int?
            for i in searchPos...(bytes.count - pLen) {
                if matchesPrefix(in: bytes, at: i) {
                    matchIdx = i
                    break
                }
            }
            guard let pos = matchIdx else { break }
            foundPrefix = true
            let payloadStart = pos + pLen
            searchPos = payloadStart

            func tryCandidate(_ cand: [UInt8]) -> (PresetGroup, ShareCodeMetadata)? {
                guard !cand.isEmpty, let decoded = base64UrlDecode(cand) else { return nil }
                switch decodeBinary(decoded) {
                case .ok(let p, let meta): return (p, meta)
                case .futureVersion:
                    sawFutureVersion = true
                    return nil
                case .corrupt:
                    return nil
                }
            }

            var contiguous: [UInt8] = []
            var c1End = payloadStart
            while c1End < bytes.count && isB64UrlOrPad(bytes[c1End]) {
                contiguous.append(bytes[c1End])
                c1End += 1
            }
            if let ok = tryCandidate(contiguous) {
                results.append(ok)
                searchPos = c1End
                continue
            }

            var wrapped: [UInt8] = []
            var c2End = payloadStart
            var j = payloadStart
            while j < bytes.count {
                let b = bytes[j]
                if b == 32 || b == 9 || b == 13 || b == 10 {
                    j += 1
                    continue
                }
                if matchesPrefix(in: bytes, at: j) { break }
                if !isB64UrlOrPad(b) { break }
                wrapped.append(b)
                c2End = j + 1
                j += 1
            }
            if wrapped != contiguous, let ok = tryCandidate(wrapped) {
                results.append(ok)
                searchPos = c2End
                continue
            }
        }

        if results.isEmpty {
            if !foundPrefix {
                return ([], "未找到 GPROU: 分享码")
            }
            if sawFutureVersion {
                return ([], "分享码版本较新，请升级 GProControl 后导入")
            }
            return ([], "分享码不完整或已损坏，请检查是否复制完整")
        }
        return (results, "")
    }

    static func decode(_ text: String) -> (result: (PresetGroup, ShareCodeMetadata)?, error: String) {
        let all = decodeAll(text)
        return (all.results.first, all.error)
    }
}

final class PresetStore {
    struct FileDocument: Codable {
        var version: Int = 2
        var activePresetId: String = ""
        var baseline: PresetGroup? = nil
        var presets: [PresetGroup] = []

        enum CodingKeys: String, CodingKey {
            case version, activePresetId, baseline, presets
        }

        init(version: Int = 2, activePresetId: String = "", baseline: PresetGroup? = nil, presets: [PresetGroup] = []) {
            self.version = version
            self.activePresetId = activePresetId
            self.baseline = baseline
            self.presets = presets
        }

        init(from decoder: Decoder) throws {
            let c = try decoder.container(keyedBy: CodingKeys.self)
            version = try c.decodeIfPresent(Int.self, forKey: .version) ?? 1
            activePresetId = try c.decodeIfPresent(String.self, forKey: .activePresetId) ?? ""
            baseline = try? c.decodeIfPresent(PresetGroup.self, forKey: .baseline)
            presets = try c.decode([PresetGroup].self, forKey: .presets)
        }
    }

    private struct ExportDocument: Codable {
        var format: String = "gpro-presets"
        var version: Int = 2
        var sourceModel: String
        var sourceOs: String? = nil
        var presets: [PresetGroup]
    }

    private(set) var presets: [PresetGroup] = []
    private(set) var baseline: PresetGroup? = nil
    private(set) var loadedVersion: Int = 2
    var activePresetId: String = ""

    init() {
        presets = Self.defaultPresets(for: .auto)
    }

    static func defaultPresets(for model: MonitorModel = .auto) -> [PresetGroup] {
        func makePreset(
            id: String,
            name: String,
            systemHdr: String,
            options: PresetOptions,
            sdrOverrides: [String: Int] = [:],
            hdrOverrides: [String: Int] = [:],
            sharedOverrides: [String: Int] = [:]
        ) -> PresetGroup {
            var sdr = PresetSchema.defaultPictureSlotValues(model: model, isHdr: false)
            for (k, v) in sdrOverrides { sdr[k] = v }
            var hdr = PresetSchema.defaultPictureSlotValues(model: model, isHdr: true)
            for (k, v) in hdrOverrides { hdr[k] = v }
            var shared = PresetSchema.defaultSharedValues(model: model, options: options)
            for (k, v) in sharedOverrides { shared[k] = v }
            PresetSchema.pruneInactiveSharedSubkeys(&shared)
            return PresetGroup(
                id: id,
                name: name,
                systemHdr: systemHdr,
                options: options,
                sdr: sdr,
                hdr: hdr,
                shared: shared
            )
        }

        let knownModel = (model != .auto)
        let caps = model.capabilities

        let officeOpts = PresetOptions(picture: true, displaySync: true, gameTools: true, screenLight: true)
        var officeShared: [String: Int] = [:]
        if knownModel && !caps.hasBackRgbLight {
            officeShared["light_mode"] = 0
            officeShared["light_brightness"] = 8
            officeShared["light_temp"] = 1
        }

        let fpsOpts = PresetOptions(picture: true, displaySync: true, gameTools: true, screenLight: true)
        var fpsShared: [String: Int] = ["freesync": 1, "crosshair": 1, "dynamic_crosshair": 1]
        if knownModel {
            if caps.fpsBinaryOnly { fpsShared["fps_counter_legacy"] = 1 }
            else { fpsShared["fps_counter"] = 1 }
            if caps.hasBackRgbLight { fpsShared["back_light_mode"] = 5 }
            else { fpsShared["light_mode"] = 1 }
        }

        let cinemaOpts = PresetOptions(picture: true, displaySync: true, gameTools: true, screenLight: true)
        var cinemaShared: [String: Int] = [:]
        if knownModel {
            if caps.hasBackRgbLight { cinemaShared["back_light_mode"] = 5 }
            else { cinemaShared["light_mode"] = 1 }
        }

        let nightOpts = PresetOptions(picture: true, screenLight: true)
        var nightShared: [String: Int] = [:]
        if knownModel {
            if !caps.hasBackRgbLight {
                nightShared["light_mode"] = 0
                nightShared["light_brightness"] = 4
                nightShared["light_temp"] = 2
            } else {
                nightShared["back_light_mode"] = 1
                nightShared["back_light_color"] = 6
            }
        }

        return [
            makePreset(
                id: "office",
                name: "日常办公",
                systemHdr: "unchanged",
                options: officeOpts,
                sdrOverrides: ["backlight": 45, "gamut": 3],
                hdrOverrides: ["backlight": 65],
                sharedOverrides: officeShared
            ),
            makePreset(
                id: "fps",
                name: "FPS 竞技",
                systemHdr: "unchanged",
                options: fpsOpts,
                sdrOverrides: [
                    "picture_mode": 10, "backlight": 80, "local_dimming": 1,
                    "color_temp": 0, "response_time": 3,
                    "black_level": 55, "contrast": 55, "saturation": 55,
                ],
                hdrOverrides: [
                    "picture_mode": 16, "backlight": 100, "local_dimming": 3,
                    "response_time": 3, "hdr_tone_mapping": 1,
                ],
                sharedOverrides: fpsShared
            ),
            makePreset(
                id: "cinema",
                name: "HDR 影院",
                systemHdr: "hdr",
                options: cinemaOpts,
                sdrOverrides: [
                    "picture_mode": 9, "backlight": 65, "local_dimming": 3,
                    "color_temp": 2, "gamut": 6, "memc": 1,
                ],
                hdrOverrides: [
                    "picture_mode": 17, "backlight": 100, "local_dimming": 3, "color_temp": 2,
                ],
                sharedOverrides: cinemaShared
            ),
            makePreset(
                id: "night",
                name: "夜间护眼",
                systemHdr: "unchanged",
                options: nightOpts,
                sdrOverrides: [
                    "backlight": 18, "local_dimming": 1, "color_temp": 2,
                    "gamut": 3, "black_level": 48, "contrast": 48,
                ],
                hdrOverrides: ["backlight": 30, "color_temp": 2],
                sharedOverrides: nightShared
            ),
        ]
    }

    func loadDefaults(for model: MonitorModel = .auto) {
        presets = Self.defaultPresets(for: model)
        baseline = nil
        activePresetId = ""
        loadedVersion = 2
    }

    @discardableResult
    func load(from url: URL, model: MonitorModel = .auto) -> Bool {
        let fm = FileManager.default
        guard fm.fileExists(atPath: url.path) else {
            loadDefaults(for: model)
            return false
        }
        guard let data = try? Data(contentsOf: url),
              let doc = try? JSONDecoder().decode(FileDocument.self, from: data),
              !doc.presets.isEmpty else {
            // Do NOT overwrite an existing corrupt presets.json on disk.
            loadDefaults(for: model)
            return false
        }

        var seenIds = Set<String>()
        presets = doc.presets.filter { !$0.id.isEmpty && seenIds.insert($0.id).inserted }
        if presets.isEmpty {
            loadDefaults(for: model)
            return false
        }
        baseline = doc.baseline
        activePresetId = presets.contains(where: { $0.id == doc.activePresetId }) ? doc.activePresetId : ""
        loadedVersion = doc.version

        if doc.version < 2 {
            let ext = url.pathExtension
            let stem = url.deletingPathExtension().lastPathComponent
            let bakName = ext.isEmpty ? "\(stem).v1.bak" : "\(stem).v1.bak.\(ext)"
            let bakURL = url.deletingLastPathComponent().appendingPathComponent(bakName)
            if !fm.fileExists(atPath: bakURL.path) {
                try? data.write(to: bakURL, options: .atomic)
            }
            save(to: url)
            loadedVersion = 2
        }
        return true
    }

    func save(to url: URL) {
        let doc = FileDocument(version: 2, activePresetId: activePresetId, baseline: baseline, presets: presets)
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        if let data = try? encoder.encode(doc) {
            try? data.write(to: url, options: .atomic)
        }
    }

    func find(id: String) -> PresetGroup? {
        presets.first(where: { $0.id == id })
    }

    static func capturePictureSlot(from state: MonitorState, isHdr: Bool, model: MonitorModel = .auto) -> [String: Int] {
        var slot: [String: Int] = [
            "picture_mode": PresetSchema.resolveTargetPictureMode(state.pictureMode, isHdr: isHdr),
            "light_sensor": state.lightSensor != 0 ? 1 : 0,
            "backlight": min(max(state.backlight > 0 ? state.backlight : 50, 1), 100),
            "black_level": min(max(state.blackLevel, 0), 100),
            "contrast": min(max(state.contrast, 0), 100),
            "saturation": min(max(state.saturation, 0), 100),
            "hue": min(max(state.hue, 0), 100),
            "sharpness": min(max(state.sharpness, 0), 100),
            "color_temp": state.colorTemp,
            "local_dimming": min(max(state.localDimming, 0), 3),
            "dynamic_definition": state.dynamicDefinition != 0 ? 1 : 0,
            "memc": min(max(state.memc, 0), 4),
            "response_time": min(max(state.responseTime, 1), 3),
            "gamut": min(max(state.gamut, 0), 7),
        ]
        if state.colorTemp == 3 {
            slot["red_gain"] = min(max(state.redGain, 524), 1524)
            slot["green_gain"] = min(max(state.greenGain, 524), 1524)
            slot["blue_gain"] = min(max(state.blueGain, 524), 1524)
        }
        if isHdr || MonitorMappings.isHdrPictureMode(slot["picture_mode"] ?? 14) {
            slot["hdr_tone_mapping"] = min(max(state.hdrToneMapping, 0), 3)
        }
        if model != .auto {
            slot = slot.filter { PresetSchema.isKeySupported(key: $0.key, value: $0.value, model: model) }
        }
        return slot
    }

    static func captureShared(from state: MonitorState, model: MonitorModel = .auto) -> [String: Int] {
        var shared: [String: Int] = [
            "freesync": state.freesync != 0 ? 1 : 0,
            "mode_320": state.mode320 != 0 ? 1 : 0,
            "crosshair": min(max(state.crosshair, 0), 5),
            "dynamic_crosshair": state.dynamicCrosshair != 0 ? 1 : 0,
            "sniper_scope": state.sniperScope,
            "sniper_night": state.sniperNight != 0 ? 1 : 0,
            "fps_counter": min(max(state.fpsCounter, 0), 2),
            "stopwatch": state.stopwatch != 0 ? 1 : 0,
            "game_timer": state.gameTimer,
            "light_mode": min(max(state.lightMode, 0), 4),
            "light_brightness": min(max(state.lightBrightness, 0), 14),
            "light_temp": min(max(state.lightTemp, 0), 2),
            "light_color": min(max(state.lightColor, 0), 4),
            "sound_output": state.soundOutput,
            "volume": min(max(state.volume, 0), 100),
            "muted": state.muted ? 1 : 0,
        ]
        if SourceItem.isValid(state.source) {
            shared["source"] = state.source
        }
        if state.fpsCounterLegacy >= 0 {
            shared["fps_counter_legacy"] = state.fpsCounterLegacy != 0 ? 1 : 0
        }
        if state.blackStretch >= 0 {
            shared["black_stretch"] = min(max(state.blackStretch, 0), 3)
        }
        if state.backLightMode >= 0 {
            shared["back_light_mode"] = min(max(state.backLightMode, 0), 5)
        }
        if state.backLightColor >= 0 {
            shared["back_light_color"] = min(max(state.backLightColor, 0), 11)
        }
        if model != .auto {
            shared = shared.filter { PresetSchema.isKeySupported(key: $0.key, value: $0.value, model: model) }
        }
        PresetSchema.pruneInactiveSharedSubkeys(&shared)
        return shared
    }

    func captureNew(name: String, from state: MonitorState, options: PresetOptions = PresetOptions(), model: MonitorModel = .auto) -> PresetGroup {
        let isHdr = state.effectiveHdr
        let slot = Self.capturePictureSlot(from: state, isHdr: isHdr, model: model)
        let shared = Self.captureShared(from: state, model: model)
        let oppositeDefaults = PresetSchema.defaultPictureSlotValues(model: model, isHdr: !isHdr)
        let trimmedName = name.trimmingCharacters(in: .whitespacesAndNewlines)
        let group = PresetGroup(
            id: generateUniqueId(prefix: "preset"),
            name: makeUniqueName(trimmedName.isEmpty ? "自定义预设" : trimmedName),
            showInQuickPanel: true,
            systemHdr: "unchanged",
            options: options,
            sdr: isHdr ? oppositeDefaults : slot,
            hdr: isHdr ? slot : oppositeDefaults,
            shared: shared
        )
        presets.append(group)
        activePresetId = group.id
        return group
    }

    @discardableResult
    func overwriteSlot(id: String, from state: MonitorState, model: MonitorModel = .auto) -> Bool {
        guard let idx = presets.firstIndex(where: { $0.id == id }) else { return false }
        let isHdr = state.effectiveHdr
        let slot = Self.capturePictureSlot(from: state, isHdr: isHdr, model: model)
        let shared = Self.captureShared(from: state, model: model)
        if isHdr {
            presets[idx].hdr = slot
            presets[idx].hdrPopulated = true
        } else {
            presets[idx].sdr = slot
            presets[idx].sdrPopulated = true
        }
        presets[idx].shared = shared
        return true
    }

    @discardableResult
    func clone(id: String) -> PresetGroup? {
        guard let idx = presets.firstIndex(where: { $0.id == id }) else { return nil }
        var copy = presets[idx]
        copy.id = generateUniqueId(prefix: "preset")
        copy.name = makeUniqueName(copy.name)
        copy.hotkey = nil
        presets.insert(copy, at: idx + 1)
        return copy
    }

    @discardableResult
    func move(id: String, offset: Int) -> Bool {
        guard let idx = presets.firstIndex(where: { $0.id == id }) else { return false }
        let target = idx + offset
        guard target >= 0 && target < presets.count else { return false }
        let item = presets.remove(at: idx)
        presets.insert(item, at: target)
        return true
    }

    @discardableResult
    func update(_ updated: PresetGroup) -> Bool {
        guard let idx = presets.firstIndex(where: { $0.id == updated.id }) else { return false }
        presets[idx] = updated
        return true
    }

    @discardableResult
    func updateOptions(id: String, options: PresetOptions) -> Bool {
        guard let idx = presets.firstIndex(where: { $0.id == id }) else { return false }
        presets[idx].options = options
        return true
    }

    func delete(id: String) {
        presets.removeAll(where: { $0.id == id })
        if activePresetId == id { activePresetId = "" }
    }

    func exportPresetsToJson(ids: [String] = [], sourceModel: MonitorModel, sourceOsMajor: Int = 0) -> String {
        let selected: [PresetGroup]
        if ids.isEmpty {
            selected = presets.map { PresetSchema.sanitizeForExport($0, sourceModel: sourceModel) }
        } else {
            selected = ids.compactMap { find(id: $0) }.map { PresetSchema.sanitizeForExport($0, sourceModel: sourceModel) }
        }
        let sourceOs = sourceOsMajor > 0 ? "OS\(min(sourceOsMajor, 255))" : nil
        let doc = ExportDocument(sourceModel: sourceModel.rawValue, sourceOs: sourceOs, presets: selected)
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys]
        guard let data = try? encoder.encode(doc),
              let str = String(data: data, encoding: .utf8) else { return "" }
        return str
    }

    func exportShareCode(id: String, sourceModel: MonitorModel, sourceOsMajor: Int = 0) -> String? {
        guard let preset = find(id: id) else { return nil }
        return PresetShareCodec.encode(preset, sourceModel: sourceModel, sourceOsMajor: sourceOsMajor)
    }

    func exportShareText(id: String, sourceModel: MonitorModel, sourceOsMajor: Int = 0) -> String? {
        guard let preset = find(id: id) else { return nil }
        let code = PresetShareCodec.encode(preset, sourceModel: sourceModel, sourceOsMajor: sourceOsMajor)
        return PresetShareCodec.formatShareText(presetName: preset.name, shareCode: code, sourceModel: sourceModel)
    }

    func importFromJson(_ jsonText: String, targetModel: MonitorModel, targetOsMajor: Int = 0) -> PresetImportResult {
        var result = PresetImportResult()
        guard let data = jsonText.data(using: .utf8),
              let obj = (try? JSONSerialization.jsonObject(with: data)) as? [String: Any] else {
            result.error = "JSON 格式无效，无法解析预设文件"
            return result
        }

        if let sm = obj["sourceModel"] as? String, !sm.isEmpty {
            result.sourceModel = MonitorModel(rawValue: sm) ?? .auto
            if result.sourceModel == .auto && sm != "auto" {
                result.unknownSourceModel = true
            }
        }
        if let soStr = obj["sourceOs"] as? String {
            result.sourceOsMajor = MonitorMappings.parseOsMajorVersion(soStr)
        } else if let soInt = obj["sourceOs"] as? Int {
            result.sourceOsMajor = min(max(soInt, 0), 255)
        }

        let decoder = JSONDecoder()
        var rawPresets: [PresetGroup] = []
        if let rawList = obj["presets"] {
            guard let arr = rawList as? [Any] else {
                result.error = "JSON 格式无效：presets 字段不是数组"
                return result
            }
            for item in arr {
                guard item is [String: Any] else { continue }
                if let itemData = try? JSONSerialization.data(withJSONObject: item),
                   let p = try? decoder.decode(PresetGroup.self, from: itemData) {
                    rawPresets.append(p)
                }
            }
        } else if obj["sdr"] != nil || obj["sdrPicture"] != nil ||
                  obj["hdr"] != nil || obj["hdrPicture"] != nil ||
                  obj["shared"] != nil {
            if let p = try? decoder.decode(PresetGroup.self, from: data) {
                rawPresets.append(p)
            }
        }

        guard !rawPresets.isEmpty else {
            result.error = "文件中未找到有效的预设数据"
            return result
        }

        result.modelMismatch = (result.unknownSourceModel && targetModel != .auto) ||
                               (result.sourceModel != .auto && targetModel != .auto && result.sourceModel != targetModel)
        result.osMismatch = (result.sourceOsMajor > 0 && targetOsMajor > 0 && result.sourceOsMajor != targetOsMajor)

        var lastError = ""
        for raw in rawPresets {
            let filtered = filterForImport(raw, targetModel: targetModel)
            result.droppedUnsupportedKeys += filtered.dropped
            guard var clean = filtered.preset else {
                lastError = filtered.error
                continue
            }
            clean.id = generateUniqueId(prefix: "preset")
            clean.name = makeUniqueName(clean.name)
            result.importedIds.append(clean.id)
            result.importedNames.append(clean.name)
            presets.append(clean)
        }

        guard !result.importedIds.isEmpty else {
            result.error = lastError.isEmpty ? "文件中未找到有效的预设数据" : lastError
            return result
        }
        result.ok = true
        return result
    }

    func importFromShareCode(_ text: String, targetModel: MonitorModel, targetOsMajor: Int = 0) -> PresetImportResult {
        var result = PresetImportResult()
        let decoded = PresetShareCodec.decodeAll(text)
        guard !decoded.results.isEmpty else {
            result.error = decoded.error
            return result
        }

        var firstNonAutoModel: MonitorModel = .auto
        var firstMismatchModel: MonitorModel = .auto
        var anyUnknownModel = false
        var firstNonZeroOs = 0
        var firstMismatchOs = 0
        var lastError = ""

        for (rawPreset, meta) in decoded.results {
            if meta.unknownSourceModel {
                anyUnknownModel = true
                if targetModel != .auto {
                    result.modelMismatch = true
                }
            }
            if meta.sourceModel != .auto && firstNonAutoModel == .auto {
                firstNonAutoModel = meta.sourceModel
            }
            if meta.sourceModel != .auto && targetModel != .auto && meta.sourceModel != targetModel {
                result.modelMismatch = true
                if firstMismatchModel == .auto {
                    firstMismatchModel = meta.sourceModel
                }
            }
            if meta.sourceOsMajor > 0 && firstNonZeroOs == 0 {
                firstNonZeroOs = meta.sourceOsMajor
            }
            if meta.sourceOsMajor > 0 && targetOsMajor > 0 && meta.sourceOsMajor != targetOsMajor {
                result.osMismatch = true
                if firstMismatchOs == 0 {
                    firstMismatchOs = meta.sourceOsMajor
                }
            }

            let filtered = filterForImport(rawPreset, targetModel: targetModel)
            result.droppedUnsupportedKeys += filtered.dropped
            guard var clean = filtered.preset else {
                lastError = filtered.error
                continue
            }

            clean.id = generateUniqueId(prefix: "preset")
            clean.name = makeUniqueName(clean.name)
            result.importedIds.append(clean.id)
            result.importedNames.append(clean.name)
            presets.append(clean)
        }

        result.unknownSourceModel = anyUnknownModel && (firstMismatchModel == .auto)
        result.sourceModel = (firstMismatchModel != .auto) ? firstMismatchModel : firstNonAutoModel
        result.sourceOsMajor = (firstMismatchOs > 0) ? firstMismatchOs : firstNonZeroOs
        guard !result.importedIds.isEmpty else {
            result.error = lastError.isEmpty ? "未找到有效的分享码预设" : lastError
            return result
        }
        result.ok = true
        return result
    }

    private func filterForImport(_ raw: PresetGroup, targetModel: MonitorModel) -> (preset: PresetGroup?, dropped: Int, error: String) {
        let originalCount = raw.sdr.count + raw.hdr.count + raw.shared.count
        guard originalCount > 0 else {
            return (nil, 0, "预设不包含有效参数")
        }

        var dropped = 0
        func filterSlot(_ src: [String: Int], isHdr: Bool) -> [String: Int] {
            var dst: [String: Int] = [:]
            for (k, v) in src where PresetSchema.isPictureKey(k) {
                guard let clamped = PresetSchema.sanitizeValue(key: k, value: v) else { continue }
                if raw.options.picture && !PresetSchema.isKeySupported(key: k, value: clamped, model: targetModel) {
                    dropped += 1
                    continue
                }
                if !raw.options.picture { continue }
                dst[k] = clamped
            }
            if !isHdr {
                dst.removeValue(forKey: "hdr_tone_mapping")
            }
            if dst["color_temp"] != 3 {
                dst.removeValue(forKey: "red_gain")
                dst.removeValue(forKey: "green_gain")
                dst.removeValue(forKey: "blue_gain")
            }
            return dst
        }

        let sdrClean = filterSlot(raw.sdr, isHdr: false)
        let hdrClean = filterSlot(raw.hdr, isHdr: true)

        var sharedClean: [String: Int] = [:]
        for (k, v) in raw.shared {
            let group = PresetSchema.keyOptionGroup(k)
            if group == "picture" || !raw.options.isEnabled(group: group) { continue }
            guard let clamped = PresetSchema.sanitizeValue(key: k, value: v) else { continue }
            if !PresetSchema.isKeySupported(key: k, value: clamped, model: targetModel) {
                dropped += 1
                continue
            }
            sharedClean[k] = clamped
        }
        PresetSchema.pruneInactiveSharedSubkeys(&sharedClean)

        if sdrClean.isEmpty && hdrClean.isEmpty && sharedClean.isEmpty {
            let msg = dropped > 0 ? "当前机型不支持该预设中的任何参数" : "预设不包含有效参数"
            return (nil, dropped, msg)
        }

        let clean = PresetGroup(
            id: "",
            name: raw.name.isEmpty ? "导入预设" : raw.name,
            icon: raw.icon?.isEmpty == false ? raw.icon : "E7F4",
            showInQuickPanel: true,
            systemHdr: raw.systemHdr,
            options: raw.options,
            hotkey: nil,
            sdr: sdrClean,
            hdr: hdrClean,
            shared: sharedClean
        )
        return (clean, dropped, "")
    }

    private func generateUniqueId(prefix: String) -> String {
        for i in 1..<10_000 {
            let candidate = "\(prefix)_\(i)"
            if find(id: candidate) == nil { return candidate }
        }
        return "\(prefix)_\(UUID().uuidString.lowercased())"
    }

    private func makeUniqueName(_ baseName: String) -> String {
        if !presets.contains(where: { $0.name == baseName }) { return baseName }
        for i in 2..<1_000 {
            let candidate = "\(baseName) (\(i))"
            if !presets.contains(where: { $0.name == candidate }) { return candidate }
        }
        return "\(baseName) (新)"
    }

    static func encodePayloadJson(_ payload: [String: Int]) -> String? {
        guard let data = try? JSONSerialization.data(withJSONObject: payload, options: [.sortedKeys]),
              let str = String(data: data, encoding: .utf8) else { return nil }
        return str
    }
}
