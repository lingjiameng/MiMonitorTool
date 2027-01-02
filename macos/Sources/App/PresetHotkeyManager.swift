import Carbon
import Foundation

private let kGProHotKeySignature: OSType = 0x4750524F // 'GPRO'

enum PresetHotkeyHelper {
    // Win32-compatible modifier bitmask stored in presets.json:
    // MOD_ALT = 1 (Option ⌥), MOD_CONTROL = 2 (Control ⌃), MOD_SHIFT = 4 (Shift ⇧), MOD_WIN = 8 (Command ⌘)
    static let modAlt: UInt32 = 1
    static let modControl: UInt32 = 2
    static let modShift: UInt32 = 4
    static let modCommand: UInt32 = 8

    static let modifierOptions: [(Int, String)] = [
        (0, "无"),
        (Int(modControl | modAlt), "⌃ + ⌥ (Control + Option)"),
        (Int(modCommand | modAlt), "⌘ + ⌥ (Command + Option)"),
        (Int(modCommand | modShift), "⌘ + ⇧ (Command + Shift)"),
        (Int(modControl | modShift), "⌃ + ⇧ (Control + Shift)"),
        (Int(modControl | modAlt | modShift), "⌃ + ⌥ + ⇧"),
        (Int(modCommand | modControl | modAlt), "⌘ + ⌃ + ⌥"),
    ]

    static let keyOptions: [(Int, String)] = {
        var list: [(Int, String)] = [(0, "无")]
        for d in 1...9 {
            list.append((0x30 + d, "\(d)"))
        }
        list.append((0x30, "0"))
        for f in 1...12 {
            list.append((0x6F + f, "F\(f)"))
        }
        for code in 0x41...0x5A {
            if let scalar = UnicodeScalar(code) {
                list.append((code, String(scalar)))
            }
        }
        return list
    }()

    static func isValid(_ hk: HotkeyBinding?) -> Bool {
        guard let hk, hk.modifiers != 0, hk.vk != 0 else { return false }
        return carbonKeyCode(from: hk.vk) != nil && carbonModifiers(from: hk.modifiers) != 0
    }

    static func formatDisplay(_ hk: HotkeyBinding?) -> String {
        guard let hk, hk.modifiers != 0, hk.vk != 0,
              let keyName = keyLabel(for: hk.vk) else { return "" }
        var out = ""
        if (hk.modifiers & modControl) != 0 { out += "⌃" }
        if (hk.modifiers & modAlt) != 0 { out += "⌥" }
        if (hk.modifiers & modShift) != 0 { out += "⇧" }
        if (hk.modifiers & modCommand) != 0 { out += "⌘" }
        return out + keyName
    }

    static func keyLabel(for vk: UInt32) -> String? {
        if vk >= 0x30 && vk <= 0x39 {
            return "\(vk - 0x30)"
        }
        if vk >= 0x41 && vk <= 0x5A, let scalar = UnicodeScalar(vk) {
            return String(scalar)
        }
        if vk >= 0x70 && vk <= 0x7B {
            return "F\(vk - 0x6F)"
        }
        return nil
    }

    static func carbonModifiers(from winMods: UInt32) -> UInt32 {
        var out: UInt32 = 0
        if (winMods & modAlt) != 0 { out |= UInt32(optionKey) }
        if (winMods & modControl) != 0 { out |= UInt32(controlKey) }
        if (winMods & modShift) != 0 { out |= UInt32(shiftKey) }
        if (winMods & modCommand) != 0 { out |= UInt32(cmdKey) }
        return out
    }

    static func carbonKeyCode(from vk: UInt32) -> UInt32? {
        switch vk {
        case 0x30: return UInt32(kVK_ANSI_0)
        case 0x31: return UInt32(kVK_ANSI_1)
        case 0x32: return UInt32(kVK_ANSI_2)
        case 0x33: return UInt32(kVK_ANSI_3)
        case 0x34: return UInt32(kVK_ANSI_4)
        case 0x35: return UInt32(kVK_ANSI_5)
        case 0x36: return UInt32(kVK_ANSI_6)
        case 0x37: return UInt32(kVK_ANSI_7)
        case 0x38: return UInt32(kVK_ANSI_8)
        case 0x39: return UInt32(kVK_ANSI_9)
        case 0x41: return UInt32(kVK_ANSI_A)
        case 0x42: return UInt32(kVK_ANSI_B)
        case 0x43: return UInt32(kVK_ANSI_C)
        case 0x44: return UInt32(kVK_ANSI_D)
        case 0x45: return UInt32(kVK_ANSI_E)
        case 0x46: return UInt32(kVK_ANSI_F)
        case 0x47: return UInt32(kVK_ANSI_G)
        case 0x48: return UInt32(kVK_ANSI_H)
        case 0x49: return UInt32(kVK_ANSI_I)
        case 0x4A: return UInt32(kVK_ANSI_J)
        case 0x4B: return UInt32(kVK_ANSI_K)
        case 0x4C: return UInt32(kVK_ANSI_L)
        case 0x4D: return UInt32(kVK_ANSI_M)
        case 0x4E: return UInt32(kVK_ANSI_N)
        case 0x4F: return UInt32(kVK_ANSI_O)
        case 0x50: return UInt32(kVK_ANSI_P)
        case 0x51: return UInt32(kVK_ANSI_Q)
        case 0x52: return UInt32(kVK_ANSI_R)
        case 0x53: return UInt32(kVK_ANSI_S)
        case 0x54: return UInt32(kVK_ANSI_T)
        case 0x55: return UInt32(kVK_ANSI_U)
        case 0x56: return UInt32(kVK_ANSI_V)
        case 0x57: return UInt32(kVK_ANSI_W)
        case 0x58: return UInt32(kVK_ANSI_X)
        case 0x59: return UInt32(kVK_ANSI_Y)
        case 0x5A: return UInt32(kVK_ANSI_Z)
        case 0x70: return UInt32(kVK_F1)
        case 0x71: return UInt32(kVK_F2)
        case 0x72: return UInt32(kVK_F3)
        case 0x73: return UInt32(kVK_F4)
        case 0x74: return UInt32(kVK_F5)
        case 0x75: return UInt32(kVK_F6)
        case 0x76: return UInt32(kVK_F7)
        case 0x77: return UInt32(kVK_F8)
        case 0x78: return UInt32(kVK_F9)
        case 0x79: return UInt32(kVK_F10)
        case 0x7A: return UInt32(kVK_F11)
        case 0x7B: return UInt32(kVK_F12)
        default: return nil
        }
    }
}

/// Registers global macOS hotkeys via Carbon RegisterEventHotKey (no Accessibility permission required).
final class PresetHotkeyManager {
    var onTrigger: ((String) -> Void)?

    private var eventHandler: EventHandlerRef?
    private var hotKeyRefs: [EventHotKeyRef] = []
    private var idToPresetId: [UInt32: String] = [:]

    init() {
        installHandler()
    }

    deinit {
        unregisterAll()
        if let handler = eventHandler {
            RemoveEventHandler(handler)
            eventHandler = nil
        }
    }

    private func installHandler() {
        var eventType = EventTypeSpec(
            eventClass: OSType(kEventClassKeyboard),
            eventKind: UInt32(kEventHotKeyPressed)
        )
        let selfPtr = Unmanaged.passUnretained(self).toOpaque()
        let callback: EventHandlerUPP = { _, event, userData in
            guard let event, let userData else { return OSStatus(eventNotHandledErr) }
            var hkId = EventHotKeyID()
            let status = GetEventParameter(
                event,
                EventParamName(kEventParamDirectObject),
                EventParamType(typeEventHotKeyID),
                nil,
                MemoryLayout<EventHotKeyID>.size,
                nil,
                &hkId
            )
            guard status == noErr, hkId.signature == kGProHotKeySignature else {
                return OSStatus(eventNotHandledErr)
            }
            let manager = Unmanaged<PresetHotkeyManager>.fromOpaque(userData).takeUnretainedValue()
            manager.handleHotKey(id: hkId.id)
            return noErr
        }
        InstallEventHandler(
            GetApplicationEventTarget(),
            callback,
            1,
            &eventType,
            selfPtr,
            &eventHandler
        )
    }

    func unregisterAll() {
        for ref in hotKeyRefs {
            UnregisterEventHotKey(ref)
        }
        hotKeyRefs.removeAll()
        idToPresetId.removeAll()
    }

    func sync(presets: [PresetGroup], extra: [(id: String, binding: HotkeyBinding)] = []) {
        unregisterAll()
        var nextId: UInt32 = 1
        var seenCombos = Set<UInt64>()

        func register(id: String, hk: HotkeyBinding) {
            guard let keyCode = PresetHotkeyHelper.carbonKeyCode(from: hk.vk) else { return }
            let mods = PresetHotkeyHelper.carbonModifiers(from: hk.modifiers)
            guard mods != 0 else { return }

            let comboKey = (UInt64(mods) << 32) | UInt64(keyCode)
            guard seenCombos.insert(comboKey).inserted else { return }

            var ref: EventHotKeyRef?
            let hkId = EventHotKeyID(signature: kGProHotKeySignature, id: nextId)
            let status = RegisterEventHotKey(
                keyCode,
                mods,
                hkId,
                GetApplicationEventTarget(),
                0,
                &ref
            )
            if status == noErr, let ref {
                hotKeyRefs.append(ref)
                idToPresetId[nextId] = id
                nextId += 1
            }
        }

        for preset in presets {
            if let hk = preset.hotkey {
                register(id: preset.id, hk: hk)
            }
        }
        for item in extra {
            register(id: item.id, hk: item.binding)
        }
    }

    fileprivate func handleHotKey(id: UInt32) {
        guard let presetId = idToPresetId[id] else { return }
        DispatchQueue.main.async { [weak self] in
            self?.onTrigger?(presetId)
        }
    }
}
