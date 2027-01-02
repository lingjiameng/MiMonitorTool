import Foundation
import Security

enum Device {
    static let cacheDir = "/data/data/mitv.service/cache"
    static let mtkJar = cacheDir + "/MtkDirectTool.jar"
    static let volJar = cacheDir + "/VolDirectTool.jar"
    static let ledJar = cacheDir + "/ColorfulLedTool.jar"

    static func generateRandomToken(length: Int = 10) -> String {
        let alphabet = Array("ABCDEFGHJKLMNPQRSTUVWXYZ23456789")
        var bytes = [UInt8](repeating: 0, count: length)
        _ = SecRandomCopyBytes(kSecRandomDefault, length, &bytes)
        return String(bytes.map { alphabet[Int($0) % alphabet.count] })
    }

    static func findResource(_ name: String, ext: String) -> String? {
        if let url = Bundle.main.url(forResource: name, withExtension: ext) {
            return url.path
        }
        let devPaths = [
            "Assets/\(name).\(ext)",
            "android/build/\(name).\(ext)",
        ]
        for p in devPaths where FileManager.default.fileExists(atPath: p) {
            return p
        }
        return nil
    }

    @discardableResult
    static func deployJarsOn(_ address: String) -> Bool {
        let jars = ["MtkDirectTool", "VolDirectTool", "ColorfulLedTool"]
        var cmds: [[String]] = []
        for jar in jars {
            guard let local = findResource(jar, ext: "jar") else { continue }
            let tmp = "/sdcard/\(jar).jar"
            if Adb.pushTo(address, local, tmp) {
                cmds.append(["cp", tmp, "\(cacheDir)/\(jar).jar"])
            }
        }
        if !cmds.isEmpty {
            Adb.tvServiceRunChainedOn(address, cmds, timeout: 8)
            return true
        }
        return false
    }

    static func deployJars() -> Bool {
        guard let addr = Config.adbAddress else { return false }
        return deployJarsOn(addr)
    }

    static func switchSourceAdb(_ id: Int) -> Bool {
        guard SourceItem.isValid(id) else { return false }
        _ = Adb.shell("am force-stop com.xiaomi.mitv.tvplayer")
        return Adb.shell(
            "am start -a com.xiaomi.mitv.tvplayer.EXTSRC_PLAY -n com.xiaomi.mitv.tvplayer/.ExternalSourceActivity --ei input \(id) -f 0x10000000"
        ) != nil
    }

    static func setBacklightAdb(_ value: Int) -> Bool {
        let v = max(1, min(100, value))
        guard Adb.tvServiceRun([
            "CLASSPATH=\(mtkJar)", "/system/bin/app_process", cacheDir,
            "MtkDirectTool", "set", "g_disp__disp_back_light", "\(v)", "3",
        ]) != nil else { return false }
        _ = Adb.shell("am broadcast -a com.xiaomi.mitv.action.PIC_MODE_CHANGED --ei picmode 7")
        _ = Adb.shell("settings put global xiaomi_picture_backlight \(v) && settings put global picture_backlight \(v)")
        return true
    }

    static func setVolumeAdb(_ percent: Int) -> Bool {
        let v = max(0, min(100, percent))
        return Adb.tvServiceRun([
            "CLASSPATH=\(volJar)", "/system/bin/app_process", cacheDir,
            "VolDirectTool", "set", "3", "\(v)",
        ]) != nil
    }

    static func toggleMuteAdb() -> Bool {
        Adb.shell("input keyevent KEYCODE_VOLUME_MUTE") != nil
    }

    static func sendKeyAdb(_ keycode: String) -> Bool {
        Adb.shell("input keyevent \(keycode)") != nil
    }

    static let adbSupportedParamKeys: Set<String> = [
        "backlight", "volume", "picture_mode", "local_dimming",
        "black_level", "contrast", "saturation", "hue", "sharpness",
        "crosshair", "fps_counter", "fps_counter_legacy", "black_stretch",
        "hdr_tone_mapping", "sound_output",
    ]

    static func setParamAdb(_ key: String, value: Int) -> Bool {
        switch key {
        case "backlight": return setBacklightAdb(value)
        case "volume": return setVolumeAdb(value)
        case "picture_mode":
            return Adb.shell("settings put global picture_mode \(value)") != nil
        case "local_dimming":
            let ok = Adb.tvServiceRun([
                "CLASSPATH=\(mtkJar)", "/system/bin/app_process", cacheDir,
                "MtkDirectTool", "set", "g_video__vid_local_dimming", "\(value)", "3",
            ]) != nil
            _ = Adb.shell("settings put global picture_local_dimming \(value)")
            _ = Adb.shell("am broadcast -a com.xiaomi.mitv.action.PIC_MODE_CHANGED --ei picmode 7")
            return ok
        case "black_level": return Adb.shell("settings put global picture_brightness \(value)") != nil
        case "contrast": return Adb.shell("settings put global picture_contrast \(value)") != nil
        case "saturation": return Adb.shell("settings put global picture_saturation \(value)") != nil
        case "hue": return Adb.shell("settings put global picture_hue \(value)") != nil
        case "sharpness": return Adb.shell("settings put global picture_sharpness \(value)") != nil
        case "crosshair":
            return Adb.shell("settings put global front_sight_index \(value) && am broadcast -a mitv.picture.change.picmode") != nil
        case "fps_counter":
            return Adb.shell("settings put global monitor_menu_fps_counter \(value) && am broadcast -a mitv.picture.change.picmode --user all") != nil
        case "fps_counter_legacy":
            return Adb.shell(
                "settings put global key_free_sync_frame_enable \(value == 1 ? 1 : 0) && " +
                "am broadcast -a mitv.picture.change.picmode --user all; " +
                "v=$(getprop ro.build.version.incremental); " +
                "case \"$v\" in OS[4-9]*|OS[1-9][0-9]*) " +
                "am startservice --user 0 -n com.xiaomi.mitv.tvplayer/com.xiaomi.mitv.tvplayer.service.TVPlayerService " +
                "-a com.xiaomi.intent.action.frameview ;; esac"
            ) != nil
        case "black_stretch":
            let v = max(0, min(3, value))
            let curStr = Adb.shell("settings get global picture_gamma_mode")?.trimmingCharacters(in: .whitespacesAndNewlines) ?? "0"
            let gammaMode = (Int(curStr) ?? 0) & 0xFF
            let packed = ((v & 0xFF) << 8) | gammaMode
            let ok = Adb.tvServiceRun([
                "CLASSPATH=\(mtkJar)", "/system/bin/app_process", cacheDir,
                "MtkDirectTool", "set", "g_video__vid_gamma_mode", "\(packed)", "3",
            ]) != nil
            _ = Adb.shell("settings put global picture_gamma_mode \(packed)")
            _ = Adb.shell("am broadcast -a com.xiaomi.mitv.action.PIC_MODE_CHANGED --ei picmode 7")
            return ok
        case "hdr_tone_mapping":
            let mtk = MonitorMappings.hdrToneUiToMtk(value)
            let ok = Adb.tvServiceRun([
                "CLASSPATH=\(mtkJar)", "/system/bin/app_process", cacheDir,
                "MtkDirectTool", "set", "g_video__vid_hdr_tone_mapping", "\(mtk)", "3",
            ]) != nil
            _ = Adb.shell("settings put global picture_hdr_tone_mapping \(value)")
            _ = Adb.shell("am broadcast -a com.xiaomi.mitv.action.PIC_MODE_CHANGED --ei picmode 7")
            return ok
        case "sound_output":
            return Adb.shell("settings put global mitv.settings.db.sound.device.output_device \(value)") != nil
        default:
            return false
        }
    }

    static func setBackLightAdb(mode: Int, color: Int) -> Bool {
        guard (0...5).contains(mode), (0...11).contains(color) else { return false }
        if mode == 5 {
            _ = Adb.shell("settings put global atmosphere_light_switcher 1; settings put global atmosphere_light_same_color 1; settings put global picture_pixel_report_en 1")
            return Adb.tvServiceRun(["CLASSPATH=\(mtkJar)", "/system/bin/app_process", cacheDir, "MtkDirectTool", "set", "g_video__pixel_report_en", "1", "3"]) != nil
        }
        _ = Adb.tvServiceRun(["CLASSPATH=\(mtkJar)", "/system/bin/app_process", cacheDir, "MtkDirectTool", "set", "g_video__pixel_report_en", "0", "3"])
        if mode == 0 {
            _ = Adb.shell("settings put global atmosphere_light_switcher 0; settings put global atmosphere_light_same_color 0; settings put global picture_pixel_report_en 0")
            return Adb.tvServiceRun(["CLASSPATH=\(ledJar)", "/system/bin/app_process", cacheDir, "ColorfulLedTool", "raw", "0", "1"]) != nil
        }
        var cmd = "settings put global atmosphere_light_switcher 1; settings put global atmosphere_light_same_color 0; settings put global picture_pixel_report_en 0; settings put global atmosphere_light_effect \(mode - 1)"
        if mode == 1 || mode == 2 {
            cmd += "; settings put global atmosphere_light_preset_color \(color)"
        }
        _ = Adb.shell(cmd)
        let hwColor = (mode == 1 || mode == 2) ? (color + 1) : 1
        return Adb.tvServiceRun(["CLASSPATH=\(ledJar)", "/system/bin/app_process", cacheDir, "ColorfulLedTool", "raw", "\(mode)", "\(hwColor)"]) != nil
    }

    private static func shellQuote(_ s: String) -> String {
        "'" + s.replacingOccurrences(of: "'", with: "'\\''") + "'"
    }

    static func quickQueryAdb(merging base: MonitorState = MonitorState()) -> (state: MonitorState, marketName: String)? {
        guard let out = Adb.shell(
            "echo SRC=$(settings get global mitv.tvplayer.hdmi.last.source);" +
            "echo BL=$(settings get global xiaomi_picture_backlight);" +
            "echo BL2=$(settings get global picture_backlight);" +
            "echo PM=$(settings get global picture_mode);" +
            "echo LD=$(settings get global picture_local_dimming);" +
            "echo VOL=$(cmd media_session volume --stream 3 --get 2>/dev/null | grep -oE 'volume is [0-9]+' | awk '{print $3}');" +
            "echo MN=$(getprop ro.product.marketname);" +
            "echo OS=$(getprop ro.build.version.incremental)"
        ) else { return nil }

        var s = base
        var hasBacklight = false
        var marketName = ""
        for line in out.split(separator: "\n") {
            let str = String(line).trimmingCharacters(in: .whitespacesAndNewlines)
            if str.hasPrefix("SRC="), let v = Int(str.dropFirst(4)), SourceItem.isValid(v) { s.source = v }
            else if str.hasPrefix("BL="), let v = Int(str.dropFirst(3)), (1...100).contains(v) { s.backlight = v; hasBacklight = true }
            else if str.hasPrefix("BL2="), !hasBacklight, let v = Int(str.dropFirst(4)), (1...100).contains(v) { s.backlight = v; hasBacklight = true }
            else if str.hasPrefix("PM="), let v = Int(str.dropFirst(3)), v >= 0 { s.pictureMode = v }
            else if str.hasPrefix("LD="), let v = Int(str.dropFirst(3)), (0...3).contains(v) { s.localDimming = v }
            else if str.hasPrefix("VOL="), let v = Int(str.dropFirst(4)), (0...100).contains(v) { s.volume = v }
            else if str.hasPrefix("MN=") { marketName = String(str.dropFirst(3)) }
            else if str.hasPrefix("OS=") {
                let major = MonitorMappings.parseOsMajorVersion(String(str.dropFirst(3)))
                if major > 0 { s.osMajor = major }
            }
        }
        return (s, marketName)
    }

    /// One-click ADB companion APK installer (works in ANY connection mode via explicit adbAddress).
    static func installCompanionApp(
        adbAddress: String,
        token: String,
        onProgress: @escaping (String) -> Void
    ) -> Result<Void, NSError> {
        func fail(_ msg: String) -> Result<Void, NSError> {
            .failure(NSError(domain: "GProControl", code: 1, userInfo: [NSLocalizedDescriptionKey: msg]))
        }
        guard Adb.binary() != nil else {
            return fail("未找到内置或本机 adb，请重新下载完整安装包")
        }
        guard let apkPath = findResource("GProControlBLE", ext: "apk") else {
            return fail("未找到内置的 GProControlBLE.apk")
        }

        onProgress("正在连接显示器 ADB (\(adbAddress))...")
        guard Adb.connectTo(adbAddress) else {
            return fail("无法连接显示器 ADB，请确认 IP 正确且显示器已开启「网络 ADB 调试」")
        }

        onProgress("正在推送并安装伴侣 App...")
        guard Adb.installApkOn(adbAddress, apkPath) else {
            return fail("APK 安装失败，请检查显示器屏幕是否弹出授权提示")
        }

        onProgress("正在部署底层控制组件...")
        deployJarsOn(adbAddress)

        onProgress("正在授予权限与保活白名单...")
        let pkg = "com.gprocontrol.ble"
        let perms = [
            "android.permission.BLUETOOTH_ADVERTISE",
            "android.permission.BLUETOOTH_CONNECT",
            "android.permission.BLUETOOTH_SCAN",
            "android.permission.POST_NOTIFICATIONS",
            "android.permission.WRITE_SECURE_SETTINGS",
        ]
        for p in perms {
            _ = Adb.shellOn(adbAddress, "pm grant \(pkg) \(p)")
        }
        _ = Adb.shellOn(adbAddress, "cmd deviceidle whitelist +\(pkg)")

        let accShort = "\(pkg)/.KeepAliveAccessibilityService"
        let acc = "\(pkg)/\(pkg).KeepAliveAccessibilityService"
        if let rawValue = Adb.shellOn(adbAddress, "settings get secure enabled_accessibility_services")
            ?? Adb.shellOn(adbAddress, "settings get secure enabled_accessibility_services") {
            let rawAcc = rawValue.trimmingCharacters(in: .whitespacesAndNewlines)
            let existingItems = (rawAcc.isEmpty || rawAcc == "null")
                ? []
                : rawAcc.split(separator: ":").map { String($0).trimmingCharacters(in: .whitespaces) }.filter { !$0.isEmpty }
            let hadSelf = existingItems.contains { $0 == acc || $0 == accShort }
            let withoutSelf = existingItems.filter { $0 != acc && $0 != accShort }.joined(separator: ":")
            if hadSelf {
                _ = Adb.shellOn(adbAddress, "settings put secure enabled_accessibility_services \(shellQuote(withoutSelf))")
                Thread.sleep(forTimeInterval: 0.5)
            }
            let next = withoutSelf.isEmpty ? acc : "\(withoutSelf):\(acc)"
            _ = Adb.shellOn(adbAddress, "settings put secure enabled_accessibility_services \(shellQuote(next))")
            _ = Adb.shellOn(adbAddress, "settings put secure accessibility_enabled 1")
        }

        onProgress("正在写入随机安全 Token 并启动服务...")
        let tokenHex = token.utf8.map { String(format: "%02x", $0) }.joined()
        let broadcastOut = Adb.shellOn(
            adbAddress,
            "am broadcast --include-stopped-packages " +
            "-n '\(pkg)/.MainActivity$TokenReceiver' " +
            "-a \(pkg).ACTION_SET_TOKEN --es token_hex \(tokenHex)"
        )
        guard let broadcastOut, broadcastOut.contains("result=-1") else {
            return fail("伴侣 App 已安装，但写入连接密钥未确认，请在显示器打开伴侣 App 后手动同步密钥")
        }
        _ = Adb.shellOn(adbAddress, "am start -n \(pkg)/\(pkg).MainActivity")
        if Config.connectionMode != .adb {
            Adb.killBundledServer()
        }

        onProgress("密钥已配置，正在尝试自动连接...")
        return .success(())
    }
}
