import Foundation

enum ConnectionMode: String, CaseIterable, Identifiable {
    case lan = "lan"
    case bluetooth = "bluetooth"
    case adb = "adb"

    var id: String { rawValue }

    var label: String {
        switch self {
        case .lan: return "局域网直连（推荐 · 毫秒级响应）"
        case .bluetooth: return "蓝牙直连 BLE（显示器断网可用）"
        case .adb: return "纯 ADB 模式（免装伴侣 App）"
        }
    }
}

enum Config {
    private static let modeKey = "GProControl.connectionMode"
    private static let lanAddressKey = "GProControl.lanAddress"
    private static let bleTokenKey = "GProControl.bleToken"
    private static let blePeripheralKey = "GProControl.blePeripheralUUID"
    private static let adbAddressKey = "GProControl.adbAddress"
    private static let modelOverrideKey = "GProControl.monitorModelOverride"
    private static let captureVolumeKeysKey = "GProControl.captureVolumeKeys"
    private static let hdrAutoFollowKey = "GProControl.hdrAutoFollowPreset"

    static var connectionMode: ConnectionMode {
        get {
            if let raw = UserDefaults.standard.string(forKey: modeKey),
               let mode = ConnectionMode(rawValue: raw) {
                return mode
            }
            return .lan
        }
        set { UserDefaults.standard.set(newValue.rawValue, forKey: modeKey) }
    }

    static var lanAddress: String? {
        get { UserDefaults.standard.string(forKey: lanAddressKey) }
        set {
            if let v = newValue, !v.isEmpty {
                UserDefaults.standard.set(v, forKey: lanAddressKey)
            } else {
                UserDefaults.standard.removeObject(forKey: lanAddressKey)
            }
        }
    }

    static var bleToken: String {
        get { UserDefaults.standard.string(forKey: bleTokenKey) ?? "" }
        set { UserDefaults.standard.set(newValue, forKey: bleTokenKey) }
    }

    static var blePeripheralUUID: UUID? {
        get { UserDefaults.standard.string(forKey: blePeripheralKey).flatMap(UUID.init(uuidString:)) }
        set { UserDefaults.standard.set(newValue?.uuidString, forKey: blePeripheralKey) }
    }

    static var adbAddress: String? {
        get { UserDefaults.standard.string(forKey: adbAddressKey) }
        set {
            if let v = newValue, !v.isEmpty {
                UserDefaults.standard.set(v, forKey: adbAddressKey)
            } else {
                UserDefaults.standard.removeObject(forKey: adbAddressKey)
            }
        }
    }

    static var monitorModelOverride: MonitorModel {
        get {
            guard let raw = UserDefaults.standard.string(forKey: modelOverrideKey),
                  let m = MonitorModel(rawValue: raw) else { return .auto }
            return m
        }
        set { UserDefaults.standard.set(newValue.rawValue, forKey: modelOverrideKey) }
    }

    static var captureVolumeKeys: Bool {
        get { volumeKeyMode != .off }
        set { volumeKeyMode = newValue ? .direct : .off }
    }

    private static let volumeKeyModeKey = "GProControl.volumeKeyMode"

    static var volumeKeyMode: VolumeKeyMode {
        get {
            if let num = UserDefaults.standard.object(forKey: volumeKeyModeKey) as? NSNumber,
               let parsed = VolumeKeyMode(rawValue: num.intValue) {
                return parsed
            }
            return UserDefaults.standard.bool(forKey: captureVolumeKeysKey) ? .direct : .off
        }
        set {
            UserDefaults.standard.set(newValue.rawValue, forKey: volumeKeyModeKey)
            UserDefaults.standard.set(newValue != .off, forKey: captureVolumeKeysKey)
        }
    }

    static var hdrAutoFollowPreset: Bool {
        get {
            if UserDefaults.standard.object(forKey: hdrAutoFollowKey) == nil { return true }
            return UserDefaults.standard.bool(forKey: hdrAutoFollowKey)
        }
        set { UserDefaults.standard.set(newValue, forKey: hdrAutoFollowKey) }
    }

    private static let autoCheckUpdatesKey = "GProControl.autoCheckUpdates"
    private static let ignoredUpdateVersionKey = "GProControl.ignoredUpdateVersion"

    static var autoCheckUpdates: Bool {
        get {
            if UserDefaults.standard.object(forKey: autoCheckUpdatesKey) == nil { return true }
            return UserDefaults.standard.bool(forKey: autoCheckUpdatesKey)
        }
        set { UserDefaults.standard.set(newValue, forKey: autoCheckUpdatesKey) }
    }

    static var ignoredUpdateVersion: String {
        get { UserDefaults.standard.string(forKey: ignoredUpdateVersionKey) ?? "" }
        set {
            if newValue.isEmpty {
                UserDefaults.standard.removeObject(forKey: ignoredUpdateVersionKey)
            } else {
                UserDefaults.standard.set(newValue, forKey: ignoredUpdateVersionKey)
            }
        }
    }

    // Independent far-field microphone streaming settings (L2/L3)
    private static let micStreamEnabledKey = "GProControl.micStreamEnabled"
    private static let micStreamMutedKey = "GProControl.micStreamMuted"
    private static let micStreamGainPercentKey = "GProControl.micStreamGainPercent"
    private static let micStreamDeviceKey = "GProControl.micStreamDevice"
    private static let micStreamClientIdKey = "GProControl.micStreamClientId"
    private static let micStreamPinQuickKey = "GProControl.micStreamPinQuick"
    private static let micStreamHotkeyModKey = "GProControl.micStreamHotkeyMod"
    private static let micStreamHotkeyVkKey = "GProControl.micStreamHotkeyVk"

    static var micStreamEnabled: Bool {
        get { UserDefaults.standard.bool(forKey: micStreamEnabledKey) }
        set { UserDefaults.standard.set(newValue, forKey: micStreamEnabledKey) }
    }

    static var micStreamMuted: Bool {
        get { UserDefaults.standard.bool(forKey: micStreamMutedKey) }
        set { UserDefaults.standard.set(newValue, forKey: micStreamMutedKey) }
    }

    /// Gain percentage in [100, 25119] corresponding to 0..+48 dB. Default 1600 (~+24 dB).
    static var micStreamGainPercent: Int {
        get {
            if let num = UserDefaults.standard.object(forKey: micStreamGainPercentKey) as? NSNumber {
                return min(max(num.intValue, 100), 25119)
            }
            return 1600
        }
        set {
            UserDefaults.standard.set(min(max(newValue, 100), 25119), forKey: micStreamGainPercentKey)
        }
    }

    /// Empty string means auto-match any available virtual audio loopback device.
    static var micStreamDevice: String {
        get {
            (UserDefaults.standard.string(forKey: micStreamDeviceKey) ?? "")
                .trimmingCharacters(in: .whitespacesAndNewlines)
        }
        set {
            let trimmed = newValue.trimmingCharacters(in: .whitespacesAndNewlines)
            UserDefaults.standard.set(trimmed, forKey: micStreamDeviceKey)
        }
    }

    static var micStreamClientId: String {
        if let existing = UserDefaults.standard.string(forKey: micStreamClientIdKey), !existing.isEmpty {
            return existing
        }
        let generated = "mac-" + UUID().uuidString.replacingOccurrences(of: "-", with: "").prefix(12).lowercased()
        UserDefaults.standard.set(generated, forKey: micStreamClientIdKey)
        return generated
    }

    static var micStreamPinQuick: Bool {
        get { UserDefaults.standard.bool(forKey: micStreamPinQuickKey) }
        set { UserDefaults.standard.set(newValue, forKey: micStreamPinQuickKey) }
    }

    static var micStreamHotkeyMod: UInt32 {
        get { UInt32(max(0, UserDefaults.standard.integer(forKey: micStreamHotkeyModKey))) }
        set { UserDefaults.standard.set(Int(newValue), forKey: micStreamHotkeyModKey) }
    }

    static var micStreamHotkeyVk: UInt32 {
        get { UInt32(max(0, UserDefaults.standard.integer(forKey: micStreamHotkeyVkKey))) }
        set { UserDefaults.standard.set(Int(newValue), forKey: micStreamHotkeyVkKey) }
    }

    static func appSupportDirectory() -> URL {
        let base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask).first
            ?? URL(fileURLWithPath: NSHomeDirectory()).appendingPathComponent("Library/Application Support")
        let dir = base.appendingPathComponent("GProControl", isDirectory: true)
        try? FileManager.default.createDirectory(at: dir, withIntermediateDirectories: true)
        return dir
    }

    static func presetsFileURL() -> URL {
        appSupportDirectory().appendingPathComponent("presets.json")
    }

    static func normalizeEndpoint(_ raw: String, defaultPort: Int) -> String? {
        let trimmed = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !trimmed.isEmpty else { return nil }
        let parts = trimmed.split(separator: ":", maxSplits: 1, omittingEmptySubsequences: false)
        let host = String(parts[0])
        let port: Int
        if parts.count == 2 {
            guard let p = Int(parts[1]), p >= 1, p <= 65535 else { return nil }
            port = p
        } else {
            port = defaultPort
        }
        let octets = host.split(separator: ".", omittingEmptySubsequences: false)
        guard octets.count == 4 else { return nil }
        var normalizedOctets: [String] = []
        for o in octets {
            guard !o.isEmpty, o.count <= 3, let val = Int(o), val >= 0, val <= 255 else { return nil }
            normalizedOctets.append(String(val))
        }
        return "\(normalizedOctets.joined(separator: ".")):\(port)"
    }

    static func normalizeLan(_ raw: String) -> String? { normalizeEndpoint(raw, defaultPort: 27892) }
    static func normalizeAdb(_ raw: String) -> String? { normalizeEndpoint(raw, defaultPort: 5555) }
}
