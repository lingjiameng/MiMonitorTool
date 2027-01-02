import Foundation

var passed = 0
func check(_ cond: Bool, _ msg: String, file: String = #file, line: Int = #line) {
    if !cond {
        fputs("FAIL [\(file):\(line)]: \(msg)\n", stderr)
        exit(1)
    }
    passed += 1
}

// 1. Model detection & EDID priority
check(MonitorModel.detect(edidProductCode: "XMI300A") == .redmiGPro32U_2026, "XMI300A -> 32U 2026")
check(MonitorModel.detect(reportedModelId: "27u_2025", edidProductCode: "XMI300A") == .redmiGPro32U_2026, "EDID overrides stale modelId")
check(MonitorModel.detect(edidProductCode: "XMI3009") == .redmiGPro27U_2026, "XMI3009 -> 27U 2026")
check(MonitorModel.detect(edidProductCode: "XMI27B3") == .redmiGPro27U_2025, "XMI27B3 -> 27U 2025")
check(MonitorModel.detect(androidMarketName: "REDMI显示器G Pro 32U") == .redmiGPro32U_2026, "marketName 32U")
check(MonitorModel.detect() == .auto, "empty -> auto")

check(!MonitorModel.redmiGPro27U_2025.capabilities.hasUsbC, "27U 2025 has no USB-C")
check(!MonitorModel.redmiGPro27U_2025.capabilities.hasEarc, "27U 2025 has no eARC")
check(!MonitorModel.redmiGPro27U_2025.capabilities.hasGameTimer, "27U 2025 has no game timer")
check(!MonitorModel.redmiGPro27U_2025.capabilities.hasStopwatch, "27U 2025 has no stopwatch")
check(MonitorModel.redmiGPro27U_2025.capabilities.fpsBinaryOnly, "27U 2025 uses binary FPS")
check(MonitorModel.redmiGPro27U_2025.capabilities.hasBackRgbLight, "27U 2025 uses back RGB light")
check(!MonitorModel.redmiGPro27U_2025.capabilities.hasDynamicDefinition, "27U 2025 has no dynamic definition")
check(!MonitorModel.redmiGPro27U_2025.capabilities.hasBlackStretch, "27U 2025 has no blackStretch")
check(MonitorModel.redmiGPro27U_2026.capabilities.hasUsbC, "27U 2026 has USB-C")
check(MonitorModel.redmiGPro27U_2026.capabilities.hasDynamicDefinition, "27U 2026 has dynamic definition")
check(MonitorModel.redmiGPro27U_2026.capabilities.hasBlackStretch, "27U 2026 has blackStretch")
check(!MonitorModel.redmiGPro27U_2026.capabilities.hasBackRgbLight, "27U 2026 uses bottom screen light")
check(MonitorModel.redmiGPro32U_2026.capabilities.hasEarc, "32U 2026 has eARC")
check(MonitorModel.redmiGPro32U_2026.capabilities.hasBlackStretch, "32U 2026 has blackStretch")

check(MonitorMappings.hdrToneUiToMtk(0) == 5, "HDR tone HGIG -> 5")
check(MonitorMappings.hdrToneUiToMtk(1) == 0, "HDR tone 层次 -> 0")
check(MonitorMappings.hdrToneUiToMtk(2) == 2, "HDR tone 动态 -> 2")
check(MonitorMappings.hdrToneUiToMtk(3) == 1, "HDR tone 明亮 -> 1")
check(MonitorMappings.parseOsMajorVersion("OS4.0.12.0") == 4, "parseOsMajorVersion OS4")
check(MonitorMappings.parseOsMajorVersion("os3.0.1") == 3, "parseOsMajorVersion os3")
check(MonitorMappings.parseOsMajorVersion("OS12.1.0") == 12, "parseOsMajorVersion OS12")
check(MonitorMappings.parseOsMajorVersion("14") == 0, "parseOsMajorVersion non-OS")
check(MonitorMappings.parseOsMajorVersion("") == 0, "parseOsMajorVersion empty")

do {
    var state = MonitorState()
    state.pictureScenario = 0
    state.pictureMode = 17
    check(state.effectiveHdr, "custom HDR movie")
    state.pictureMode = 14
    check(!state.effectiveHdr, "custom SDR standard")
    state.pictureScenario = 17
    check(state.effectiveHdr, "explicit HDR scene")
    state.pictureScenario = 14
    state.pictureMode = 17
    check(!state.effectiveHdr, "explicit SDR scene")
}

// 2. Endpoint normalization
check(Config.normalizeLan("192.168.1.100") == "192.168.1.100:27892", "normalizeLan default port")
check(Config.normalizeLan("192.168.1.100:27892") == "192.168.1.100:27892", "normalizeLan explicit port")
check(Config.normalizeAdb("192.168.1.100") == "192.168.1.100:5555", "normalizeAdb default port")
check(Config.normalizeLan("bad-host") == nil, "invalid IP rejected")

// 3. Protocol encode / decode & LineBuffer
check(CompanionProtocol.Command.auth("ABC1234567").encodeLine() == "AUTH ABC1234567\n", "auth encode")
check(CompanionProtocol.Command.auth("bad\ntoken").encodeLine() == nil, "auth rejects newline")
check(CompanionProtocol.Command.source(29).encodeLine() == "SOURCE 29\n", "source encode")
check(CompanionProtocol.Command.source(99).encodeLine() == nil, "invalid source rejected")
check(CompanionProtocol.Command.atmos(1, 11).encodeLine() == "ATMOS 1 11\n", "atmos encode")
check(CompanionProtocol.Command.atmos(6, 0).encodeLine() == nil, "invalid atmos mode rejected")
check(CompanionProtocol.Command.atmos(1, 12).encodeLine() == nil, "invalid atmos color rejected")

var buf = CompanionProtocol.LineBuffer()
let sample = "{\"ok\":true,\"cmd\":\"FULLSTATE\",\"source\":29,\"backlight\":78,\"volume\":34,\"soundOutput\":8,\"productModel\":\"MiTV-MFFU1\",\"osMajor\":4,\"fpsCounterLegacy\":1,\"backLightMode\":5,\"backLightColor\":11,\"blackStretch\":3}\n"
let lines = buf.append(Data(sample.utf8))
check(lines.count == 1, "line buffer splits newline")
if let resp = CompanionProtocol.Response.decode(lines[0]) {
    check(resp.ok && resp.cmd == .fullState, "decoded ok & cmd")
    check(resp.source == 29 && resp.backlight == 78 && resp.soundOutput == 8, "decoded fields")
    check(resp.productModel == "MiTV-MFFU1", "decoded productModel")
    check(resp.osMajor == 4, "decoded osMajor")
    check(resp.fpsCounterLegacy == 1 && resp.backLightMode == 5 && resp.backLightColor == 11, "decoded 25-model fields")
    check(resp.blackStretch == 3, "decoded blackStretch")
    var state = MonitorState()
    resp.apply(to: &state)
    check(state.fullStateLoaded && state.backlight == 78 && state.soundOutput == 8, "apply to state")
    check(state.osMajor == 4 && state.fpsCounterLegacy == 1 && state.backLightMode == 5 && state.backLightColor == 11 && state.blackStretch == 3, "apply model fields")
} else {
    check(false, "failed to decode FULLSTATE")
}

// 4. PresetStore
let store = PresetStore()
check(store.presets.count == 4, "4 built-in presets")
if let cinema = store.find(id: "cinema") {
    check(cinema.systemHdrAction == .forceHdr, "cinema defaults to forceHdr")
    let payload = cinema.composePayload(isHdr: true)
    check(payload["picture_mode"] == 17 && payload["local_dimming"] == 3, "cinema HDR slot")
} else {
    check(false, "cinema preset missing")
}

// 5. VolumeKeyPolicy & Accelerator
var policy = VolumeKeyPolicy()
let upDown = VolumeKeyEvent(keyCode: VolumeKeyPolicy.keySoundUp, state: .down, isRepeat: false, modifiers: [])
check(policy.decide(event: upDown, shouldCapture: true) == .consume(VolumeKeyAction(key: .up, isRepeat: false)), "capture volume up")
let optUp = VolumeKeyEvent(keyCode: VolumeKeyPolicy.keySoundUp, state: .down, isRepeat: false, modifiers: [.option])
check(policy.decide(event: optUp, shouldCapture: true) == .passThroughStrippingOption, "option bypasses capture")

// Option-for-monitor reversed mode
var revPolicy = VolumeKeyPolicy()
check(revPolicy.decide(event: upDown, shouldCapture: true, mode: .optionForMonitor) == .passThrough, "plain volume passes through in optionForMonitor")
check(revPolicy.decide(event: optUp, shouldCapture: true, mode: .optionForMonitor) == .consume(VolumeKeyAction(key: .up, isRepeat: false)), "option+volume captured in optionForMonitor")
let upUp = VolumeKeyEvent(keyCode: VolumeKeyPolicy.keySoundUp, state: .up, isRepeat: false, modifiers: [])
check(revPolicy.decide(event: upUp, shouldCapture: true, mode: .optionForMonitor) == .consume(nil), "paired key-up consumed in optionForMonitor")

var acc = VolumeStepAccelerator()
check(acc.nextStep(direction: 1, isRepeat: false, now: 1.0) == 1, "step 1")
check(acc.nextStep(direction: 1, isRepeat: false, now: 1.1) == 1, "step 2")
check(acc.nextStep(direction: 1, isRepeat: false, now: 1.2) == 2, "step 3 accelerates")

// 6. SemVer & UpdateChecker
check(SemVer.isNewer(current: "1.2.1", candidate: "1.2.2"), "1.2.2 > 1.2.1")
check(SemVer.isNewer(current: "1.2.2-beta.1", candidate: "1.2.2"), "stable > beta")
check(!SemVer.isNewer(current: "1.2.2-beta.1", candidate: "1.2.1"), "beta not downgraded to older stable")
check(!SemVer.isNewer(current: "1.2.2", candidate: "1.2.2-beta.1"), "stable not downgraded to beta")
check(SemVer.isNewer(current: "1.2.2-beta.2", candidate: "1.2.2-beta.10"), "numeric prerelease ordering")

let sampleReleaseJSON = """
{
  "tag_name": "v1.2.2",
  "name": "GProControl v1.2.2",
  "html_url": "https://github.com/lingjiameng/MiMonitorTool/releases/tag/v1.2.2",
  "prerelease": false,
  "draft": false
}
""".data(using: .utf8)!
if let parsedRel = UpdateChecker.parseReleaseJSON(sampleReleaseJSON) {
    check(parsedRel.version == "1.2.2", "parsed release version")
    check(!parsedRel.prerelease && !parsedRel.draft, "release is stable")
    check(parsedRel.htmlUrl == "https://github.com/lingjiameng/MiMonitorTool/releases/tag/v1.2.2", "parsed release url")
} else {
    check(false, "failed to parse GitHub release JSON")
}

// 7. v2 Preset Schema, Seamless Upgrade, Options, Export/Import & Golden GPROU Vector
do {
    let fm = FileManager.default
    let tmpDir = fm.temporaryDirectory.appendingPathComponent("gpro_macos_v2_test_\(UUID().uuidString)")
    try fm.createDirectory(at: tmpDir, withIntermediateDirectories: true)
    defer { try? fm.removeItem(at: tmpDir) }

    // 7a. v1-macOS file seamless upgrade + backup + v2 reload
    let v1MacJson = """
    {
      "version": 1,
      "activePresetId": "night",
      "presets": [{
        "id": "night",
        "name": "Mac夜间",
        "systemHdr": "hdr",
        "sdr": { "picture_mode": 14, "backlight": 22 },
        "hdr": { "picture_mode": 18, "backlight": 35 },
        "shared": { "crosshair": 0, "light_mode": 0, "light_brightness": 4, "volume": 60 }
      }]
    }
    """
    let fileURL = tmpDir.appendingPathComponent("presets.json")
    let bakURL = tmpDir.appendingPathComponent("presets.v1.bak.json")
    try Data(v1MacJson.utf8).write(to: fileURL)

    let migratedMac = PresetStore()
    migratedMac.load(from: fileURL)
    check(migratedMac.loadedVersion == 2, "migrated macOS version == 2")
    check(migratedMac.activePresetId == "night", "activePresetId preserved")
    if let p = migratedMac.find(id: "night") {
        check(p.systemHdrAction == .forceHdr, "systemHdr string preserved")
        check(p.options.picture && p.options.gameTools && p.options.screenLight && p.options.audio, "legacy options inferred")
        check(!p.options.displaySync && !p.options.inputSource, "unpresent legacy options stay false")
    } else {
        check(false, "migrated Mac preset missing")
    }
    check(fm.fileExists(atPath: bakURL.path), "v1 backup file created")
    check((try? String(contentsOf: bakURL, encoding: .utf8)) == v1MacJson, "v1 backup matches raw bytes")
    if let upgradedText = try? String(contentsOf: fileURL, encoding: .utf8) {
        check(upgradedText.contains("\"version\" : 2") || upgradedText.contains("\"version\":2"), "upgraded file has version 2")
    } else {
        check(false, "failed reading upgraded presets.json")
    }

    // 7b. v1-Windows JSON cross-platform load
    let v1WinJson = """
    {"version":1,"activePresetId":"cinema","baseline":{"id":"__baseline__","name":"无预设","systemHdr":0,"sdrPopulated":true,"sdrPicture":{"picture_mode":14,"backlight":50},"hdrPopulated":false,"hdrPicture":{},"shared":{}},"presets":[{"id":"cinema","name":"影院","icon":"E714","showInQuickPanel":true,"systemHdr":2,"options":{"picture":true,"displaySync":false,"gameTools":false,"screenLight":true,"audio":false,"inputSource":false},"hotkey":{"modifiers":3,"vk":51},"sdrPopulated":true,"sdrPicture":{"picture_mode":9,"backlight":60},"hdrPopulated":true,"hdrPicture":{"picture_mode":17,"backlight":100,"local_dimming":3},"shared":{"light_mode":1,"volume":80}}]}
    """
    let winURL = tmpDir.appendingPathComponent("win_presets.json")
    try Data(v1WinJson.utf8).write(to: winURL)
    let winLoaded = PresetStore()
    winLoaded.load(from: winURL)
    check(winLoaded.baseline != nil, "Windows baseline preserved")
    if let c = winLoaded.find(id: "cinema") {
        check(c.systemHdrAction == .forceHdr, "Windows int systemHdr 2 -> forceHdr")
        check(c.hotkey == HotkeyBinding(modifiers: 3, vk: 51), "Windows hotkey preserved")
        let payload = c.composePayload(isHdr: true)
        check(payload["local_dimming"] == 3 && payload["light_mode"] == 1, "enabled groups included")
        check(payload["volume"] == nil, "disabled audio group excluded from payload")
        let picOnly = c.composePictureSlotPayload(isHdr: true)
        check(picOnly["local_dimming"] == 3 && picOnly["light_mode"] == nil, "picture slot payload excludes shared")
    } else {
        check(false, "Windows cinema preset missing")
    }

    // 7c. Golden GPROU share code vector (identical to C++ CoreTests.cpp)
    let golden = PresetGroup(
        id: "secret_id",
        name: "夜间护眼",
        systemHdr: "sdr",
        options: PresetOptions(picture: true, displaySync: false, gameTools: false, screenLight: true, audio: false, inputSource: false),
        hotkey: HotkeyBinding(modifiers: 3, vk: 52),
        sdr: [
            "picture_mode": 14, "backlight": 22, "color_temp": 3,
            "red_gain": 1020, "green_gain": 1000, "blue_gain": 950,
            "local_dimming": 1, "gamut": 3,
            "hdr_tone_mapping": 1,
        ],
        hdr: [
            "picture_mode": 18, "backlight": 40,
            "local_dimming": 2, "hdr_tone_mapping": 0,
        ],
        shared: [
            "light_mode": 0, "light_brightness": 4, "light_temp": 2,
            "volume": 55,
        ]
    )
    let expectedGolden = "GPROU:EQMECQzlpJzpl7TmiqTnnLwHAxYJAwr8BwvoBwy2Bw0BEwMBAygDKwAsBC0Cjwk"
    let encoded = PresetShareCodec.encode(golden, sourceModel: .redmiGPro32U_2026, sourceOsMajor: 4)
    check(encoded == expectedGolden, "golden GPROU share code matches C++ vector")
    check(encoded.count <= 80, "golden share code is compact")

    let prose = PresetShareCodec.decode("我的32U调色作业：\(encoded) 亲测很护眼！")
    check(prose.result != nil, "prose share code decoded")
    if let (dp, meta) = prose.result {
        check(meta.sourceModel == .redmiGPro32U_2026 && meta.sourceOsMajor == 4 && !meta.unknownSourceModel, "golden metadata")
        check(dp.name == "夜间护眼" && dp.systemHdrAction == .forceSdr, "golden decoded fields")
        check(dp.sdr["red_gain"] == 1020 && dp.sdr["contrast"] == 50 && dp.sdr["hdr_tone_mapping"] == nil && dp.shared["volume"] == nil, "defaults expanded and sanitization enforced")
        check(dp.hdr["backlight"] == 40 && dp.hdr["local_dimming"] == 2 && dp.hdr["red_gain"] == nil, "HDR defaults expanded without leaking RGB gains")
        check(dp.shared["light_mode"] == 0 && dp.shared["light_brightness"] == 4 && dp.shared["light_temp"] == 2 && dp.shared["light_color"] == nil, "lighting branch sub-keys restored cleanly")
    }

    let cut = encoded.index(encoded.startIndex, offsetBy: 28)
    let wrapped = String(encoded[..<cut]) + "\r\n  " + String(encoded[cut...])
    check(PresetShareCodec.decode("看这里：\n\(wrapped)\n结束").result?.0.name == "夜间护眼", "wrapped share code decoded")

    var mutatedCrc = Array(encoded)
    let crcIdx = mutatedCrc.count - 2
    mutatedCrc[crcIdx] = mutatedCrc[crcIdx] == "k" ? "l" : "k"
    check(PresetShareCodec.decode(String(mutatedCrc)).result == nil, "mutated CRC share code rejected")
    var mutatedPayload = Array(encoded)
    mutatedPayload[12] = mutatedPayload[12] == "z" ? "y" : "z"
    check(PresetShareCodec.decode(String(mutatedPayload)).result == nil, "mutated payload share code rejected")
    check(PresetShareCodec.decode(String(encoded.dropLast())).result == nil, "truncated share code rejected")
    check(PresetShareCodec.decode("普通文本").error == "未找到 GPROU: 分享码", "missing prefix error")

    let futureKey = PresetShareCodec.decode("GPROU:EAMECQzlpJzpl7TmiqTnnLwDAQ4DFsgqAAErAMyH")
    check(futureKey.result?.1.sourceModel == .redmiGPro32U_2026 && futureKey.result?.1.sourceOsMajor == 4, "future key metadata")
    check(futureKey.result?.0.sdr["backlight"] == 22 && futureKey.result?.0.shared.count == 1, "unknown keyId skipped cleanly")

    let futureTlv = PresetShareCodec.decode("GPROU:GQMECQzlpJzpl7TmiqTnnLwCAQ4DFgABKwABBG5vdGUCAgECIXs")
    check(futureTlv.result != nil, "future TLV extension decoded")
    if let (tp, tmeta) = futureTlv.result {
        check(tmeta.sourceModel == .redmiGPro32U_2026 && tmeta.sourceOsMajor == 4 && !tmeta.unknownSourceModel, "future TLV metadata")
        check(tp.systemHdrAction == .forceSdr && tp.sdr["backlight"] == 22 && tp.shared["light_mode"] == 0, "future TLV fields preserved")
    }

    let unknownModelCode = "GPROU:EGMFCQzmnKrmnaXmnLrlnosCAQ4DFgABKwAgXw"
    let unkDecoded = PresetShareCodec.decode(unknownModelCode)
    check(unkDecoded.result?.1.sourceModel == .auto && unkDecoded.result?.1.unknownSourceModel == true && unkDecoded.result?.1.sourceOsMajor == 5, "unknown future model metadata")
    check(unkDecoded.result?.0.sdr["backlight"] == 22 && unkDecoded.result?.0.shared["light_mode"] == 0, "unknown future model params preserved")

    let futureModelStore = PresetStore()
    let unkImp = futureModelStore.importFromShareCode(unknownModelCode, targetModel: .redmiGPro32U_2026, targetOsMajor: 4)
    check(unkImp.ok && unkImp.unknownSourceModel && unkImp.sourceModel == .auto && unkImp.sourceOsMajor == 5 && unkImp.modelMismatch && unkImp.osMismatch, "unknown future model import warnings")
    check(futureModelStore.find(id: unkImp.importedIds[0])?.sdr["backlight"] == 22, "unknown future model imported")

    check(PresetShareCodec.decode("GPROU:IAMEAQAAAAA-JA").error == "分享码版本较新，请升级 GProControl 后导入", "future version detected")

    // 7d. Export/Import append-merge, OS/model mismatch & capability filtering
    let target25 = PresetStore()
    let origCount = target25.presets.count
    let src32uJson = """
    {"format":"gpro-presets","version":2,"sourceModel":"32u_2026","sourceOs":"OS4","presets":[{"name":"日常办公","systemHdr":"unchanged","options":{"picture":true,"displaySync":true,"gameTools":true,"screenLight":true,"audio":true,"inputSource":true},"sdr":{"picture_mode":14,"backlight":200,"color_temp":99,"dynamic_definition":1},"hdr":{},"shared":{"black_stretch":3,"light_mode":1,"source":30,"sound_output":8,"game_timer":60}}]}
    """
    let imp = target25.importFromJson(src32uJson, targetModel: .redmiGPro27U_2025, targetOsMajor: 3)
    check(imp.ok && imp.modelMismatch && !imp.unknownSourceModel && imp.sourceModel == .redmiGPro32U_2026, "import metadata")
    check(imp.sourceOsMajor == 4 && imp.osMismatch, "import sourceOs mismatch")
    check(imp.droppedUnsupportedKeys >= 5, "unsupported 32U keys dropped on 27U 2025")
    check(target25.presets.count == origCount + 1, "append-merge keeps originals")
    check(imp.importedNames.first == "日常办公 (2)", "duplicate name disambiguated")
    if let addedId = imp.importedIds.first, let added = target25.find(id: addedId) {
        check(added.sdr["backlight"] == 100 && added.sdr["color_temp"] == nil, "value clamping and invalid enum drop")
        check(added.sdr["black_stretch"] == nil && added.shared["black_stretch"] == nil && added.shared["light_mode"] == nil && added.shared["source"] == nil, "capability filtering enforced")
    } else {
        check(false, "imported preset missing")
    }
    let unkModelJson = """
    {"format":"gpro-presets","version":2,"sourceModel":"40u_2027","sourceOs":5,"presets":[{"name":"未来预设","systemHdr":"unchanged","options":{"picture":true},"sdr":{"picture_mode":14,"backlight":50},"hdr":{},"shared":{}}]}
    """
    let unkJsonImp = target25.importFromJson(unkModelJson, targetModel: .redmiGPro27U_2025, targetOsMajor: 3)
    check(unkJsonImp.ok && unkJsonImp.unknownSourceModel && unkJsonImp.modelMismatch && unkJsonImp.sourceOsMajor == 5 && unkJsonImp.osMismatch, "unknown JSON model & int sourceOs")
    check(!target25.importFromJson("{\"presets\":[123,\"bad\"]}", targetModel: .auto).ok, "malformed presets array rejected without crash")
    let expJson = target25.exportPresetsToJson(sourceModel: .redmiGPro32U_2026, sourceOsMajor: 4)
    check(expJson.contains("gpro-presets") && expJson.contains("\"sourceOs\" : \"OS4\"") && !expJson.contains("hotkey") && !expJson.contains("showInQuickPanel"), "export includes sourceOs and omits hotkey/showInQuickPanel")
    let expJsonNoOs = target25.exportPresetsToJson(sourceModel: .redmiGPro32U_2026)
    check(!expJsonNoOs.contains("sourceOs"), "export omits sourceOs when 0")

    // 7e. Batch multi-code GPROU share-code decoding & import
    let secondShare = PresetGroup(
        id: "office_share",
        name: "日常办公",
        systemHdr: "unchanged",
        options: PresetOptions(picture: true, displaySync: false, gameTools: true, screenLight: false, audio: false, inputSource: false),
        sdr: ["picture_mode": 14, "backlight": 45],
        hdr: [:],
        shared: ["black_stretch": 2, "game_timer": 60]
    )
    let encoded2 = PresetShareCodec.encode(secondShare, sourceModel: .redmiGPro32U_2026, sourceOsMajor: 4)

    // Two distinct presets in one prose block
    let batchStore1 = PresetStore()
    let b1 = batchStore1.importFromShareCode("办公：\(encoded2)\n观影：\(encoded)", targetModel: .redmiGPro32U_2026, targetOsMajor: 4)
    check(b1.ok && b1.importedIds.count == 2 && !b1.osMismatch && b1.sourceOsMajor == 4, "batch imported 2 presets from prose")
    check(b1.importedNames == ["日常办公 (2)", "夜间护眼 (2)"], "batch deduplicated names")
    check(batchStore1.find(id: b1.importedIds[0])?.sdr["backlight"] == 45, "first batch preset backlight")
    check(batchStore1.find(id: b1.importedIds[0])?.sdr["black_stretch"] == nil && batchStore1.find(id: b1.importedIds[0])?.shared["black_stretch"] == 2, "first batch preset black_stretch in shared")
    check(batchStore1.find(id: b1.importedIds[1])?.sdr["red_gain"] == 1020, "second batch preset red_gain")

    // Two line-wrapped codes stacked directly on consecutive lines
    let cut1 = encoded.index(encoded.startIndex, offsetBy: 26)
    let wrapped1 = String(encoded[..<cut1]) + "\n" + String(encoded[cut1...])
    let cut2 = encoded2.index(encoded2.startIndex, offsetBy: 20)
    let wrapped2 = String(encoded2[..<cut2]) + "\r\n  " + String(encoded2[cut2...])
    let wrappedAll = PresetShareCodec.decodeAll(wrapped1 + "\n" + wrapped2)
    check(wrappedAll.results.count == 2 && wrappedAll.results[0].0.name == "夜间护眼" && wrappedAll.results[1].0.name == "日常办公", "consecutive wrapped codes decoded separately")

    // Mixed truncated + valid code
    let batchStore2 = PresetStore()
    let corruptPrefix = String(encoded.dropLast(5)) + "\n" + encoded2
    let b2 = batchStore2.importFromShareCode(corruptPrefix, targetModel: .redmiGPro32U_2026)
    check(b2.ok && b2.importedIds.count == 1 && b2.importedNames.first == "日常办公 (2)", "truncated first code does not block valid second code")

    // Cross-model & OS mismatch + dropped keys + duplicate names
    let batch25 = PresetStore()
    let b3 = batch25.importFromShareCode("\(encoded2) \(encoded)", targetModel: .redmiGPro27U_2025, targetOsMajor: 3)
    check(b3.ok && b3.importedIds.count == 2 && b3.modelMismatch && b3.sourceModel == .redmiGPro32U_2026 && b3.osMismatch && b3.sourceOsMajor == 4, "batch cross-model & OS metadata")
    check(b3.droppedUnsupportedKeys >= 5, "batch dropped unsupported 32U keys on 27U 2025")
    check(b3.importedNames == ["日常办公 (2)", "夜间护眼 (2)"], "batch cross-model deduplicated names")

    // 7f. Same-machine 27U (2025) export/share-text round-trip (no unsupported keys leaked)
    let store25 = PresetStore()
    let fpsShare25 = store25.exportShareText(id: "fps", sourceModel: .redmiGPro27U_2025, sourceOsMajor: 0) ?? ""
    let nightShare25 = store25.exportShareText(id: "night", sourceModel: .redmiGPro27U_2025, sourceOsMajor: 0) ?? ""
    check(fpsShare25.hasPrefix("【Redmi G Pro 27U (2025) · FPS 竞技】 GPROU:"), "27U 2025 share text label")
    let autoLabel = PresetShareCodec.formatShareText(presetName: "FPS 竞技", shareCode: encoded2, sourceModel: .auto)
    check(autoLabel.hasPrefix("【FPS 竞技】 GPROU:"), "auto model share text label")

    let decodedFps25 = PresetShareCodec.decode(fpsShare25)
    check(decodedFps25.result != nil, "27U 2025 labeled share text decoded")
    if let (dp25, _) = decodedFps25.result {
        check(dp25.shared["fps_counter"] == nil && dp25.shared["light_mode"] == nil && dp25.shared["light_brightness"] == nil && dp25.shared["light_temp"] == nil && dp25.shared["light_color"] == nil, "27U 2025 share code omits unsupported keys")
    }

    let fpsJson25 = store25.exportPresetsToJson(ids: ["fps"], sourceModel: .redmiGPro27U_2025, sourceOsMajor: 0)
    check(!fpsJson25.contains("\"fps_counter\"") && !fpsJson25.contains("\"light_mode\"") && !fpsJson25.contains("\"light_brightness\"") && !fpsJson25.contains("\"light_temp\"") && !fpsJson25.contains("\"light_color\""), "27U 2025 JSON omits unsupported keys")

    let reimport25 = PresetStore()
    let riShare = reimport25.importFromShareCode(fpsShare25, targetModel: .redmiGPro27U_2025, targetOsMajor: 0)
    check(riShare.ok && riShare.droppedUnsupportedKeys == 0 && !riShare.modelMismatch, "27U 2025 share text round-trip has zero drops")
    let riJson = reimport25.importFromJson(fpsJson25, targetModel: .redmiGPro27U_2025, targetOsMajor: 0)
    check(riJson.ok && riJson.droppedUnsupportedKeys == 0 && !riJson.modelMismatch, "27U 2025 JSON round-trip has zero drops")
    let riBatch = reimport25.importFromShareCode("\(fpsShare25)\n\(nightShare25)", targetModel: .redmiGPro27U_2025, targetOsMajor: 0)
    check(riBatch.ok && riBatch.importedIds.count == 2 && riBatch.droppedUnsupportedKeys == 0, "27U 2025 batch labeled share texts round-trip")

    // 7g. Model-filtered snapshot capture
    var fullState = MonitorState()
    fullState.pictureMode = 14
    fullState.backlight = 60
    fullState.dynamicDefinition = 1
    fullState.blackStretch = 2
    fullState.fpsCounter = 2
    fullState.fpsCounterLegacy = 1
    fullState.stopwatch = 1
    fullState.gameTimer = 60
    fullState.lightMode = 1
    fullState.backLightMode = 2
    fullState.backLightColor = 5
    fullState.source = 30
    fullState.soundOutput = 8

    let capStore = PresetStore()
    let allOpts = PresetOptions(picture: true, displaySync: true, gameTools: true, screenLight: true, audio: true, inputSource: true)
    let cap25 = capStore.captureNew(name: "25快照", from: fullState, options: allOpts, model: .redmiGPro27U_2025)
    check(cap25.sdr["dynamic_definition"] == nil && cap25.sdr["black_stretch"] == nil, "27U 2025 capture omits unsupported SDR keys")
    check(cap25.shared["black_stretch"] == nil && cap25.shared["fps_counter"] == nil && cap25.shared["stopwatch"] == nil && cap25.shared["game_timer"] == nil && cap25.shared["light_mode"] == nil && cap25.shared["light_brightness"] == nil && cap25.shared["light_temp"] == nil && cap25.shared["light_color"] == nil && cap25.shared["source"] == nil && cap25.shared["sound_output"] == nil, "27U 2025 capture omits unsupported shared keys")
    check(cap25.shared["fps_counter_legacy"] == 1 && cap25.shared["back_light_mode"] == 2 && cap25.shared["back_light_color"] == 5, "27U 2025 capture preserves legacy FPS and back RGB keys")

    let cap32 = capStore.captureNew(name: "32快照", from: fullState, options: allOpts, model: .redmiGPro32U_2026)
    check(cap32.sdr["dynamic_definition"] != nil && cap32.sdr["black_stretch"] == nil, "32U 2026 capture keeps dynamic_definition in SDR and omits black_stretch")
    check(cap32.shared["black_stretch"] == 2 && cap32.shared["fps_counter"] != nil && cap32.shared["stopwatch"] != nil && cap32.shared["game_timer"] != nil && cap32.shared["light_mode"] != nil && cap32.shared["source"] == 30 && cap32.shared["sound_output"] == 8, "32U 2026 capture keeps shared keys including black_stretch")
    check(cap32.shared["fps_counter_legacy"] == nil && cap32.shared["back_light_mode"] == nil && cap32.shared["back_light_color"] == nil, "32U 2026 capture omits 27U 2025 keys")

    // 7g2. black_stretch belongs to game_tools and is gated by options.gameTools
    check(PresetSchema.keyOptionGroup("black_stretch") == "game_tools", "black_stretch grouped under game_tools")
    var bsOn = cap32
    bsOn.options.gameTools = true
    check(bsOn.composePayload(isHdr: false, model: .redmiGPro32U_2026)["black_stretch"] == 2, "black_stretch included when gameTools enabled")
    var bsOff = cap32
    bsOff.options.gameTools = false
    check(bsOff.composePayload(isHdr: false, model: .redmiGPro32U_2026)["black_stretch"] == nil, "black_stretch omitted when gameTools disabled")

    // 7h. composePayload filters stale cross-model lighting & FPS keys
    let dualLegacy = PresetGroup(
        id: "dual_legacy",
        name: "旧版混合预设",
        options: PresetOptions(picture: true, gameTools: true, screenLight: true),
        sdr: ["picture_mode": 14, "backlight": 50],
        hdr: [:],
        shared: [
            "light_mode": 1, "light_brightness": 10, "light_temp": 1, "light_color": 0,
            "back_light_mode": 2, "back_light_color": 5,
            "fps_counter": 1, "fps_counter_legacy": 1,
        ]
    )
    let payload32 = dualLegacy.composePayload(isHdr: false, model: .redmiGPro32U_2026)
    check(payload32["light_mode"] == 1 && payload32["light_brightness"] != nil && payload32["light_temp"] != nil && payload32["light_color"] != nil && payload32["fps_counter"] == 1, "32U 2026 payload keeps screen light and fps_counter")
    check(payload32["back_light_mode"] == nil && payload32["back_light_color"] == nil && payload32["fps_counter_legacy"] == nil, "32U 2026 payload strips back RGB light and legacy FPS")

    let payload25 = dualLegacy.composePayload(isHdr: false, model: .redmiGPro27U_2025)
    check(payload25["back_light_mode"] == 2 && payload25["back_light_color"] == 5 && payload25["fps_counter_legacy"] == 1, "27U 2025 payload keeps back RGB light and legacy FPS")
    check(payload25["light_mode"] == nil && payload25["light_brightness"] == nil && payload25["light_temp"] == nil && payload25["light_color"] == nil && payload25["fps_counter"] == nil, "27U 2025 payload strips screen light and fps_counter")

    // 7i. Dual-slot captureNew fills opposite slot with model defaults (no 32U keys on 27U 2025)
    check(!cap25.hdr.isEmpty && cap25.hdr["picture_mode"] == 18 && cap25.hdr["backlight"] == 80 && cap25.hdr["dynamic_definition"] == nil, "27U 2025 capture fills HDR defaults without dynamic_definition")
    check(!cap32.hdr.isEmpty && cap32.hdr["picture_mode"] == 18 && cap32.hdr["backlight"] == 80 && cap32.hdr["dynamic_definition"] == 0, "32U 2026 capture fills HDR defaults including dynamic_definition")
    let cap25Share = PresetShareCodec.encode(cap25, sourceModel: .redmiGPro27U_2025, sourceOsMajor: 3)
    let cap25Imp = PresetStore().importFromShareCode(cap25Share, targetModel: .redmiGPro27U_2025, targetOsMajor: 3)
    check(cap25Imp.ok && cap25Imp.droppedUnsupportedKeys == 0, "27U 2025 dual-slot share code round-trips cleanly")

    // 7j. All-default multi-group preset compresses tightly and round-trips losslessly
    var all5 = PresetGroup(
        id: "all5",
        name: "极简",
        options: PresetOptions(picture: true, displaySync: true, gameTools: true, screenLight: true, audio: true, inputSource: false),
        sdr: PresetSchema.defaultPictureSlotValues(model: .redmiGPro32U_2026, isHdr: false),
        hdr: PresetSchema.defaultPictureSlotValues(model: .redmiGPro32U_2026, isHdr: true),
        shared: PresetSchema.defaultSharedValues(model: .redmiGPro32U_2026, options: PresetOptions(picture: true, displaySync: true, gameTools: true, screenLight: true, audio: true))
    )
    all5.shared["black_stretch"] = 3
    all5.shared["freesync"] = 1
    let all5Code = PresetShareCodec.encode(all5, sourceModel: .redmiGPro32U_2026, sourceOsMajor: 4)
    check(all5Code.count <= 40, "all-default 5-group preset compresses under 40 chars (got \(all5Code.count))")
    if let (all5Dec, _) = PresetShareCodec.decode(all5Code).result {
        check(all5Dec.shared["black_stretch"] == 3 && all5Dec.shared["freesync"] == 1 && all5Dec.shared["volume"] == 20 && all5Dec.shared["light_mode"] == 4 && all5Dec.shared["light_brightness"] == nil, "all5 defaults restored and changed keys preserved")
        check(all5Dec.sdr["backlight"] == 50 && all5Dec.hdr["backlight"] == 80 && all5Dec.sdr["dynamic_definition"] == 0, "all5 picture defaults restored")
    } else {
        check(false, "all5 share code decode failed")
    }

    // 7k. Branching sub-key pruning rules (screen light & back RGB light)
    let lightOff = PresetGroup(
        id: "lm4", name: "关灯",
        options: PresetOptions(picture: false, screenLight: true),
        shared: ["light_mode": 4, "light_brightness": 10, "light_temp": 1, "light_color": 2]
    )
    let lightOffClean = PresetSchema.sanitizeForExport(lightOff, sourceModel: .redmiGPro32U_2026)
    check(lightOffClean.shared["light_mode"] == 4 && lightOffClean.shared.count == 1, "light_mode=4 strips all 3 sub-keys")
    if let (decOff, _) = PresetShareCodec.decode(PresetShareCodec.encode(lightOff, sourceModel: .redmiGPro32U_2026)).result {
        check(decOff.shared["light_mode"] == 4 && decOff.shared["light_brightness"] == nil && decOff.shared["light_temp"] == nil && decOff.shared["light_color"] == nil, "light_mode=4 does not inject sub-keys on decode")
    } else {
        check(false, "light_mode=4 decode failed")
    }

    let lightSolid = PresetGroup(
        id: "lm2", name: "纯色",
        options: PresetOptions(picture: false, screenLight: true),
        shared: ["light_mode": 2, "light_brightness": 7, "light_temp": 1, "light_color": 3]
    )
    let lightSolidClean = PresetSchema.sanitizeForExport(lightSolid, sourceModel: .redmiGPro32U_2026)
    check(lightSolidClean.shared["light_brightness"] == 7 && lightSolidClean.shared["light_color"] == 3 && lightSolidClean.shared["light_temp"] == nil, "light_mode=2 keeps brightness+color only")
    if let (decSolid, _) = PresetShareCodec.decode(PresetShareCodec.encode(lightSolid, sourceModel: .redmiGPro32U_2026)).result {
        check(decSolid.shared["light_brightness"] == 7 && decSolid.shared["light_color"] == 3 && decSolid.shared["light_temp"] == nil, "light_mode=2 round-trip preserves active sub-keys only")
    } else {
        check(false, "light_mode=2 decode failed")
    }

    let backOff = PresetGroup(
        id: "blm0", name: "背灯关",
        options: PresetOptions(picture: false, screenLight: true),
        shared: ["back_light_mode": 0, "back_light_color": 5]
    )
    check(PresetSchema.sanitizeForExport(backOff, sourceModel: .redmiGPro27U_2025).shared["back_light_color"] == nil, "back_light_mode=0 strips back_light_color")
    let backBreathe = PresetGroup(
        id: "blm2", name: "背灯呼吸",
        options: PresetOptions(picture: false, screenLight: true),
        shared: ["back_light_mode": 2, "back_light_color": 5]
    )
    if let (decBack, _) = PresetShareCodec.decode(PresetShareCodec.encode(backBreathe, sourceModel: .redmiGPro27U_2025)).result {
        check(decBack.shared["back_light_mode"] == 2 && decBack.shared["back_light_color"] == 5, "back_light_mode=2 preserves back_light_color")
    } else {
        check(false, "back_light_mode=2 decode failed")
    }

    // 7l. Real user 日常办公 scenario (32U, OS3, ForceSdr, dual slots kept)
    let userOffice = PresetGroup(
        id: "user_office", name: "日常办公", systemHdr: "sdr",
        options: PresetOptions(picture: true, displaySync: true),
        sdr: [
            "picture_mode": 10, "light_sensor": 1, "backlight": 34, "black_level": 50,
            "contrast": 50, "saturation": 50, "hue": 50, "sharpness": 0, "color_temp": 1,
            "local_dimming": 1, "dynamic_definition": 0, "memc": 0, "response_time": 2, "gamut": 3,
        ],
        hdr: [
            "picture_mode": 18, "light_sensor": 0, "backlight": 65, "black_level": 50,
            "contrast": 50, "saturation": 50, "hue": 50, "sharpness": 1, "color_temp": 1,
            "local_dimming": 2, "hdr_tone_mapping": 0, "dynamic_definition": 0, "memc": 0, "response_time": 2, "gamut": 0,
        ],
        shared: ["freesync": 1, "mode_320": 0]
    )
    let userCode = PresetShareCodec.encode(userOffice, sourceModel: .redmiGPro32U_2026, sourceOsMajor: 3)
    check(userCode == "GPROU:EQMDAwzml6XluLjlip7lhawFAQoCAQMiDQETAwIDQQgBASEBpP8", "user 日常办公 share code matches Python vector")
    check(userCode.count <= 64, "user 日常办公 share code is compact")
    if let (uDec, _) = PresetShareCodec.decode(userCode).result {
        check(uDec.sdr == userOffice.sdr && uDec.hdr == userOffice.hdr && uDec.shared == userOffice.shared, "user 日常办公 round-trips losslessly")
    } else {
        check(false, "user 日常办公 decode failed")
    }

    // 7m. Model-aware defaultPresets alignment (32U 2026, 27U 2025, Auto)
    let def32 = PresetStore.defaultPresets(for: .redmiGPro32U_2026)
    for p in def32 {
        check(p.sdr["sharpness"] == 0 && p.hdr["sharpness"] == 0, "32U default \(p.id) sharpness == 0")
        check(p.shared["back_light_mode"] == nil && p.shared["back_light_color"] == nil && p.shared["fps_counter_legacy"] == nil, "32U default \(p.id) omits 25-model keys")
        let sc = PresetShareCodec.encode(p, sourceModel: .redmiGPro32U_2026, sourceOsMajor: 4)
        let ri = PresetStore().importFromShareCode(sc, targetModel: .redmiGPro32U_2026, targetOsMajor: 4)
        check(ri.ok && ri.droppedUnsupportedKeys == 0, "32U default \(p.id) share code round-trips cleanly")
    }
    if let f32 = def32.first(where: { $0.id == "fps" }) {
        check(f32.hdr["picture_mode"] == 16 && f32.shared["fps_counter"] == 1 && f32.shared["light_mode"] == 1 && f32.shared["light_brightness"] == nil && f32.shared["light_temp"] == nil && f32.shared["light_color"] == nil, "32U fps defaults aligned")
    } else { check(false, "32U fps missing") }
    if let c32 = def32.first(where: { $0.id == "cinema" }) {
        check(c32.sdr["picture_mode"] == 9 && c32.hdr["picture_mode"] == 17, "32U cinema picture modes fixed")
    } else { check(false, "32U cinema missing") }
    if let o32 = def32.first(where: { $0.id == "office" }), let n32 = def32.first(where: { $0.id == "night" }) {
        check(o32.shared["light_mode"] == 0 && o32.shared["light_color"] == nil && n32.shared["light_mode"] == 0 && n32.shared["light_color"] == nil, "32U office/night light_mode=0 omit light_color")
    } else { check(false, "32U office/night missing") }

    let def25 = PresetStore.defaultPresets(for: .redmiGPro27U_2025)
    for p in def25 {
        check(p.sdr["sharpness"] == 0 && p.hdr["sharpness"] == 0, "27U 2025 default \(p.id) sharpness == 0")
        check(p.sdr["dynamic_definition"] == nil && p.hdr["dynamic_definition"] == nil, "27U 2025 default \(p.id) omits dynamic_definition")
        check(p.shared["black_stretch"] == nil && p.shared["fps_counter"] == nil && p.shared["light_mode"] == nil && p.shared["light_brightness"] == nil && p.shared["light_temp"] == nil && p.shared["light_color"] == nil, "27U 2025 default \(p.id) omits 32U keys")
        let sc = PresetShareCodec.encode(p, sourceModel: .redmiGPro27U_2025, sourceOsMajor: 3)
        let ri = PresetStore().importFromShareCode(sc, targetModel: .redmiGPro27U_2025, targetOsMajor: 3)
        check(ri.ok && ri.droppedUnsupportedKeys == 0, "27U 2025 default \(p.id) share code round-trips cleanly")
    }
    if let f25 = def25.first(where: { $0.id == "fps" }), let n25 = def25.first(where: { $0.id == "night" }) {
        check(f25.shared["fps_counter_legacy"] == 1 && f25.shared["back_light_mode"] == 5 && f25.shared["back_light_color"] == nil, "27U 2025 fps legacy/back_light aligned")
        check(n25.shared["back_light_mode"] == 1 && n25.shared["back_light_color"] == 6, "27U 2025 night back_light aligned")
    } else { check(false, "27U 2025 fps/night missing") }

    let defAuto = PresetStore.defaultPresets(for: .auto)
    for p in defAuto {
        check(p.sdr["dynamic_definition"] == nil && p.hdr["dynamic_definition"] == nil && p.shared["black_stretch"] == nil && p.shared["fps_counter"] == nil && p.shared["fps_counter_legacy"] == nil && p.shared["light_mode"] == nil && p.shared["back_light_mode"] == nil, "Auto default \(p.id) omits model-specific keys")
    }

    // 7n. PresetStore CRUD helpers (overwriteSlot, clone, move, update)
    let crudStore = PresetStore()
    crudStore.loadDefaults(for: .redmiGPro32U_2026)
    var live = MonitorState()
    live.pictureMode = 10
    live.backlight = 77
    live.hostHdr = false
    check(crudStore.overwriteSlot(id: "office", from: live, model: .redmiGPro32U_2026), "overwriteSlot succeeds")
    check(crudStore.find(id: "office")?.sdr["backlight"] == 77, "overwriteSlot updates SDR backlight")
    if let cloned = crudStore.clone(id: "office") {
        check(cloned.id != "office" && cloned.name.hasPrefix("日常办公"), "clone creates distinct preset")
        check(crudStore.presets.count == 5, "clone appends after source")
        check(crudStore.move(id: cloned.id, offset: -1), "move up succeeds")
        check(crudStore.presets[0].id == cloned.id, "move up places cloned at index 0")
        var edited = cloned
        edited.name = "测试改名"
        edited.showInQuickPanel = false
        check(crudStore.update(edited), "update succeeds")
        check(crudStore.find(id: cloned.id)?.name == "测试改名" && crudStore.find(id: cloned.id)?.showInQuickPanel == false, "update persists fields")
    } else {
        check(false, "clone returned nil")
    }
} catch {
    check(false, "preset v2 test threw: \(error)")
}

// MARK: - Protocol err & failed array decoding
do {
    let partial = CompanionProtocol.Response.decode(#"{"applied":1,"failed":["sync:unavailable"],"ok":true,"cmd":"PRESET"}"#)
    check(partial != nil && partial!.ok && partial!.error == nil && partial!.failed == ["sync:unavailable"], "macOS decodes partial preset failed array")

    let fullOk = CompanionProtocol.Response.decode(#"{"applied":3,"ok":true,"cmd":"PRESET"}"#)
    check(fullOk != nil && fullOk!.ok && fullOk!.failed.isEmpty, "macOS decodes preset response without failed array")

    let errResp = CompanionProtocol.Response.decode(#"{"ok":false,"cmd":"PRESET","err":"not_applied","failed":["picture_mode:unavailable"]}"#)
    check(errResp != nil && !errResp!.ok && errResp!.error == "not_applied" && errResp!.failed == ["picture_mode:unavailable"], "macOS decodes err key and failed array")

    let legacyErr = CompanionProtocol.Response.decode(#"{"ok":false,"cmd":"AUTH","error":"unauthorized"}"#)
    check(legacyErr != nil && !legacyErr!.ok && legacyErr!.error == "unauthorized", "macOS keeps legacy error key compatibility")
}

// MARK: - Far-Field Mic DSP, Framing & Virtual Device Classification
do {
    check(MicAudioDSP.gainPercentToDb(100) == 0, "100% -> 0 dB")
    check(MicAudioDSP.gainPercentToDb(1600) == 24, "1600% -> +24 dB")
    check(MicAudioDSP.gainPercentToDb(25119) == 48, "25119% -> +48 dB")
    check(MicAudioDSP.gainPercentToDb(99999) == 48, "gainPercentToDb clamps upper bound to +48 dB")
    check(MicAudioDSP.gainDbToPercent(0) == 100, "0 dB -> 100%")
    check(MicAudioDSP.gainDbToPercent(48) == 25119, "+48 dB -> 25119%")
    check(MicAudioDSP.gainDbToPercent(99) == 25119, "gainDbToPercent clamps to 25119%")

    // Soft-limiter preserves low-level linearity and caps extreme overdrive below +/-0.985 FS
    let linear = MicAudioDSP.applyGainAndSoftLimit(1000, gain: 2.0)
    check(abs(Int(linear) - 2000) <= 2, "soft-limiter linear below knee")
    let loudPos = MicAudioDSP.applyGainAndSoftLimit(16000, gain: 252.0)
    let loudNeg = MicAudioDSP.applyGainAndSoftLimit(-16000, gain: 252.0)
    check(loudPos > 30000 && loudPos <= 32200, "soft-limiter caps positive peaks within ~0.98 FS")
    check(loudNeg < -30000 && loudNeg >= -32200, "soft-limiter caps negative peaks within ~0.98 FS")

    // 4-byte framing encode/decode
    let pauseFrame = MicAudioDSP.encodeControlFrame(type: MicAudioDSP.cmdPause)
    check(pauseFrame == [0x10, 0x00, 0x00, 0x00], "PAUSE control frame encoding")
    if let decoded = MicAudioDSP.decodeFrameHeader([0x01, 0x00, 0x0F, 0xA0]) {
        check(decoded.type == MicAudioDSP.frameTypePcm && decoded.length == 4000, "4-byte PCM header decoding")
    } else {
        check(false, "decodeFrameHeader failed")
    }

    // Virtual audio device classification
    check(MicDeviceDiscovery.isVirtualName("BlackHole 2ch"), "BlackHole 2ch detected as virtual")
    check(MicDeviceDiscovery.isVirtualName("VB-Cable"), "VB-Cable detected as virtual")
    check(!MicDeviceDiscovery.isVirtualName("MacBook Pro Speakers"), "Built-in speakers not virtual")
}

print("ALL MACOS CORE TESTS PASSED (\(passed) assertions)")
