#pragma once

#include <windows.h>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <winrt/Microsoft.UI.Dispatching.h>
#include <winrt/Microsoft.UI.Windowing.h>
#include <winrt/Microsoft.UI.Xaml.Controls.h>
#include <winrt/Microsoft.UI.Xaml.Controls.Primitives.h>
#include <winrt/Microsoft.UI.Xaml.Shapes.h>

#include "HdrMonitor.h"
#include "PresetEngine.h"
#include "TrayProtocol.h"

class SettingsWindow
{
public:
    SettingsWindow();
    ~SettingsWindow();

    SettingsWindow(SettingsWindow const&) = delete;
    SettingsWindow& operator=(SettingsWindow const&) = delete;

    void Show(int initialTab = 0);
    void Hide();
    bool IsVisible() const { return m_appWindow && m_appWindow.IsVisible(); }
    void ApplyState(
        TrayProtocol::Snapshot const& state,
        std::string const& presetsJson,
        std::string const& scanResultsJson);

    std::function<void()> OnSaved;
    std::function<void()> OnReloadSettings;
    std::function<bool(int)> OnCaptureChanged;
    std::function<void()> OnStartLanScan;
    std::function<void()> OnStartLanDiscovery;
    std::function<void(std::string const&)> OnInstallCompanion;
    std::function<void(std::string const&)> OnApplyPreset;
    std::function<void(std::string const&)> OnSavePresetsJson;
    std::function<void(std::string const&)> OnCapturePreset;
    std::function<void(std::string const&)> OnUpdatePresetSlot;
    std::function<void()> OnCheckForUpdates;
    std::function<void()> OnToggleMicMute;
    std::function<void()> OnForceTakeoverMic;
    std::function<void()> OnRetryMic;
    std::function<void()> OnStartMicCalibration;

private:
    void BuildUi();
    winrt::Microsoft::UI::Xaml::Controls::StackPanel BuildConnectionTab();
    winrt::Microsoft::UI::Xaml::Controls::StackPanel BuildPresetsTab();
    winrt::Microsoft::UI::Xaml::Controls::StackPanel BuildSystemTab();
    winrt::Microsoft::UI::Xaml::Controls::StackPanel BuildTvTab();
    void SelectTab(int index);
    void ApplyTheme();
    void ClearError();
    void ChangeMode();
    void SaveConnection(bool close = true);
    void SyncSystemSwitches();
    void RefreshMicOutputDevices();
    void PrefillTvAdbAddress();
    std::optional<std::wstring> ResolveTvAdbAddress();
    void SetTvBusy(bool busy);
    void SetTvInlineStatus(winrt::Microsoft::UI::Xaml::Controls::TextBlock const& target, std::wstring const& text, int severity = 0);
    void ProbeTvAdbAnd4kState();
    void ShowTv4kConfirm(bool enable);
    void HideTv4kConfirm();
    void ExecuteTv4kToggle(bool enable);
    void PickAndInstallTvApks();
    void InstallTvApks(std::vector<std::wstring> const& paths);
    void UpdateApkDropZoneVisual();
    void RebuildPresetList();
    void LoadPresetIntoEditor(std::string const& id);
    void SaveEditorToPreset();
    void LoadSlotFieldsToEditor(bool hdrSlot);
    void SaveSlotFieldsFromEditor(bool hdrSlot);
    void UpdatePresetSectionVisibility();
    void UpdateEditorLightModeVisibility();
    void UpdateEditorCapabilityVisibility();
    void ShowPresetActionFeedback(winrt::Microsoft::UI::Xaml::Controls::InfoBarSeverity severity, std::wstring const& message);
    void CopySelectedShareCode();
    void ImportShareCodeFromInput();
    void ExportPresetsFile();
    void ImportPresetsFile();
    void RebuildScanResults(std::string const& json);
    void RefreshDisplaysList();
    void ResizeToContent();
    void CenterOnScreen();
    void EnsureOnScreen();
    void ScheduleDisplayRelayout();
    void RelayoutForDisplayChange();
    static LRESULT CALLBACK FrameSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
        UINT_PTR subclassId, DWORD_PTR refData);

    winrt::Microsoft::UI::Xaml::Window m_window{ nullptr };
    winrt::Microsoft::UI::Windowing::AppWindow m_appWindow{ nullptr };
    HWND m_hwnd{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Grid m_root{ nullptr };
    bool m_xamlRootHooked{ false };
    bool m_relayoutPending{ false };
    double m_lastScale{ 0.0 };

    int m_activeTab{ 0 };
    std::vector<winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton> m_tabButtons;
    std::vector<winrt::Microsoft::UI::Xaml::Controls::StackPanel> m_tabPanels;

    // Connection Tab
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_mode{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_lanSection{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBox m_lanAddressField{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_discoverLanBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_lanScanResultsPanel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_companionTokenSection{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_adbSection{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_bleSection{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_installCard{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBox m_installIpField{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_installScanBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_installCompanionBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_installStatusText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_installScanResultsPanel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBox m_addressField{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_scanBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_scanResultsPanel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::PasswordBox m_tokenField{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_bleDetail{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::InfoBar m_errorInfo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_saveConnBtn{ nullptr };
    std::wstring m_lastInstallStatus;

    // Presets Tab
    GPro::PresetStore m_store;
    std::string m_lastPresetsJson;
    std::string m_lastScanJson;
    std::string m_selectedPresetId;
    bool m_editingHdrSlot{ false };
    bool m_syncingEditor{ false };
    TrayProtocol::Snapshot m_lastSnapshot{};

    winrt::Microsoft::UI::Xaml::Controls::ListView m_presetList{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBox m_presetNameBox{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::CheckBox m_showQuickCheck{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_hkModCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_hkKeyCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edSystemHdr{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::CheckBox m_optPicture{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::CheckBox m_optSync{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::CheckBox m_optGame{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::CheckBox m_optLight{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::CheckBox m_optAudio{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::CheckBox m_optSource{ nullptr };

    // Dynamic parameter group sections (shown only when corresponding CheckBox is checked)
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_emptyOptHint{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_secPicture{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_secSync{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_secGame{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_secLight{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_secAudio{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_secSource{ nullptr };

    // Display Sync (320Hz / FreeSync)
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_edMode320{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_edFreesync{ nullptr };

    // Picture Slot (SDR / HDR)
    winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton m_slotSdrBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Primitives::ToggleButton m_slotHdrBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edPicMode{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_edBacklight{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_edBacklightText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edLocalDimming{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edColorTemp{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_edRgbSection{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_edRedGain{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_edGreenGain{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_edBlueGain{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBox m_edRedGainBox{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBox m_edGreenGainBox{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBox m_edBlueGainBox{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edGamut{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edResponse{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edMemc{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edHdrTone{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_edLightSensor{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_edDynDef{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_edBlackLevel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_edBlackLevelText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_edContrast{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_edContrastText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_edSaturation{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_edSaturationText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_edHue{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_edHueText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_edSharpness{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_edSharpnessText{ nullptr };

    // Game Tools
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edCrosshair{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_edDynCrosshair{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edSniperScope{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_edSniperNight{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edFpsCounter{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_edFpsLegacy{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edGameTimer{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Grid m_edGameExtraRow{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edBlackStretch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_edStopwatch{ nullptr };

    // Screen Light (26/32U) & Back RGB Atmosphere Light (25-model 27U)
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_secLightHeader{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_edScreenLightPanel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Grid m_edLightBrightRow{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edLightMode{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_edLightBright{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_edLightBrightText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edLightTemp{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edLightColor{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_edBackLightPanel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edBackLightMode{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edBackLightColor{ nullptr };

    // Audio & Source
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edSoundOutput{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_edVolume{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_edVolumeText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_edMuted{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_edSource{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::InfoBar m_presetInfo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_shareImportCard{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBox m_shareCodeInput{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::InfoBar m_presetActionInfo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::InfoBar m_modelHintInfo{ nullptr };

    // System Tab
    std::vector<HdrMonitor::DisplayInfo> m_displays;
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_monitorModelCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_detectedModelText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_hdrDisplayCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_hdrAutoPresetSwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_volumeKeyModeCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_syncSystemBrightnessSwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_systemBrightnessTitle{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_systemBrightnessHintText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_startupSwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_autoUpdateSwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_versionText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_checkUpdateBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_downloadUpdateBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_updateStatusText{ nullptr };
    std::wstring m_lastUpdateMessage;
    bool m_syncingSystem{ false };
    std::shared_ptr<std::atomic<bool>> m_alive{ std::make_shared<std::atomic<bool>>(true) };
    std::atomic<uint64_t> m_brightnessProbeGen{ 0 };
    std::optional<bool> m_cachedSystemBrightnessAvailable;

    // TV Zone Tab
    winrt::Microsoft::UI::Xaml::Controls::TextBox m_tvAdbAddressField{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_tvProbeBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tvAdbStatusText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tv4kStateText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_tvEnable4kBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_tvReset1080Btn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Border m_tv4kConfirmBar{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tv4kConfirmText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_tv4kConfirmOkBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_tv4kConfirmCancelBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tv4kStatusText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Grid m_tvApkDropZone{ nullptr };
    winrt::Microsoft::UI::Xaml::Shapes::Rectangle m_tvApkDropOutline{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::FontIcon m_tvApkDropIcon{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tvApkHintText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_tvInstallApkBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tvApkStatusText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ToggleSwitch m_tvMicSwitch{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::StackPanel m_tvMicDetailsPanel{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_tvMicMuteBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_tvMicTakeoverBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Slider m_tvMicGainSlider{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tvMicGainText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::Button m_tvMicCalibBtn{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tvMicCalibText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_tvMicDeviceCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_tvMicHkModCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::ComboBox m_tvMicHkKeyCombo{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::CheckBox m_tvMicPinQuickCheck{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tvMicStatusText{ nullptr };
    winrt::Microsoft::UI::Xaml::Controls::TextBlock m_tvMicCableText{ nullptr };
    std::vector<std::wstring> m_tvMicDeviceNames;
    bool m_syncingMic{ false };
    bool m_micActionIsRetry{ false };
    bool m_tvBusy{ false };
    bool m_tvPendingEnable4k{ false };
    bool m_tvApkDragging{ false };
    bool m_tvApkHovered{ false };
};
