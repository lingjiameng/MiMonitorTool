#include "../BleProtocolCore.h"
#include "../MonitorTypes.h"
#include "../PanelPlacement.h"
#include "../PresetEngine.h"
#include "../SystemBrightnessPolicy.h"
#include "../UpdateCore.h"
#include "../VolumeKeyPolicy.h"
#include "../VolumeSyncQueue.h"

#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using namespace GPro;

static int g_passed = 0;

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::cerr << "FAIL at line " << __LINE__ << ": " << #expr << "\n"; \
        return 1; \
    } \
    ++g_passed; \
} while (0)

static int TestMonitorMappings()
{
    // Color temp round-trip
    for (int ui : { 0, 1, 2, 3, 4, 5, 8 })
    {
        int mtk = XiaomiToMtkColorTemp(ui);
        CHECK(mtk >= 0);
        CHECK(MtkToXiaomiColorTemp(mtk) == ui);
    }
    CHECK(XiaomiToMtkColorTemp(99) == -1);

    // HDR tone mapping round-trip
    for (int ui : { 0, 1, 2, 3 })
    {
        int mtk = HdrToneUiToMtk(ui);
        CHECK(mtk >= 0);
        CHECK(HdrToneMtkToUi(mtk) == ui);
    }

    // Picture mode grouping & SDR/HDR routing
    MonitorState custom{};
    custom.pictureScenario = 0;
    custom.pictureMode = 17;
    CHECK(custom.IsHdrScene() && custom.EffectiveHdr());
    custom.pictureMode = 14;
    CHECK(!custom.EffectiveHdr());
    custom.pictureScenario = 17;
    CHECK(custom.EffectiveHdr());
    custom.pictureScenario = 14;
    custom.pictureMode = 17;
    CHECK(!custom.EffectiveHdr());

    CHECK(PrimaryPictureMode(14) == 14);
    CHECK(PrimaryPictureMode(18) == 14);
    CHECK(PrimaryPictureMode(73) == 14);
    CHECK(PrimaryPictureMode(34) == 14);
    CHECK(PrimaryPictureMode(10) == 10);
    CHECK(PrimaryPictureMode(16) == 10);
    CHECK(PrimaryPictureMode(64) == 10);
    CHECK(PrimaryPictureMode(25) == 10);
    CHECK(PrimaryPictureMode(9)  == 9);
    CHECK(PrimaryPictureMode(17) == 9);

    CHECK(ResolveTargetPictureMode(14, true)  == 18);
    CHECK(ResolveTargetPictureMode(10, true)  == 16);
    CHECK(ResolveTargetPictureMode(9,  true)  == 17);
    CHECK(ResolveTargetPictureMode(18, false) == 14);
    CHECK(ResolveTargetPictureMode(16, false) == 10);
    CHECK(ResolveTargetPictureMode(17, false) == 9);

    // HDMI EDID (320Hz, FreeSync) matrix
    CHECK(HdmiEdidFor(false, false) == 1);
    CHECK(HdmiEdidFor(false, true)  == 3);
    CHECK(HdmiEdidFor(true,  false) == 6);
    CHECK(HdmiEdidFor(true,  true)  == 5);

    auto f1 = ParseHdmiEdidFlags(5, 0);
    CHECK(f1.mode320 && f1.freesync);
    auto f2 = ParseHdmiEdidFlags(6, 0);
    CHECK(f2.mode320 && !f2.freesync);
    auto f3 = ParseHdmiEdidFlags(3, 0);
    CHECK(!f3.mode320 && f3.freesync);
    return 0;
}

static int TestPresetEngine()
{
    PresetStore store;
    CHECK(store.Presets().size() == 4);
    CHECK(store.FindById("office") != nullptr);
    CHECK(store.FindById("fps_game") != nullptr);

    // SDR vs HDR strict dual-slot isolation
    auto const* fps = store.FindById("fps_game");
    auto sdrPayload = ComposePresetPayload(*fps, false);
    auto hdrPayload = ComposePresetPayload(*fps, true);
    CHECK(sdrPayload.at("picture_mode") == 10);
    CHECK(sdrPayload.at("backlight") == 80);
    CHECK(sdrPayload.at("local_dimming") == 1);
    CHECK(sdrPayload.count("hdr_tone_mapping") == 0);
    CHECK(sdrPayload.at("freesync") == 1);
    CHECK(sdrPayload.at("crosshair") == 1);
    CHECK(sdrPayload.count("source") == 0); // inputSource disabled on default fps_game

    CHECK(hdrPayload.at("picture_mode") == 16);
    CHECK(hdrPayload.at("backlight") == 100);
    CHECK(hdrPayload.at("local_dimming") == 3);
    CHECK(hdrPayload.at("hdr_tone_mapping") == 1);

    // Snapshot fills active SDR slot from live state and opposite HDR slot from model defaults
    MonitorState snap{};
    snap.source = 29;
    snap.pictureMode = 14;
    snap.backlight = 35;
    snap.localDimming = 0;
    snap.volume = 22;
    PresetOptions opts{ true, false, false, false, true, true };
    auto customId = store.CreateFromSnapshot("双槽快照", snap, false, opts);
    auto const* custom = store.FindById(customId);
    CHECK(custom != nullptr);
    CHECK(custom->sdrPicture.populated && custom->hdrPicture.populated);

    auto customSdr = ComposePresetPayload(*custom, false);
    CHECK(customSdr.at("backlight") == 35);
    CHECK(customSdr.at("source") == 29);
    CHECK(customSdr.at("volume") == 22);

    auto customHdrDefault = ComposePresetPayload(*custom, true);
    CHECK(customHdrDefault.at("picture_mode") == 18);
    CHECK(customHdrDefault.at("backlight") == 80);
    CHECK(customHdrDefault.at("local_dimming") == 2);
    CHECK(customHdrDefault.at("hdr_tone_mapping") == 0);
    CHECK(customHdrDefault.at("source") == 29);

    // Cross-slot fallback (e.g. single-slot baseline): SDR-only routes ONLY picture_mode (no backlight leak)
    PresetGroup sdrOnly;
    sdrOnly.id = "sdr_only_baseline";
    sdrOnly.name = "单槽基线";
    sdrOnly.options = opts;
    sdrOnly.sdrPicture = custom->sdrPicture;
    sdrOnly.hdrPicture.populated = false;
    sdrOnly.sharedValues = custom->sharedValues;
    auto fallbackHdr = ComposePresetPayload(sdrOnly, true);
    CHECK(fallbackHdr.at("picture_mode") == 18);
    CHECK(fallbackHdr.count("backlight") == 0);
    CHECK(fallbackHdr.at("source") == 29);

    // Update HDR slot from live HDR state
    snap.pictureMode = 18;
    snap.backlight = 92;
    snap.localDimming = 3;
    CHECK(store.UpdateSlotFromSnapshot(customId, snap, true));
    auto customHdr2 = ComposePresetPayload(*store.FindById(customId), true);
    CHECK(customHdr2.at("backlight") == 92);
    CHECK(customHdr2.at("local_dimming") == 3);

    // Clone, Reorder, Delete, Cycle, Baseline
    auto clonedId = store.Clone(customId);
    CHECK(clonedId.has_value());
    CHECK(store.MoveUp(*clonedId));
    CHECK(store.MoveDown(*clonedId));
    CHECK(store.Remove(*clonedId));

    store.CaptureBaselineIfUnset(snap, true);
    CHECK(store.Baseline().has_value());
    store.SetActivePresetId("office");
    CHECK(store.NextPresetId() == "fps_game");

    // Hotkey formatting & lookup
    HotkeyBinding hk{ kModControl | kModAlt, '2' };
    CHECK(hk.FormatUtf8() == "Ctrl+Alt+2");
    CHECK(store.FindByHotkey(hk) != nullptr);
    CHECK(store.FindByHotkey(hk)->id == "fps_game");

    // JSON round-trip & file persistence
    auto tmpPath = (std::filesystem::temp_directory_path() / "gprocontrol_presets_test.json").string();
    CHECK(store.SaveToFile(tmpPath));
    PresetStore loaded;
    CHECK(loaded.LoadFromFile(tmpPath));
    CHECK(loaded.Presets().size() == store.Presets().size());
    CHECK(loaded.ActivePresetId() == "office");
    CHECK(loaded.Baseline().has_value());
    CHECK(loaded.FindById(customId)->hdrPicture.values.at("backlight") == 92);
    std::remove(tmpPath.c_str());

    // Canonical hardware order guarantees freesync/mode_320 before picture_mode before backlight
    auto order = CanonicalApplyOrder();
    auto idxOf = [&](std::string const& k) {
        return static_cast<int>(std::find(order.begin(), order.end(), k) - order.begin());
    };
    CHECK(idxOf("source") < idxOf("freesync"));
    CHECK(idxOf("freesync") < idxOf("picture_mode"));
    CHECK(idxOf("mode_320") < idxOf("picture_mode"));
    CHECK(idxOf("picture_mode") < idxOf("backlight"));
    CHECK(idxOf("volume") < idxOf("muted"));
    return 0;
}

static int TestBleProtocol()
{
    CHECK(Ble::AuthLineUtf8("GProControlBLE") == "AUTH GProControlBLE\n");
    CHECK(!Ble::AuthLineUtf8("").has_value());
    CHECK(!Ble::AuthLineUtf8("bad\ntoken").has_value());

    CHECK(Ble::CommandLine(Ble::Command::State) == "STATE\n");
    CHECK(Ble::CommandLine(Ble::Command::FullState) == "FULLSTATE\n");
    CHECK(Ble::CommandLine(Ble::Command::Source, 29) == "SOURCE 29\n");
    CHECK(!Ble::CommandLine(Ble::Command::Source, 99).has_value());
    CHECK(Ble::SetParamLine("local_dimming", 3) == "SET local_dimming 3\n");
    CHECK(!Ble::SetParamLine("bad key", 1).has_value());
    CHECK(Ble::ColorGainsLine(1024, 1000, 980) == "COLORGAINS 1024 1000 980\n");
    CHECK(!Ble::ColorGainsLine(100, 1000, 1000).has_value());
    CHECK(Ble::LightLine(0, 9, 1, 0) == "LIGHT 0 9 1 0\n");
    CHECK(Ble::KeyLine("KEYCODE_HOME") == "KEY KEYCODE_HOME\n");

    std::string payloadJson = "{\"picture_mode\":16,\"backlight\":100,\"local_dimming\":3}";
    CHECK(Ble::PresetLine(payloadJson) == "PRESET " + payloadJson + "\n");

    // Chunked line framing across multiple notifications
    Ble::LineBuffer buf;
    std::vector<std::string> lines;
    std::string fullReply =
        "{\"ok\":true,\"cmd\":\"FULLSTATE\",\"source\":29,\"backlight\":78,\"volume\":34,"
        "\"volumeMax\":100,\"muted\":false,\"pictureMode\":16,\"localDimming\":3,\"isHdr\":true,"
        "\"freesync\":1,\"mode320\":0,\"crosshair\":2,\"lightMode\":1,\"soundOutput\":8}\n";
    for (size_t i = 0; i < fullReply.size(); i += 17)
    {
        size_t chunk = std::min<size_t>(17, fullReply.size() - i);
        CHECK(buf.Append(reinterpret_cast<uint8_t const*>(fullReply.data() + i), chunk, lines));
    }
    CHECK(lines.size() == 1);
    auto decoded = Ble::Decode(lines[0]);
    CHECK(decoded.has_value());
    CHECK(decoded->ok);
    CHECK(decoded->command == Ble::Command::FullState);
    CHECK(decoded->source == 29);
    CHECK(decoded->backlight == 78);
    CHECK(decoded->volume == 34);
    CHECK(decoded->localDimming == 3);
    CHECK(decoded->isHdr == true);
    CHECK(decoded->freesync == 1);
    CHECK(decoded->crosshair == 2);
    CHECK(decoded->soundOutput == 8);

    MonitorState state{};
    Ble::ApplyResponseToState(*decoded, state);
    CHECK(state.fullStateLoaded);
    CHECK(state.source == 29);
    CHECK(state.backlight == 78);
    CHECK(state.EffectiveHdr());
    CHECK(state.soundOutput == 8);
    CHECK(std::wstring(Ble::StatusText(Ble::Status::Ready, true)) == L"局域网已连接");
    CHECK(std::wstring(Ble::StatusText(Ble::Status::Ready, false)) == L"蓝牙已连接");

    PresetStore hdrStore;
    auto* cinema = hdrStore.FindById("cinema");
    CHECK(cinema != nullptr);
    CHECK(cinema->systemHdr == SystemHdrAction::ForceHdr);
    cinema->systemHdr = SystemHdrAction::ForceSdr;
    std::string serialized = hdrStore.SaveToJson();
    PresetStore reloaded;
    CHECK(reloaded.LoadFromJson(serialized));
    auto* cinema2 = reloaded.FindById("cinema");
    CHECK(cinema2 != nullptr);
    CHECK(cinema2->systemHdr == SystemHdrAction::ForceSdr);

    auto picOnly = ComposePictureSlotPayload(*cinema2, true);
    CHECK(picOnly.count("picture_mode") == 1);
    CHECK(picOnly.count("mode_320") == 0);
    CHECK(picOnly.count("freesync") == 0);
    CHECK(picOnly.count("source") == 0);
    return 0;
}

static int TestVolumeAndPlacement()
{
    VolumeKeyPolicy policy;
    auto d1 = policy.Decide(VolumeKey::Up, true, false, true);
    CHECK(d1.consume && d1.action && d1.action->key == VolumeKey::Up && !d1.action->repeat);
    auto d2 = policy.Decide(VolumeKey::Up, false, false, true);
    CHECK(d2.consume && !d2.action);
    // Alt modifier bypasses capture to control Windows system volume in Direct mode
    auto d3 = policy.Decide(VolumeKey::Up, true, true, true);
    CHECK(!d3.consume && !d3.action);
    policy.Decide(VolumeKey::Up, false, true, true);

    // AltForMonitor mode: plain press passes through to system; Alt+Volume captures for monitor
    auto r1 = policy.Decide(VolumeKey::Down, true, false, false, true, VolumeKeyMode::AltForMonitor);
    CHECK(!r1.consume && !r1.action);
    policy.Decide(VolumeKey::Down, false, false, false, true, VolumeKeyMode::AltForMonitor);

    auto r2 = policy.Decide(VolumeKey::Down, true, true, false, true, VolumeKeyMode::AltForMonitor);
    CHECK(r2.consume && r2.action && r2.action->key == VolumeKey::Down && !r2.action->repeat);
    auto r3 = policy.Decide(VolumeKey::Down, false, false, false, true, VolumeKeyMode::AltForMonitor);
    CHECK(r3.consume && !r3.action); // Paired key-up consumed even if Alt released first

    // Other modifiers (e.g. Ctrl+Alt+Volume) are not captured
    auto r4 = policy.Decide(VolumeKey::Up, true, true, true, true, VolumeKeyMode::AltForMonitor);
    CHECK(!r4.consume && !r4.action);
    policy.Decide(VolumeKey::Up, false, true, true, true, VolumeKeyMode::AltForMonitor);

    VolumeStepAccelerator acc;
    CHECK(acc.Next(1, false, 1.0) == 1);
    CHECK(acc.Next(1, false, 1.1) == 2);
    CHECK(acc.Next(1, false, 1.2) == 5);

    auto anchor = PanelPlacement::FromMonitor({ 0, 0, 3840, 2160 }, { 0, 0, 3840, 2112 });
    auto pos = PanelPlacement::Place(anchor, 384, 520, 12);
    CHECK(pos.x == 3840 - 384 - 12);
    CHECK(pos.y == 2112 - 520 - 12);
    return 0;
}

static int TestMonitorModelDetection()
{
    CHECK(DetectMonitorModel("", "MiTV-MFFU1", "beekeeper", "", "XMI300A", "") == MonitorModel::RedmiGPro32U_2026);
    CHECK(DetectMonitorModel("27u_2025", "MiTV-MFFU1", "beekeeper", "", "XMI300A", "") == MonitorModel::RedmiGPro32U_2026);
    CHECK(DetectMonitorModel("", "MiTV-MFFU1", "beekeeper", "", "XMI27B3", "Redmi G Pro 27U") == MonitorModel::RedmiGPro27U_2025);
    CHECK(DetectMonitorModel("", "MiTV-MFFU1", "beekeeper", "", "XMI3009", "Redmi G Pro 27U") == MonitorModel::RedmiGPro27U_2026);
    CHECK(DetectMonitorModel("", "MiTV-MFFU1", "beekeeper", "", "", "") == MonitorModel::Auto);
    CHECK(DetectMonitorModel("", "", "", "REDMI显示器G Pro 32U", "", "") == MonitorModel::RedmiGPro32U_2026);
    CHECK(DetectMonitorModel("27u_2025", "", "", "", "", "") == MonitorModel::RedmiGPro27U_2025);
    CHECK(DetectMonitorModel("", "", "", "", "", "") == MonitorModel::Auto);

    auto cap25 = CapabilitiesFor(MonitorModel::RedmiGPro27U_2025);
    CHECK(!cap25.hasUsbC && !cap25.hasEarc && !cap25.hasGameTimer && !cap25.hasStopwatch && !cap25.hasDynamicDefinition && !cap25.hasBlackStretch);
    CHECK(cap25.fpsBinaryOnly && cap25.hasBackRgbLight);
    auto cap26 = CapabilitiesFor(MonitorModel::RedmiGPro27U_2026);
    CHECK(cap26.hasUsbC && cap26.hasEarc && cap26.hasGameTimer && cap26.hasStopwatch && cap26.hasDynamicDefinition && cap26.hasBlackStretch);
    CHECK(!cap26.fpsBinaryOnly && !cap26.hasBackRgbLight);
    auto cap32 = CapabilitiesFor(MonitorModel::RedmiGPro32U_2026);
    CHECK(cap32.hasUsbC && cap32.hasEarc && cap32.hasGameTimer && cap32.hasStopwatch && cap32.hasDynamicDefinition && cap32.hasBlackStretch);
    CHECK(!cap32.fpsBinaryOnly && !cap32.hasBackRgbLight);

    CHECK(ParseMonitorModel(MonitorModelKey(MonitorModel::RedmiGPro27U_2025)) == MonitorModel::RedmiGPro27U_2025);
    CHECK(ParseMonitorModel(MonitorModelKey(MonitorModel::RedmiGPro27U_2026)) == MonitorModel::RedmiGPro27U_2026);
    CHECK(ParseMonitorModel(MonitorModelKey(MonitorModel::RedmiGPro32U_2026)) == MonitorModel::RedmiGPro32U_2026);

    CHECK(ParseOsMajorVersion("OS4.0.12.0") == 4);
    CHECK(ParseOsMajorVersion("os3.0.1") == 3);
    CHECK(ParseOsMajorVersion("OS12.1.0") == 12);
    CHECK(ParseOsMajorVersion("14") == 0);
    CHECK(ParseOsMajorVersion("") == 0);

    auto atmosLine = Ble::BackLightLine(1, 11);
    CHECK(atmosLine && *atmosLine == "ATMOS 1 11\n");
    CHECK(!Ble::BackLightLine(6, 0).has_value());
    CHECK(!Ble::BackLightLine(1, 12).has_value());

    auto atmosAck = Ble::Decode("{\"ok\":true,\"cmd\":\"ATMOS\"}");
    CHECK(atmosAck.has_value() && atmosAck->ok && atmosAck->command == Ble::Command::Atmos);

    auto decoded = Ble::Decode(
        "{\"ok\":true,\"cmd\":\"FULLSTATE\",\"productModel\":\"MiTV-MFFU1\",\"deviceCode\":\"beekeeper\","
        "\"marketName\":\"REDMI G Pro 27U\",\"modelId\":\"27u_2025\",\"osMajor\":4,"
        "\"fpsCounterLegacy\":1,\"backLightMode\":5,\"backLightColor\":11,\"blackStretch\":2}");
    CHECK(decoded.has_value());
    CHECK(decoded->productModel && *decoded->productModel == "MiTV-MFFU1");
    CHECK(decoded->deviceCode && *decoded->deviceCode == "beekeeper");
    CHECK(decoded->modelId && *decoded->modelId == "27u_2025");
    CHECK(decoded->osMajor && *decoded->osMajor == 4);
    CHECK(decoded->fpsCounterLegacy && *decoded->fpsCounterLegacy == 1);
    CHECK(decoded->backLightMode && *decoded->backLightMode == 5);
    CHECK(decoded->backLightColor && *decoded->backLightColor == 11);
    CHECK(decoded->blackStretch && *decoded->blackStretch == 2);
    MonitorState st{};
    Ble::ApplyResponseToState(*decoded, st);
    CHECK(st.osMajor == 4 && st.fpsCounterLegacy == 1 && st.backLightMode == 5 && st.backLightColor == 11 && st.blackStretch == 2);
    return 0;
}

static int TestUpdateCore()
{
    using namespace GProUpdate;

    auto v1 = ParseSemVer("v1.2.1");
    CHECK(v1.valid && v1.major == 1 && v1.minor == 2 && v1.patch == 1 && v1.prerelease.empty());

    auto vb1 = ParseSemVer("1.2.2-beta.1");
    CHECK(vb1.valid && vb1.major == 1 && vb1.minor == 2 && vb1.patch == 2 && vb1.prerelease == "beta.1");

    // Stable release > beta of same version; beta > previous stable
    CHECK(IsNewerVersion("1.2.1", "1.2.2"));
    CHECK(IsNewerVersion("1.2.2-beta.1", "1.2.2"));
    CHECK(!IsNewerVersion("1.2.2-beta.1", "1.2.1"));
    CHECK(!IsNewerVersion("1.2.2", "1.2.2"));
    CHECK(!IsNewerVersion("1.2.2", "1.2.2-beta.1"));
    CHECK(IsNewerVersion("1.2.2-beta.2", "1.2.2-beta.10"));
    CHECK(IsNewerVersion("1.2.2-beta.1", "1.2.2-rc.1"));
    CHECK(!IsNewerVersion("invalid", "1.2.2"));
    CHECK(!IsNewerVersion("1.2.1", "v1.2.1+build.1"));

    // Top-level JSON parsing must ignore nested author/assets "name" and "html_url"
    const char* sampleJson = R"json({
        "url": "https://api.github.com/repos/lingjiameng/MiMonitorTool/releases/1",
        "author": {
            "login": "lingjiameng",
            "html_url": "https://github.com/lingjiameng"
        },
        "tag_name": "v1.2.2",
        "name": "GProControl v1.2.2",
        "draft": false,
        "prerelease": false,
        "assets": [
            { "name": "GProControl.exe", "html_url": "https://example.com/asset" }
        ],
        "html_url": "https://github.com/lingjiameng/MiMonitorTool/releases/tag/v1.2.2"
    })json";

    auto rel = ParseGitHubReleaseJson(sampleJson);
    CHECK(rel.valid);
    CHECK(rel.tagName == "v1.2.2");
    CHECK(rel.version == "1.2.2");
    CHECK(rel.name == "GProControl v1.2.2");
    CHECK(rel.htmlUrl == "https://github.com/lingjiameng/MiMonitorTool/releases/tag/v1.2.2");
    CHECK(!rel.draft && !rel.prerelease);
    return 0;
}

static int TestPresetUpgradeAndShare()
{
    auto tmpDir = std::filesystem::temp_directory_path() / "gpro_v2_migration_test";
    std::error_code ec;
    std::filesystem::remove_all(tmpDir, ec);
    std::filesystem::create_directories(tmpDir, ec);

    // 1. v1-Windows file upgrade + one-time backup + lossless reload
    const std::string v1WinJson =
        R"json({"version":1,"activePresetId":"cinema","baseline":{"id":"__baseline__","name":"无预设 (切换前快照)","icon":"E7F4","showInQuickPanel":false,"systemHdr":0,"options":{"picture":true,"displaySync":true,"gameTools":true,"screenLight":true,"audio":true,"inputSource":false},"hotkey":{"modifiers":0,"vk":0},"sdrPopulated":true,"sdrPicture":{"picture_mode":14,"backlight":50},"hdrPopulated":false,"hdrPicture":{},"shared":{"volume":30}},"presets":[{"id":"cinema","name":"影院定制","icon":"E714","showInQuickPanel":true,"systemHdr":2,"options":{"picture":true,"displaySync":true,"gameTools":false,"screenLight":true,"audio":false,"inputSource":false},"hotkey":{"modifiers":3,"vk":51},"sdrPopulated":true,"sdrPicture":{"picture_mode":9,"backlight":60},"hdrPopulated":true,"hdrPicture":{"picture_mode":17,"backlight":100,"local_dimming":3,"hdr_tone_mapping":0},"shared":{"freesync":0,"light_mode":1,"volume":80}}]})json";

    auto v1Path = tmpDir / "presets.json";
    auto bakPath = tmpDir / "presets.v1.bak.json";
    {
        std::ofstream out(v1Path, std::ios::binary | std::ios::trunc);
        out.write(v1WinJson.data(), static_cast<std::streamsize>(v1WinJson.size()));
    }

    PresetStore migrated;
    CHECK(migrated.LoadFromFile(v1Path.string()));
    CHECK(migrated.LoadedVersion() == 2);
    CHECK(migrated.ActivePresetId() == "cinema");
    CHECK(migrated.Baseline().has_value());
    CHECK(migrated.Baseline()->sdrPicture.values.at("backlight") == 50);
    auto const* cinema = migrated.FindById("cinema");
    CHECK(cinema != nullptr);
    CHECK(cinema->systemHdr == SystemHdrAction::ForceHdr);
    CHECK(cinema->hotkey.modifiers == 3 && cinema->hotkey.vkCode == 51);
    CHECK(cinema->options.displaySync && !cinema->options.gameTools && cinema->options.screenLight && !cinema->options.audio);
    CHECK(cinema->hdrPicture.values.at("local_dimming") == 3);

    CHECK(std::filesystem::exists(bakPath));
    {
        std::ifstream bakIn(bakPath, std::ios::binary);
        std::ostringstream ss;
        ss << bakIn.rdbuf();
        CHECK(ss.str() == v1WinJson);
    }
    {
        std::ifstream upIn(v1Path, std::ios::binary);
        std::ostringstream ss;
        ss << upIn.rdbuf();
        std::string upgraded = ss.str();
        CHECK(upgraded.find("\"version\":2") != std::string::npos);
        CHECK(upgraded.find("\"systemHdr\":\"hdr\"") != std::string::npos);
        CHECK(upgraded.find("\"sdrPicture\"") == std::string::npos);
        PresetStore reloaded;
        CHECK(reloaded.LoadFromJson(upgraded));
        CHECK(reloaded.LoadedVersion() == 2);
        CHECK(reloaded.FindById("cinema")->systemHdr == SystemHdrAction::ForceHdr);
        CHECK(reloaded.FindById("cinema")->hotkey.vkCode == 51);
        CHECK(reloaded.Baseline().has_value());
    }
    std::filesystem::remove_all(tmpDir, ec);

    // 2. v1-macOS JSON (no "options", string systemHdr, "sdr"/"hdr" keys)
    const std::string v1MacJson = R"json({
        "version": 1,
        "activePresetId": "night",
        "presets": [{
            "id": "night",
            "name": "Mac夜间",
            "systemHdr": "hdr",
            "sdr": { "picture_mode": 14, "backlight": 22 },
            "hdr": { "picture_mode": 18, "backlight": 35 },
            "shared": { "crosshair": 0, "light_mode": 0, "light_brightness": 4 }
        }]
    })json";
    PresetStore macLoaded;
    CHECK(macLoaded.LoadFromJson(v1MacJson));
    auto const* macNight = macLoaded.FindById("night");
    CHECK(macNight != nullptr);
    CHECK(macNight->systemHdr == SystemHdrAction::ForceHdr);
    CHECK(macNight->options.picture);
    CHECK(macNight->options.gameTools);
    CHECK(macNight->options.screenLight);
    CHECK(!macNight->options.audio);
    CHECK(!macNight->options.inputSource);
    CHECK(!macNight->options.displaySync);
    auto macPayload = ComposePresetPayload(*macNight, false);
    CHECK(macPayload.at("backlight") == 22 && macPayload.at("light_brightness") == 4 && macPayload.at("crosshair") == 0);

    // 3. Export trimming & privacy + Golden GPROU share code vector
    PresetGroup golden;
    golden.id = "secret_id";
    golden.name = "夜间护眼";
    golden.systemHdr = SystemHdrAction::ForceSdr;
    golden.hotkey = { kModControl | kModAlt, '4' };
    golden.options = { true, false, false, true, false, false };
    golden.sdrPicture.populated = true;
    golden.sdrPicture.values = {
        { "picture_mode", 14 }, { "backlight", 22 }, { "color_temp", 3 },
        { "red_gain", 1020 }, { "green_gain", 1000 }, { "blue_gain", 950 },
        { "local_dimming", 1 }, { "gamut", 3 },
        { "hdr_tone_mapping", 1 } // MUST be stripped from SDR slot
    };
    golden.hdrPicture.populated = true;
    golden.hdrPicture.values = {
        { "picture_mode", 18 }, { "backlight", 40 },
        { "local_dimming", 2 }, { "hdr_tone_mapping", 0 }
    };
    golden.sharedValues = {
        { "light_mode", 0 }, { "light_brightness", 4 }, { "light_temp", 2 },
        { "volume", 55 } // audio option is false -> MUST be stripped
    };

    PresetStore expStore;
    expStore.Presets().clear();
    expStore.AddOrUpdate(golden);
    std::string expJson = expStore.ExportPresetsToJson({}, MonitorModel::RedmiGPro32U_2026, 4);
    CHECK(expJson.find("\"format\":\"gpro-presets\"") != std::string::npos);
    CHECK(expJson.find("\"sourceModel\":\"32u_2026\"") != std::string::npos);
    CHECK(expJson.find("\"sourceOs\":\"OS4\"") != std::string::npos);
    CHECK(expJson.find("secret_id") == std::string::npos);
    CHECK(expJson.find("hotkey") == std::string::npos);
    CHECK(expJson.find("volume") == std::string::npos);
    CHECK(expJson.find("\"hdr_tone_mapping\":1") == std::string::npos);

    std::string expJsonNoOs = expStore.ExportPresetsToJson({}, MonitorModel::RedmiGPro32U_2026);
    CHECK(expJsonNoOs.find("\"sourceOs\"") == std::string::npos);

    // Strip RGB gains when color_temp != 3
    PresetGroup nonCustomCt = golden;
    nonCustomCt.sdrPicture.values["color_temp"] = 1;
    auto cleanedCt = SanitizePresetForExport(nonCustomCt);
    CHECK(cleanedCt.sdrPicture.values.count("red_gain") == 0);
    CHECK(cleanedCt.sdrPicture.values.count("green_gain") == 0);
    CHECK(cleanedCt.sdrPicture.values.count("blue_gain") == 0);

    // Exact cross-platform golden share code vector (4-byte header: v1, 32u_2026, OS4, ForceSdr, default-diff)
    const std::string expectedGolden = "GPROU:EQMECQzlpJzpl7TmiqTnnLwHAxYJAwr8BwvoBwy2Bw0BEwMBAygDKwAsBC0Cjwk";
    std::string code = PresetStore::EncodeShareCode(golden, MonitorModel::RedmiGPro32U_2026, 4);
    CHECK(code == expectedGolden);
    CHECK(code.size() <= 80);

    // Prose extraction & line-wrapped extraction
    std::string err;
    auto proseDecoded = PresetStore::DecodeShareCode("我的32U调色作业：" + code + " 亲测很护眼！", &err);
    CHECK(proseDecoded.has_value());
    CHECK(proseDecoded->second.sourceModel == MonitorModel::RedmiGPro32U_2026);
    CHECK(proseDecoded->second.sourceOsMajor == 4);
    CHECK(!proseDecoded->second.unknownSourceModel);
    CHECK(proseDecoded->first.name == "夜间护眼");
    CHECK(proseDecoded->first.systemHdr == SystemHdrAction::ForceSdr);
    CHECK(proseDecoded->first.sdrPicture.values.at("red_gain") == 1020);
    CHECK(proseDecoded->first.sdrPicture.values.at("contrast") == 50);
    CHECK(proseDecoded->first.sdrPicture.values.count("hdr_tone_mapping") == 0);
    CHECK(proseDecoded->first.hdrPicture.values.at("backlight") == 40);
    CHECK(proseDecoded->first.hdrPicture.values.at("local_dimming") == 2);
    CHECK(proseDecoded->first.hdrPicture.values.count("red_gain") == 0);
    CHECK(proseDecoded->first.sharedValues.count("volume") == 0);
    CHECK(proseDecoded->first.sharedValues.at("light_mode") == 0);
    CHECK(proseDecoded->first.sharedValues.at("light_brightness") == 4);
    CHECK(proseDecoded->first.sharedValues.at("light_temp") == 2);
    CHECK(proseDecoded->first.sharedValues.count("light_color") == 0);

    std::string wrapped = code.substr(0, 28) + "\r\n  " + code.substr(28);
    auto wrappedDecoded = PresetStore::DecodeShareCode("看这里：\n" + wrapped + "\n结束", &err);
    CHECK(wrappedDecoded.has_value() && wrappedDecoded->first.name == "夜间护眼");

    // Corruption, truncation, missing prefix, future key, future TLV, unknown model, and future version
    std::string mutatedCrc = code;
    mutatedCrc[mutatedCrc.size() - 2] = (mutatedCrc[mutatedCrc.size() - 2] == 'k') ? 'l' : 'k';
    CHECK(!PresetStore::DecodeShareCode(mutatedCrc, &err).has_value());
    std::string mutatedPayload = code;
    mutatedPayload[12] = (mutatedPayload[12] == 'z') ? 'y' : 'z';
    CHECK(!PresetStore::DecodeShareCode(mutatedPayload, &err).has_value());
    CHECK(!PresetStore::DecodeShareCode(code.substr(0, code.size() - 1), &err).has_value());
    CHECK(!PresetStore::DecodeShareCode("没有分享码的普通文本", &err).has_value());
    CHECK(err == "未找到 GPROU: 分享码");

    auto futureKey = PresetStore::DecodeShareCode("GPROU:EAMECQzlpJzpl7TmiqTnnLwDAQ4DFsgqAAErAMyH", &err);
    CHECK(futureKey.has_value());
    CHECK(futureKey->second.sourceModel == MonitorModel::RedmiGPro32U_2026);
    CHECK(futureKey->second.sourceOsMajor == 4);
    CHECK(futureKey->first.sdrPicture.values.at("backlight") == 22);
    CHECK(futureKey->first.sharedValues.size() == 1 && futureKey->first.sharedValues.at("light_mode") == 0);

    auto futureTlv = PresetStore::DecodeShareCode("GPROU:GQMECQzlpJzpl7TmiqTnnLwCAQ4DFgABKwABBG5vdGUCAgECIXs", &err);
    CHECK(futureTlv.has_value());
    CHECK(futureTlv->second.sourceModel == MonitorModel::RedmiGPro32U_2026);
    CHECK(futureTlv->second.sourceOsMajor == 4);
    CHECK(!futureTlv->second.unknownSourceModel);
    CHECK(futureTlv->first.systemHdr == SystemHdrAction::ForceSdr);
    CHECK(futureTlv->first.sdrPicture.values.at("backlight") == 22);
    CHECK(futureTlv->first.sharedValues.at("light_mode") == 0);

    const std::string unknownModelCode = "GPROU:EGMFCQzmnKrmnaXmnLrlnosCAQ4DFgABKwAgXw";
    auto unknownDecoded = PresetStore::DecodeShareCode(unknownModelCode, &err);
    CHECK(unknownDecoded.has_value());
    CHECK(unknownDecoded->second.sourceModel == MonitorModel::Auto);
    CHECK(unknownDecoded->second.unknownSourceModel);
    CHECK(unknownDecoded->second.sourceOsMajor == 5);
    CHECK(unknownDecoded->first.sdrPicture.values.at("backlight") == 22);
    CHECK(unknownDecoded->first.sharedValues.at("light_mode") == 0);

    PresetStore futureModelStore;
    auto unkImp = futureModelStore.ImportFromShareCode(unknownModelCode, MonitorModel::RedmiGPro32U_2026, 4);
    CHECK(unkImp.ok && unkImp.unknownSourceModel && unkImp.sourceModel == MonitorModel::Auto);
    CHECK(unkImp.sourceOsMajor == 5 && unkImp.modelMismatch && unkImp.osMismatch);
    CHECK(futureModelStore.FindById(unkImp.importedIds.front())->sdrPicture.values.at("backlight") == 22);
    CHECK(futureModelStore.FindById(unkImp.importedIds.front())->sharedValues.at("light_mode") == 0);

    CHECK(!PresetStore::DecodeShareCode("GPROU:IAMEAQAAAAA-JA", &err).has_value());
    CHECK(err == "分享码版本较新，请升级 GProControl 后导入");

    // 4. Capability filtering, value clamping, OS/model mismatch, and append-merge import
    const std::string src32uJson = R"json({
        "format": "gpro-presets",
        "version": 2,
        "sourceModel": "32u_2026",
        "sourceOs": "OS4",
        "presets": [{
            "name": "日常办公",
            "systemHdr": "unchanged",
            "options": { "picture": true, "displaySync": true, "gameTools": true, "screenLight": true, "audio": true, "inputSource": true },
            "sdr": { "picture_mode": 14, "backlight": 200, "color_temp": 99, "dynamic_definition": 1 },
            "hdr": {},
            "shared": { "black_stretch": 3, "light_mode": 1, "source": 30, "sound_output": 8, "game_timer": 60 }
        }]
    })json";

    PresetStore target25;
    size_t origCount = target25.Presets().size();
    auto imp = target25.ImportFromJson(src32uJson, MonitorModel::RedmiGPro27U_2025, 3);
    CHECK(imp.ok);
    CHECK(imp.modelMismatch);
    CHECK(!imp.unknownSourceModel);
    CHECK(imp.sourceModel == MonitorModel::RedmiGPro32U_2026);
    CHECK(imp.sourceOsMajor == 4 && imp.osMismatch);
    CHECK(imp.droppedUnsupportedKeys >= 5);
    CHECK(target25.Presets().size() == origCount + 1);
    CHECK(imp.importedNames.front() == "日常办公 (2)"); // Deduplicated name!
    auto const* added = target25.FindById(imp.importedIds.front());
    CHECK(added != nullptr);
    CHECK(added->sdrPicture.values.at("backlight") == 100); // Clamped 200 -> 100
    CHECK(added->sdrPicture.values.count("color_temp") == 0); // Invalid 99 dropped
    CHECK(added->sdrPicture.values.count("black_stretch") == 0);
    CHECK(added->sdrPicture.values.count("dynamic_definition") == 0);
    CHECK(added->sharedValues.count("black_stretch") == 0);
    CHECK(added->sharedValues.count("light_mode") == 0);
    CHECK(added->sharedValues.count("source") == 0);
    CHECK(added->sharedValues.count("sound_output") == 0);
    CHECK(added->sharedValues.count("game_timer") == 0);

    const std::string unkModelJson = R"json({
        "format": "gpro-presets",
        "version": 2,
        "sourceModel": "40u_2027",
        "sourceOs": 5,
        "presets": [{
            "name": "未来预设",
            "systemHdr": "unchanged",
            "options": { "picture": true },
            "sdr": { "picture_mode": 14, "backlight": 50 },
            "hdr": {},
            "shared": {}
        }]
    })json";
    auto unkJsonImp = target25.ImportFromJson(unkModelJson, MonitorModel::RedmiGPro27U_2025, 3);
    CHECK(unkJsonImp.ok && unkJsonImp.unknownSourceModel && unkJsonImp.modelMismatch);
    CHECK(unkJsonImp.sourceOsMajor == 5 && unkJsonImp.osMismatch);

    // 5. Batch multi-code GPROU share-code decoding & import
    PresetGroup secondShare;
    secondShare.name = "日常办公";
    secondShare.systemHdr = SystemHdrAction::Unchanged;
    secondShare.options = { true, false, true, false, false, false };
    secondShare.sdrPicture.populated = true;
    secondShare.sdrPicture.values = { { "picture_mode", 14 }, { "backlight", 45 } };
    secondShare.sharedValues = { { "black_stretch", 2 }, { "game_timer", 60 } };
    std::string code2 = PresetStore::EncodeShareCode(secondShare, MonitorModel::RedmiGPro32U_2026, 4);

    // 5a. Two distinct presets in one prose block
    PresetStore batchStore1;
    auto b1 = batchStore1.ImportFromShareCode("办公：" + code2 + "\n观影：" + code, MonitorModel::RedmiGPro32U_2026, 4);
    CHECK(b1.ok && b1.importedIds.size() == 2 && !b1.osMismatch && b1.sourceOsMajor == 4);
    CHECK(b1.importedNames[0] == "日常办公 (2)" && b1.importedNames[1] == "夜间护眼 (2)");
    CHECK(batchStore1.FindById(b1.importedIds[0])->sdrPicture.values.at("backlight") == 45);
    CHECK(batchStore1.FindById(b1.importedIds[0])->sdrPicture.values.count("black_stretch") == 0);
    CHECK(batchStore1.FindById(b1.importedIds[0])->sharedValues.at("black_stretch") == 2);
    CHECK(batchStore1.FindById(b1.importedIds[1])->sdrPicture.values.at("red_gain") == 1020);

    // 5b. Two line-wrapped codes stacked directly on consecutive lines
    std::string wrapped1 = code.substr(0, 26) + "\n" + code.substr(26);
    std::string wrapped2 = code2.substr(0, 20) + "\r\n  " + code2.substr(20);
    auto wrappedAll = PresetStore::DecodeShareCodes(wrapped1 + "\n" + wrapped2, &err);
    CHECK(wrappedAll.size() == 2);
    CHECK(wrappedAll[0].first.name == "夜间护眼" && wrappedAll[1].first.name == "日常办公");

    // 5c. Mixed truncated/corrupted + valid code (truncated must not swallow valid)
    PresetStore batchStore2;
    std::string corruptPrefix = code.substr(0, code.size() - 5) + "\n" + code2;
    auto b2 = batchStore2.ImportFromShareCode(corruptPrefix, MonitorModel::RedmiGPro32U_2026);
    CHECK(b2.ok && b2.importedIds.size() == 1 && b2.importedNames[0] == "日常办公 (2)");

    // 5d. Batch cross-model & OS mismatch, dropped unsupported keys, and duplicate name handling
    PresetStore batch25;
    auto b3 = batch25.ImportFromShareCode(code2 + " " + code, MonitorModel::RedmiGPro27U_2025, 3);
    CHECK(b3.ok && b3.importedIds.size() == 2);
    CHECK(b3.modelMismatch && b3.sourceModel == MonitorModel::RedmiGPro32U_2026);
    CHECK(b3.osMismatch && b3.sourceOsMajor == 4);
    CHECK(b3.droppedUnsupportedKeys >= 5); // black_stretch + game_timer + light_mode/brightness/temp
    CHECK(b3.importedNames[0] == "日常办公 (2)" && b3.importedNames[1] == "夜间护眼 (2)");

    // 6. Same-machine 27U (2025) export/share-text round-trip (no unsupported keys leaked)
    PresetStore store25;
    std::string fpsShare25 = store25.ExportShareText("fps_game", MonitorModel::RedmiGPro27U_2025, 0);
    std::string nightShare25 = store25.ExportShareText("night", MonitorModel::RedmiGPro27U_2025, 0);
    CHECK(fpsShare25.rfind("【Redmi G Pro 27U (2025) · FPS 竞技】 GPROU:", 0) == 0);
    std::string autoLabel = PresetStore::FormatShareText("FPS 竞技", code2, MonitorModel::Auto);
    CHECK(autoLabel.rfind("【FPS 竞技】 GPROU:", 0) == 0);

    auto decodedFps25 = PresetStore::DecodeShareCode(fpsShare25, &err);
    CHECK(decodedFps25.has_value());
    CHECK(decodedFps25->first.sharedValues.count("fps_counter") == 0);
    CHECK(decodedFps25->first.sharedValues.count("light_mode") == 0);
    CHECK(decodedFps25->first.sharedValues.count("light_brightness") == 0);
    CHECK(decodedFps25->first.sharedValues.count("light_temp") == 0);
    CHECK(decodedFps25->first.sharedValues.count("light_color") == 0);

    std::string fpsJson25 = store25.ExportPresetsToJson({ "fps_game" }, MonitorModel::RedmiGPro27U_2025, 0);
    CHECK(fpsJson25.find("\"fps_counter\"") == std::string::npos);
    CHECK(fpsJson25.find("\"light_mode\"") == std::string::npos);
    CHECK(fpsJson25.find("\"light_brightness\"") == std::string::npos);
    CHECK(fpsJson25.find("\"light_temp\"") == std::string::npos);
    CHECK(fpsJson25.find("\"light_color\"") == std::string::npos);

    PresetStore reimport25;
    auto riShare = reimport25.ImportFromShareCode(fpsShare25, MonitorModel::RedmiGPro27U_2025, 0);
    CHECK(riShare.ok && riShare.droppedUnsupportedKeys == 0 && !riShare.modelMismatch);
    auto riJson = reimport25.ImportFromJson(fpsJson25, MonitorModel::RedmiGPro27U_2025, 0);
    CHECK(riJson.ok && riJson.droppedUnsupportedKeys == 0 && !riJson.modelMismatch);
    auto riBatch = reimport25.ImportFromShareCode(fpsShare25 + "\n" + nightShare25, MonitorModel::RedmiGPro27U_2025, 0);
    CHECK(riBatch.ok && riBatch.importedIds.size() == 2 && riBatch.droppedUnsupportedKeys == 0);

    // 7. Model-filtered snapshot capture
    MonitorState fullState{};
    fullState.pictureMode = 14;
    fullState.backlight = 60;
    fullState.dynamicDefinition = 1;
    fullState.blackStretch = 2;
    fullState.fpsCounter = 2;
    fullState.fpsCounterLegacy = 1;
    fullState.stopwatch = 1;
    fullState.gameTimer = 60;
    fullState.lightMode = 1;
    fullState.backLightMode = 2;
    fullState.backLightColor = 5;
    fullState.source = 30;
    fullState.soundOutput = 8;

    PresetStore capStore;
    PresetOptions allOpts{ true, true, true, true, true, true };
    auto cap25Id = capStore.CreateFromSnapshot("25快照", fullState, false, allOpts, MonitorModel::RedmiGPro27U_2025);
    auto const* cap25 = capStore.FindById(cap25Id);
    CHECK(cap25 != nullptr);
    CHECK(cap25->sdrPicture.values.count("dynamic_definition") == 0);
    CHECK(cap25->sdrPicture.values.count("black_stretch") == 0);
    CHECK(cap25->sharedValues.count("black_stretch") == 0);
    CHECK(cap25->sharedValues.count("fps_counter") == 0);
    CHECK(cap25->sharedValues.count("stopwatch") == 0);
    CHECK(cap25->sharedValues.count("game_timer") == 0);
    CHECK(cap25->sharedValues.count("light_mode") == 0);
    CHECK(cap25->sharedValues.count("light_brightness") == 0);
    CHECK(cap25->sharedValues.count("light_temp") == 0);
    CHECK(cap25->sharedValues.count("light_color") == 0);
    CHECK(cap25->sharedValues.count("source") == 0);
    CHECK(cap25->sharedValues.count("sound_output") == 0);
    CHECK(cap25->sharedValues.at("fps_counter_legacy") == 1);
    CHECK(cap25->sharedValues.at("back_light_mode") == 2);
    CHECK(cap25->sharedValues.at("back_light_color") == 5);

    auto cap32Id = capStore.CreateFromSnapshot("32快照", fullState, false, allOpts, MonitorModel::RedmiGPro32U_2026);
    auto const* cap32 = capStore.FindById(cap32Id);
    CHECK(cap32 != nullptr);
    CHECK(cap32->sdrPicture.values.count("dynamic_definition") == 1);
    CHECK(cap32->sdrPicture.values.count("black_stretch") == 0);
    CHECK(cap32->sharedValues.at("black_stretch") == 2);
    CHECK(cap32->sharedValues.count("fps_counter") == 1);
    CHECK(cap32->sharedValues.count("stopwatch") == 1);
    CHECK(cap32->sharedValues.count("game_timer") == 1);
    CHECK(cap32->sharedValues.count("light_mode") == 1);
    CHECK(cap32->sharedValues.at("source") == 30);
    CHECK(cap32->sharedValues.at("sound_output") == 8);
    CHECK(cap32->sharedValues.count("fps_counter_legacy") == 0);
    CHECK(cap32->sharedValues.count("back_light_mode") == 0);
    CHECK(cap32->sharedValues.count("back_light_color") == 0);

    // 7b. black_stretch belongs to game_tools and is gated by options.gameTools
    CHECK(KeyOptionGroup("black_stretch") == "game_tools");
    PresetGroup bsOn = *cap32;
    bsOn.options.gameTools = true;
    CHECK(ComposePresetPayload(bsOn, false, MonitorModel::RedmiGPro32U_2026).at("black_stretch") == 2);
    PresetGroup bsOff = *cap32;
    bsOff.options.gameTools = false;
    CHECK(ComposePresetPayload(bsOff, false, MonitorModel::RedmiGPro32U_2026).count("black_stretch") == 0);

    // 8. ComposePresetPayload filters stale cross-model lighting & FPS keys (2026 32U vs 2025 27U)
    PresetGroup dualLegacy;
    dualLegacy.id = "dual_legacy";
    dualLegacy.name = "旧版混合预设";
    dualLegacy.options = { true, false, true, true, false, false };
    dualLegacy.sdrPicture.populated = true;
    dualLegacy.sdrPicture.values = { { "picture_mode", 14 }, { "backlight", 50 } };
    dualLegacy.sharedValues = {
        { "light_mode", 1 }, { "light_brightness", 10 }, { "light_temp", 1 }, { "light_color", 0 },
        { "back_light_mode", 2 }, { "back_light_color", 5 },
        { "fps_counter", 1 }, { "fps_counter_legacy", 1 }
    };
    auto payload32 = ComposePresetPayload(dualLegacy, false, MonitorModel::RedmiGPro32U_2026);
    CHECK(payload32.count("light_mode") == 1 && payload32.at("light_mode") == 1);
    CHECK(payload32.count("light_brightness") == 1);
    CHECK(payload32.count("light_temp") == 1);
    CHECK(payload32.count("light_color") == 1);
    CHECK(payload32.count("fps_counter") == 1 && payload32.at("fps_counter") == 1);
    CHECK(payload32.count("back_light_mode") == 0);
    CHECK(payload32.count("back_light_color") == 0);
    CHECK(payload32.count("fps_counter_legacy") == 0);

    auto payload25 = ComposePresetPayload(dualLegacy, false, MonitorModel::RedmiGPro27U_2025);
    CHECK(payload25.count("back_light_mode") == 1 && payload25.at("back_light_mode") == 2);
    CHECK(payload25.count("back_light_color") == 1 && payload25.at("back_light_color") == 5);
    CHECK(payload25.count("fps_counter_legacy") == 1 && payload25.at("fps_counter_legacy") == 1);
    CHECK(payload25.count("light_mode") == 0);
    CHECK(payload25.count("light_brightness") == 0);
    CHECK(payload25.count("light_temp") == 0);
    CHECK(payload25.count("light_color") == 0);
    CHECK(payload25.count("fps_counter") == 0);

    // 9. Dual-slot CreateFromSnapshot fills opposite slot with model defaults (no 32U keys on 27U 2025)
    CHECK(cap25->hdrPicture.populated && cap25->hdrPicture.values.at("picture_mode") == 18 &&
          cap25->hdrPicture.values.at("backlight") == 80 && cap25->hdrPicture.values.count("dynamic_definition") == 0);
    CHECK(cap32->hdrPicture.populated && cap32->hdrPicture.values.at("picture_mode") == 18 &&
          cap32->hdrPicture.values.at("backlight") == 80 && cap32->hdrPicture.values.at("dynamic_definition") == 0);
    std::string cap25Share = PresetStore::EncodeShareCode(*cap25, MonitorModel::RedmiGPro27U_2025, 3);
    PresetStore cap25Target;
    auto cap25Imp = cap25Target.ImportFromShareCode(cap25Share, MonitorModel::RedmiGPro27U_2025, 3);
    CHECK(cap25Imp.ok && cap25Imp.droppedUnsupportedKeys == 0);

    // 10. All-default multi-group preset compresses tightly and round-trips losslessly
    PresetOptions fiveOpts{ true, true, true, true, true, false };
    PresetGroup all5;
    all5.id = "all5";
    all5.name = "极简";
    all5.options = fiveOpts;
    all5.sdrPicture.populated = true;
    all5.sdrPicture.values = DefaultPictureSlotValues(MonitorModel::RedmiGPro32U_2026, false);
    all5.hdrPicture.populated = true;
    all5.hdrPicture.values = DefaultPictureSlotValues(MonitorModel::RedmiGPro32U_2026, true);
    all5.sharedValues = DefaultSharedValues(MonitorModel::RedmiGPro32U_2026, fiveOpts);
    all5.sharedValues["black_stretch"] = 3;
    all5.sharedValues["freesync"] = 1;
    std::string all5Code = PresetStore::EncodeShareCode(all5, MonitorModel::RedmiGPro32U_2026, 4);
    CHECK(all5Code.size() <= 40);
    auto all5Dec = PresetStore::DecodeShareCode(all5Code, &err);
    CHECK(all5Dec.has_value());
    CHECK(all5Dec->first.sharedValues.at("black_stretch") == 3);
    CHECK(all5Dec->first.sharedValues.at("freesync") == 1);
    CHECK(all5Dec->first.sharedValues.at("volume") == 20);
    CHECK(all5Dec->first.sharedValues.at("light_mode") == 4);
    CHECK(all5Dec->first.sharedValues.count("light_brightness") == 0);
    CHECK(all5Dec->first.sdrPicture.values.at("backlight") == 50);
    CHECK(all5Dec->first.hdrPicture.values.at("backlight") == 80);
    CHECK(all5Dec->first.sdrPicture.values.at("dynamic_definition") == 0);

    // 11. Branching sub-key pruning rules (screen light & back RGB light)
    PresetGroup lightOff;
    lightOff.name = "关灯";
    lightOff.options = { false, false, false, true, false, false };
    lightOff.sharedValues = { { "light_mode", 4 }, { "light_brightness", 10 }, { "light_temp", 1 }, { "light_color", 2 } };
    auto lightOffClean = SanitizePresetForExport(lightOff, MonitorModel::RedmiGPro32U_2026);
    CHECK(lightOffClean.sharedValues.size() == 1 && lightOffClean.sharedValues.at("light_mode") == 4);
    auto decOff = PresetStore::DecodeShareCode(PresetStore::EncodeShareCode(lightOff, MonitorModel::RedmiGPro32U_2026), &err);
    CHECK(decOff.has_value() && decOff->first.sharedValues.size() == 1 && decOff->first.sharedValues.at("light_mode") == 4);

    PresetGroup lightSolid;
    lightSolid.name = "纯色";
    lightSolid.options = { false, false, false, true, false, false };
    lightSolid.sharedValues = { { "light_mode", 2 }, { "light_brightness", 7 }, { "light_temp", 1 }, { "light_color", 3 } };
    auto lightSolidClean = SanitizePresetForExport(lightSolid, MonitorModel::RedmiGPro32U_2026);
    CHECK(lightSolidClean.sharedValues.at("light_brightness") == 7 && lightSolidClean.sharedValues.at("light_color") == 3);
    CHECK(lightSolidClean.sharedValues.count("light_temp") == 0);
    auto decSolid = PresetStore::DecodeShareCode(PresetStore::EncodeShareCode(lightSolid, MonitorModel::RedmiGPro32U_2026), &err);
    CHECK(decSolid.has_value() && decSolid->first.sharedValues.at("light_brightness") == 7 &&
          decSolid->first.sharedValues.at("light_color") == 3 && decSolid->first.sharedValues.count("light_temp") == 0);

    PresetGroup lightWarm;
    lightWarm.name = "照明";
    lightWarm.options = { false, false, false, true, false, false };
    lightWarm.sharedValues = { { "light_mode", 0 }, { "light_brightness", 5 }, { "light_temp", 2 }, { "light_color", 3 } };
    auto lightWarmClean = SanitizePresetForExport(lightWarm, MonitorModel::RedmiGPro32U_2026);
    CHECK(lightWarmClean.sharedValues.at("light_brightness") == 5 && lightWarmClean.sharedValues.at("light_temp") == 2);
    CHECK(lightWarmClean.sharedValues.count("light_color") == 0);

    PresetGroup backOff;
    backOff.name = "背灯关";
    backOff.options = { false, false, false, true, false, false };
    backOff.sharedValues = { { "back_light_mode", 0 }, { "back_light_color", 5 } };
    CHECK(SanitizePresetForExport(backOff, MonitorModel::RedmiGPro27U_2025).sharedValues.count("back_light_color") == 0);

    PresetGroup backBreathe;
    backBreathe.name = "背灯呼吸";
    backBreathe.options = { false, false, false, true, false, false };
    backBreathe.sharedValues = { { "back_light_mode", 2 }, { "back_light_color", 5 } };
    auto decBack = PresetStore::DecodeShareCode(PresetStore::EncodeShareCode(backBreathe, MonitorModel::RedmiGPro27U_2025), &err);
    CHECK(decBack.has_value() && decBack->first.sharedValues.at("back_light_mode") == 2 &&
          decBack->first.sharedValues.at("back_light_color") == 5);

    // 12. Real user 日常办公 scenario (32U, OS3, ForceSdr, dual slots kept)
    PresetGroup userOffice;
    userOffice.name = "日常办公";
    userOffice.systemHdr = SystemHdrAction::ForceSdr;
    userOffice.options = { true, true, false, false, false, false };
    userOffice.sdrPicture.populated = true;
    userOffice.sdrPicture.values = {
        { "picture_mode", 10 }, { "light_sensor", 1 }, { "backlight", 34 }, { "black_level", 50 },
        { "contrast", 50 }, { "saturation", 50 }, { "hue", 50 }, { "sharpness", 0 }, { "color_temp", 1 },
        { "local_dimming", 1 }, { "dynamic_definition", 0 }, { "memc", 0 }, { "response_time", 2 }, { "gamut", 3 }
    };
    userOffice.hdrPicture.populated = true;
    userOffice.hdrPicture.values = {
        { "picture_mode", 18 }, { "light_sensor", 0 }, { "backlight", 65 }, { "black_level", 50 },
        { "contrast", 50 }, { "saturation", 50 }, { "hue", 50 }, { "sharpness", 1 }, { "color_temp", 1 },
        { "local_dimming", 2 }, { "hdr_tone_mapping", 0 }, { "dynamic_definition", 0 }, { "memc", 0 }, { "response_time", 2 }, { "gamut", 0 }
    };
    userOffice.sharedValues = { { "freesync", 1 }, { "mode_320", 0 } };
    std::string userCode = PresetStore::EncodeShareCode(userOffice, MonitorModel::RedmiGPro32U_2026, 3);
    CHECK(userCode == "GPROU:EQMDAwzml6XluLjlip7lhawFAQoCAQMiDQETAwIDQQgBASEBpP8");
    CHECK(userCode.size() <= 64);
    auto uDec = PresetStore::DecodeShareCode(userCode, &err);
    CHECK(uDec.has_value());
    CHECK(uDec->first.sdrPicture.values == userOffice.sdrPicture.values);
    CHECK(uDec->first.hdrPicture.values == userOffice.hdrPicture.values);
    CHECK(uDec->first.sharedValues == userOffice.sharedValues);

    // 13. Model-aware LoadDefaults alignment (32U 2026, 27U 2025, Auto)
    {
        PresetStore def32;
        def32.LoadDefaults(MonitorModel::RedmiGPro32U_2026);
        for (auto const& p : def32.Presets())
        {
            CHECK(p.sdrPicture.populated && p.hdrPicture.populated);
            CHECK(p.sdrPicture.values.at("sharpness") == 0 && p.hdrPicture.values.at("sharpness") == 0);
            CHECK(p.sharedValues.count("back_light_mode") == 0 && p.sharedValues.count("back_light_color") == 0);
            CHECK(p.sharedValues.count("fps_counter_legacy") == 0);
            std::string sc = PresetStore::EncodeShareCode(p, MonitorModel::RedmiGPro32U_2026, 4);
            PresetStore t32;
            auto ri = t32.ImportFromShareCode(sc, MonitorModel::RedmiGPro32U_2026, 4);
            CHECK(ri.ok && ri.droppedUnsupportedKeys == 0);
        }
        auto const* f32 = def32.FindById("fps_game");
        CHECK(f32->sharedValues.at("fps_counter") == 1 && f32->sharedValues.at("light_mode") == 1);
        CHECK(f32->sharedValues.count("light_brightness") == 0 && f32->sharedValues.count("light_temp") == 0 && f32->sharedValues.count("light_color") == 0);
        auto const* o32 = def32.FindById("office");
        CHECK(o32->sharedValues.at("light_mode") == 0 && o32->sharedValues.count("light_color") == 0);
        auto const* n32 = def32.FindById("night");
        CHECK(n32->sharedValues.at("light_mode") == 0 && n32->sharedValues.count("light_color") == 0);

        PresetStore def25;
        def25.LoadDefaults(MonitorModel::RedmiGPro27U_2025);
        for (auto const& p : def25.Presets())
        {
            CHECK(p.sdrPicture.populated && p.hdrPicture.populated);
            CHECK(p.sdrPicture.values.at("sharpness") == 0 && p.hdrPicture.values.at("sharpness") == 0);
            CHECK(p.sdrPicture.values.count("dynamic_definition") == 0 && p.hdrPicture.values.count("dynamic_definition") == 0);
            CHECK(p.sharedValues.count("black_stretch") == 0 && p.sharedValues.count("fps_counter") == 0);
            CHECK(p.sharedValues.count("light_mode") == 0 && p.sharedValues.count("light_brightness") == 0 &&
                  p.sharedValues.count("light_temp") == 0 && p.sharedValues.count("light_color") == 0);
            std::string sc = PresetStore::EncodeShareCode(p, MonitorModel::RedmiGPro27U_2025, 3);
            PresetStore t25;
            auto ri = t25.ImportFromShareCode(sc, MonitorModel::RedmiGPro27U_2025, 3);
            CHECK(ri.ok && ri.droppedUnsupportedKeys == 0);
        }
        auto const* f25 = def25.FindById("fps_game");
        CHECK(f25->sharedValues.at("fps_counter_legacy") == 1 && f25->sharedValues.at("back_light_mode") == 5);
        CHECK(f25->sharedValues.count("back_light_color") == 0);
        auto const* n25 = def25.FindById("night");
        CHECK(n25->sharedValues.at("back_light_mode") == 1 && n25->sharedValues.at("back_light_color") == 6);

        PresetStore defAuto;
        defAuto.LoadDefaults(MonitorModel::Auto);
        for (auto const& p : defAuto.Presets())
        {
            CHECK(p.sdrPicture.values.count("dynamic_definition") == 0 && p.hdrPicture.values.count("dynamic_definition") == 0);
            CHECK(p.sharedValues.count("black_stretch") == 0 && p.sharedValues.count("fps_counter") == 0 &&
                  p.sharedValues.count("fps_counter_legacy") == 0 && p.sharedValues.count("light_mode") == 0 &&
                  p.sharedValues.count("back_light_mode") == 0);
        }
    }
    return 0;
}

static int TestSystemBrightnessPolicy()
{
    // Mapping bounds (Windows 0..100 -> Monitor backlight 1..100)
    CHECK(MapSystemBrightnessToBacklight(-10) == 1);
    CHECK(MapSystemBrightnessToBacklight(0) == 1);
    CHECK(MapSystemBrightnessToBacklight(1) == 1);
    CHECK(MapSystemBrightnessToBacklight(42) == 42);
    CHECK(MapSystemBrightnessToBacklight(100) == 100);
    CHECK(MapSystemBrightnessToBacklight(150) == 100);

    // Baseline seeding never triggers an unsolicited backlight write
    SystemBrightnessSyncTracker tracker;
    CHECK(!tracker.OnSystemBrightnessObserved(60).has_value());
    CHECK(!tracker.OnSystemBrightnessObserved(60).has_value());
    auto changed = tracker.OnSystemBrightnessObserved(75);
    CHECK(changed.has_value() && *changed == 75);

    // Transition to 0 maps to 1; redundant 0 -> 1 stays deduplicated
    auto toZero = tracker.OnSystemBrightnessObserved(0);
    CHECK(toZero.has_value() && *toZero == 1);
    CHECK(!tracker.OnSystemBrightnessObserved(1).has_value());

    // Reset + explicit SeedBaseline lets the very first drag emit immediately
    tracker.Reset();
    tracker.SeedBaseline(50);
    auto firstDrag = tracker.OnSystemBrightnessObserved(55);
    CHECK(firstDrag.has_value() && *firstDrag == 55);

    // Leading-edge + trailing-edge throttle
    using Clock = SystemBrightnessThrottle::Clock;
    SystemBrightnessThrottle throttle(std::chrono::milliseconds(80));
    auto t0 = Clock::now();
    auto d1 = throttle.Submit(40, t0);
    CHECK(d1.sendNow.has_value() && *d1.sendNow == 40 && !d1.scheduleDelay.has_value());

    auto d2 = throttle.Submit(50, t0 + std::chrono::milliseconds(20));
    CHECK(!d2.sendNow.has_value() && d2.scheduleDelay.has_value() && d2.scheduleDelay->count() == 60);

    auto d3 = throttle.Submit(65, t0 + std::chrono::milliseconds(50));
    CHECK(!d3.sendNow.has_value() && d3.scheduleDelay.has_value() && d3.scheduleDelay->count() == 30);

    auto flushed = throttle.Flush(t0 + std::chrono::milliseconds(80));
    CHECK(flushed.has_value() && *flushed == 65);
    CHECK(!throttle.HasPending());

    // Next update after interval sends immediately again
    auto d4 = throttle.Submit(80, t0 + std::chrono::milliseconds(200));
    CHECK(d4.sendNow.has_value() && *d4.sendNow == 80);

    // Pure ADB mode uses a longer throttle interval (e.g. 450ms)
    throttle.SetMinInterval(std::chrono::milliseconds(450));
    CHECK(throttle.MinInterval().count() == 450);
    auto d5 = throttle.Submit(90, t0 + std::chrono::milliseconds(300));
    CHECK(!d5.sendNow.has_value() && d5.scheduleDelay.has_value() && d5.scheduleDelay->count() == 350);
    auto flushedAdb = throttle.Flush(t0 + std::chrono::milliseconds(650));
    CHECK(flushedAdb.has_value() && *flushedAdb == 90);
    return 0;
}

static int TestPresetFailedDecode()
{
    auto partial = Ble::Decode(R"({"applied":1,"failed":["sync:unavailable","gamut:not_applied"],"ok":true,"cmd":"PRESET"})");
    CHECK(partial.has_value());
    CHECK(partial->ok && partial->error == Ble::Error::None);
    CHECK(partial->appliedCount.has_value() && *partial->appliedCount == 1);
    CHECK(partial->failed.size() == 2);
    CHECK(partial->failed[0] == "sync:unavailable");
    CHECK(partial->failed[1] == "gamut:not_applied");

    auto emptyFailed = Ble::Decode(R"({"applied":3,"failed":[],"ok":true,"cmd":"PRESET"})");
    CHECK(emptyFailed.has_value() && emptyFailed->ok && emptyFailed->failed.empty());

    auto noFailed = Ble::Decode(R"({"applied":3,"ok":true,"cmd":"PRESET"})");
    CHECK(noFailed.has_value() && noFailed->ok && noFailed->failed.empty());

    auto allFailed = Ble::Decode(R"({"applied":0,"failed":["picture_mode:unavailable"],"ok":false,"err":"not_applied","cmd":"PRESET"})");
    CHECK(allFailed.has_value() && !allFailed->ok && allFailed->error == Ble::Error::NotApplied);
    CHECK(allFailed->failed.size() == 1 && allFailed->failed[0] == "picture_mode:unavailable");
    return 0;
}

int main()
{
    if (TestMonitorMappings() != 0) return 1;
    if (TestPresetEngine() != 0) return 1;
    if (TestBleProtocol() != 0) return 1;
    if (TestVolumeAndPlacement() != 0) return 1;
    if (TestMonitorModelDetection() != 0) return 1;
    if (TestUpdateCore() != 0) return 1;
    if (TestPresetUpgradeAndShare() != 0) return 1;
    if (TestSystemBrightnessPolicy() != 0) return 1;
    if (TestPresetFailedDecode() != 0) return 1;
    std::cout << "ALL CORE TESTS PASSED (" << g_passed << " assertions)\n";
    return 0;
}
