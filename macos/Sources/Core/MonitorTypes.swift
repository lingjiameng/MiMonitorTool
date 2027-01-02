import Foundation

struct SourceItem: Identifiable, Equatable {
    let id: Int
    let name: String

    static let all: [SourceItem] = [
        SourceItem(id: 29, name: "DP"),
        SourceItem(id: 23, name: "HDMI 1"),
        SourceItem(id: 24, name: "HDMI 2"),
        SourceItem(id: 30, name: "USB-C"),
    ]

    static func isValid(_ id: Int) -> Bool {
        id == 23 || id == 24 || id == 29 || id == 30
    }

    static func isDp(_ id: Int) -> Bool {
        id == 29 || id == 30
    }

    static func name(for id: Int) -> String {
        all.first(where: { $0.id == id })?.name ?? "未知"
    }
}

enum MonitorModel: String, CaseIterable, Identifiable, Equatable {
    case auto = "auto"
    case redmiGPro27U_2025 = "27u_2025"
    case redmiGPro27U_2026 = "27u_2026"
    case redmiGPro32U_2026 = "32u_2026"

    var id: String { rawValue }

    var displayName: String {
        switch self {
        case .auto: return "自动识别"
        case .redmiGPro27U_2025: return "Redmi G Pro 27U (2025)"
        case .redmiGPro27U_2026: return "Redmi G Pro 27U (2026)"
        case .redmiGPro32U_2026: return "Redmi G Pro 32U (2026)"
        }
    }

    var pickerLabel: String {
        switch self {
        case .auto: return "自动识别（推荐）"
        case .redmiGPro27U_2025: return "Redmi G Pro 27U (2025 款 · 无 Type-C / eARC)"
        case .redmiGPro27U_2026: return "Redmi G Pro 27U (2026 款)"
        case .redmiGPro32U_2026: return "Redmi G Pro 32U (2026 款)"
        }
    }

    var capabilities: MonitorCapabilities {
        switch self {
        case .redmiGPro27U_2025:
            return MonitorCapabilities(
                hasUsbC: false,
                hasEarc: false,
                hasGameTimer: false,
                hasStopwatch: false,
                fpsBinaryOnly: true,
                hasBackRgbLight: true,
                hasDynamicDefinition: false,
                hasBlackStretch: false
            )
        case .redmiGPro27U_2026, .redmiGPro32U_2026, .auto:
            return MonitorCapabilities()
        }
    }

    /// Multi-signal detection matching Windows DetectMonitorModel:
    /// 1. Exact EDID product code (XMI300A / XMI3009 / XMI27B3) takes highest priority.
    /// 2. Explicit model codes/names in EDID friendly name or Android marketName.
    /// 3. Companion-reported modelId fallback.
    static func detect(
        reportedModelId: String = "",
        androidMarketName: String = "",
        edidProductCode: String = "",
        edidFriendlyName: String = ""
    ) -> MonitorModel {
        let ep = edidProductCode.lowercased()
        let ef = edidFriendlyName.lowercased()
        let mn = androidMarketName.lowercased()

        if ep == "xmi300a" { return .redmiGPro32U_2026 }
        if ep == "xmi3009" { return .redmiGPro27U_2026 }
        if ep == "xmi27b3" { return .redmiGPro27U_2025 }

        if ef.contains("p32uea") || mn.contains("p32uea") || ef.contains("32u") || mn.contains("32u") {
            return .redmiGPro32U_2026
        }
        if ef.contains("p27uea") || mn.contains("p27uea") {
            return .redmiGPro27U_2026
        }
        if ef.contains("p27uda") || mn.contains("p27uda") {
            return .redmiGPro27U_2025
        }

        if let explicit = MonitorModel(rawValue: reportedModelId), explicit != .auto {
            return explicit
        }

        if ef.contains("27u") || mn.contains("27u") {
            if ef.contains("2025") || mn.contains("2025") { return .redmiGPro27U_2025 }
            return .redmiGPro27U_2026
        }
        return .auto
    }
}

struct MonitorCapabilities: Equatable {
    var hasUsbC: Bool = true
    var hasEarc: Bool = true
    var hasGameTimer: Bool = true
    var hasStopwatch: Bool = true
    var fpsBinaryOnly: Bool = false
    var hasBackRgbLight: Bool = false
    var hasDynamicDefinition: Bool = true
    var hasBlackStretch: Bool = true
}

enum MonitorMappings {
    static let hdrPictureModes: Set<Int> = [
        4, 5, 6, 13, 15, 16, 17, 18, 19, 22,
        25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 55, 59, 61, 76,
    ]
    static let gamePictureModes: Set<Int> = [
        10, 13, 16, 25, 26, 27, 28, 29, 64, 65, 66, 67, 68,
    ]

    static func isHdrPictureMode(_ mode: Int) -> Bool { hdrPictureModes.contains(mode) }
    static func isGamePictureMode(_ mode: Int) -> Bool { gamePictureModes.contains(mode) }

    static func xiaomiToMtkColorTemp(_ value: Int) -> Int {
        switch value {
        case 0: return 1
        case 1: return 2
        case 2: return 3
        case 8: return 4
        case 3: return 0
        default: return -1
        }
    }

    static func mtkToXiaomiColorTemp(_ value: Int) -> Int {
        switch value {
        case 1: return 0
        case 2: return 1
        case 3: return 2
        case 4: return 8
        case 0: return 3
        default: return 1
        }
    }

    static func hdrToneUiToMtk(_ ui: Int) -> Int {
        switch ui {
        case 0: return 5  // HGIG
        case 1: return 0  // 层次
        case 2: return 2  // 动态
        case 3: return 1  // 明亮
        default: return 0
        }
    }

    static func hdmiEdidFor(mode320: Bool, freesync: Bool) -> Int {
        if mode320 { return freesync ? 5 : 6 }
        return freesync ? 3 : 1
    }

    static func parseOsMajorVersion(_ raw: String) -> Int {
        let trimmed = raw.trimmingCharacters(in: .whitespacesAndNewlines)
        guard trimmed.count >= 3 else { return 0 }
        let lower = trimmed.lowercased()
        guard lower.hasPrefix("os") else { return 0 }
        let digits = lower.dropFirst(2).prefix(while: { $0 >= "0" && $0 <= "9" })
        guard !digits.isEmpty, let value = Int(digits) else { return 0 }
        return min(value, 255)
    }
}

struct MonitorState: Equatable {
    var source: Int = 29
    var volume: Int = 0
    var volumeMax: Int = 100
    var backlight: Int = 50
    var muted: Bool = false
    var screenOff: Bool = false
    var monitorHdr: Bool = false
    var hostHdr: Bool = false

    // Picture
    var pictureMode: Int = 14
    var pictureScenario: Int = -1
    var lightSensor: Int = 0
    var blackLevel: Int = 50
    var contrast: Int = 50
    var saturation: Int = 50
    var hue: Int = 50
    var sharpness: Int = 50
    var colorTemp: Int = 1
    var redGain: Int = 1024
    var greenGain: Int = 1024
    var blueGain: Int = 1024
    var localDimming: Int = 0
    var hdrToneMapping: Int = 0
    var dynamicDefinition: Int = 0
    var memc: Int = 0
    var responseTime: Int = 2
    var gamut: Int = 0

    // Display Sync
    var freesync: Int = 0
    var mode320: Int = 0

    // Game Tools
    var crosshair: Int = 0
    var dynamicCrosshair: Int = 0
    var sniperScope: Int = 0
    var sniperNight: Int = 0
    var fpsCounter: Int = 0
    var fpsCounterLegacy: Int = 0
    var stopwatch: Int = 0
    var gameTimer: Int = 0
    var blackStretch: Int = 0

    // Screen Light
    var lightMode: Int = 4
    var lightBrightness: Int = 9
    var lightTemp: Int = 1
    var lightColor: Int = 0

    // Back RGB Atmosphere Light (25款 27U)
    var backLightMode: Int = 0
    var backLightColor: Int = 0

    // Audio & System
    var soundOutput: Int = 0
    var osMajor: Int = 0
    var fullStateLoaded: Bool = false

    var effectiveHdr: Bool {
        hostHdr || monitorHdr || MonitorMappings.isHdrPictureMode(pictureScenario > 0 ? pictureScenario : pictureMode)
    }
}
