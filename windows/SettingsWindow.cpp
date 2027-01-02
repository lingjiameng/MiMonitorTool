#include "pch.h"
#include "SettingsWindow.h"

#include <algorithm>
#include <cmath>
#include <commctrl.h>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <limits>
#include <microsoft.ui.xaml.window.h>
#include <shobjidl.h>
#include <sstream>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>

#include "Adb.h"
#include "Config.h"
#include "Log.h"
#include "MicClient.h"
#include "NetworkScan.h"
#include "Startup.h"
#include "SystemBrightnessMonitor.h"
#include "UiTheme.h"
#include "UpdateCore.h"

using namespace winrt;
using namespace winrt::Microsoft::UI::Windowing;
using namespace winrt::Microsoft::UI::Xaml;
using namespace winrt::Microsoft::UI::Xaml::Controls;
using namespace winrt::Microsoft::UI::Xaml::Controls::Primitives;
using namespace winrt::Microsoft::UI::Xaml::Input;
using namespace winrt::Microsoft::UI::Xaml::Media;

namespace
{
    void HideTextBoxDeleteButton(DependencyObject const& node)
    {
        if (!node) return;
        int count = VisualTreeHelper::GetChildrenCount(node);
        for (int i = 0; i < count; ++i)
        {
            auto child = VisualTreeHelper::GetChild(node, i);
            if (auto fe = child.try_as<FrameworkElement>(); fe && fe.Name() == L"DeleteButton")
            {
                fe.Width(0);
                fe.MinWidth(0);
                fe.MaxWidth(0);
                fe.Margin(ThicknessHelper::FromLengths(0, 0, 0, 0));
                fe.Opacity(0);
                fe.IsHitTestVisible(false);
                if (auto ctrl = child.try_as<Control>())
                {
                    ctrl.Padding(ThicknessHelper::FromLengths(0, 0, 0, 0));
                    ctrl.IsTabStop(false);
                }
                return;
            }
            HideTextBoxDeleteButton(child);
        }
    }

    constexpr uint32_t kModChoices[] = {
        0,
        GPro::kModControl | GPro::kModAlt,
        GPro::kModControl | GPro::kModShift,
        GPro::kModAlt | GPro::kModShift,
        GPro::kModWin | GPro::kModShift,
    };

    struct KeyChoice { uint32_t vk; wchar_t const* label; };
    std::vector<KeyChoice> const& KeyChoices()
    {
        static std::vector<KeyChoice> list = [] {
            std::vector<KeyChoice> out;
            out.push_back({ 0, L"无" });
            for (wchar_t c = L'1'; c <= L'9'; ++c) out.push_back({ static_cast<uint32_t>(c), nullptr });
            out.push_back({ static_cast<uint32_t>('0'), L"0" });
            for (uint32_t i = 0; i < 12; ++i) out.push_back({ 0x70 + i, nullptr });
            for (wchar_t c = L'A'; c <= L'Z'; ++c) out.push_back({ static_cast<uint32_t>(c), nullptr });
            return out;
        }();
        return list;
    }

    std::wstring KeyChoiceLabel(uint32_t vk)
    {
        if (vk == 0) return L"无";
        if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z'))
            return std::wstring(1, static_cast<wchar_t>(vk));
        if (vk >= 0x70 && vk <= 0x7B)
            return L"F" + std::to_wstring(vk - 0x70 + 1);
        return L"VK" + std::to_wstring(vk);
    }

    constexpr int kSdrModes[]        = { 14, 10, 9 };
    constexpr int kHdrModes[]        = { 18, 16, 17 };
    constexpr int kColorTemps[]      = { 0, 1, 2, 8, 3 };
    constexpr int kGamuts[]          = { 0, 3, 6, 4, 5, 7 };
    constexpr int kResponses[]       = { 1, 2, 3 };
    constexpr int kMemcValues[]      = { 0, 1, 2, 3 };
    constexpr int kHdrToneValues[]     = { 0, 1, 2, 3 };
    constexpr int kBlackStretchValues[] = { 0, 1, 2, 3 };
    constexpr int kCrosshairValues[] = { 0, 1, 2, 3, 4, 5 };
    constexpr int kSniperValues[]    = { 0, 1, 3, 5, 7, 10 };
    constexpr int kFpsValues[]       = { 0, 1, 2 };
    constexpr int kTimerValues[]     = { 0, 60, 300, 1800, 3600 };
    constexpr int kSoundOutputs[]    = { 0, 8, 5 };
    constexpr int kSources[]         = { 29, 23, 24, 30 };

    template<size_t N>
    int IndexOf(int const (&arr)[N], int value, int fallback = 0)
    {
        for (size_t i = 0; i < N; ++i) if (arr[i] == value) return static_cast<int>(i);
        return fallback;
    }

    void AddCol(Grid const& g, GridUnitType t, double v)
    {
        ColumnDefinition d; d.Width(GridLength{ v, t }); g.ColumnDefinitions().Append(d);
    }

    bool ContainsSharePrefixW(std::wstring const& text)
    {
        static constexpr wchar_t kLower[] = L"gprou:";
        constexpr size_t kLen = 6;
        if (text.size() < kLen) return false;
        for (size_t i = 0; i + kLen <= text.size(); ++i)
        {
            bool match = true;
            for (size_t j = 0; j < kLen; ++j)
            {
                if (std::towlower(text[i + j]) != kLower[j])
                {
                    match = false;
                    break;
                }
            }
            if (match) return true;
        }
        return false;
    }

    bool SetClipboardTextW(HWND owner, std::wstring const& text)
    {
        if (!OpenClipboard(owner)) return false;
        EmptyClipboard();
        size_t bytes = (text.size() + 1) * sizeof(wchar_t);
        HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (!mem)
        {
            CloseClipboard();
            return false;
        }
        void* dst = GlobalLock(mem);
        if (!dst)
        {
            GlobalFree(mem);
            CloseClipboard();
            return false;
        }
        std::memcpy(dst, text.c_str(), bytes);
        GlobalUnlock(mem);
        if (!SetClipboardData(CF_UNICODETEXT, mem))
        {
            GlobalFree(mem);
            CloseClipboard();
            return false;
        }
        CloseClipboard();
        return true;
    }

    std::optional<std::wstring> GetClipboardTextW(HWND owner)
    {
        if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) return std::nullopt;
        if (!OpenClipboard(owner)) return std::nullopt;
        HANDLE data = GetClipboardData(CF_UNICODETEXT);
        if (!data)
        {
            CloseClipboard();
            return std::nullopt;
        }
        size_t byteSize = GlobalSize(data);
        auto const* ptr = static_cast<wchar_t const*>(GlobalLock(data));
        if (!ptr || byteSize < sizeof(wchar_t))
        {
            if (ptr) GlobalUnlock(data);
            CloseClipboard();
            return std::nullopt;
        }
        size_t maxChars = byteSize / sizeof(wchar_t);
        size_t len = wcsnlen(ptr, maxChars);
        std::wstring out(ptr, len);
        GlobalUnlock(data);
        CloseClipboard();
        return out;
    }

    std::optional<std::wstring> PickSaveJsonPath(HWND owner, wchar_t const* defaultName)
    {
        com_ptr<IFileSaveDialog> dialog;
        if (FAILED(CoCreateInstance(CLSID_FileSaveDialog, nullptr, CLSCTX_INPROC_SERVER,
                __uuidof(IFileSaveDialog), dialog.put_void())))
            return std::nullopt;

        COMDLG_FILTERSPEC filters[] = {
            { L"GProControl 预设文件 (*.json)", L"*.json" },
        };
        dialog->SetFileTypes(1, filters);
        dialog->SetDefaultExtension(L"json");
        dialog->SetFileName(defaultName);
        DWORD options = 0;
        if (SUCCEEDED(dialog->GetOptions(&options)))
            dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_OVERWRITEPROMPT);

        if (FAILED(dialog->Show(owner))) return std::nullopt;
        com_ptr<IShellItem> item;
        if (FAILED(dialog->GetResult(item.put())) || !item) return std::nullopt;
        PWSTR rawPath = nullptr;
        if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath)) || !rawPath) return std::nullopt;
        std::wstring path(rawPath);
        CoTaskMemFree(rawPath);
        return path;
    }

    std::optional<std::wstring> PickOpenJsonPath(HWND owner)
    {
        com_ptr<IFileOpenDialog> dialog;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                __uuidof(IFileOpenDialog), dialog.put_void())))
            return std::nullopt;

        COMDLG_FILTERSPEC filters[] = {
            { L"预设文件 (*.json)", L"*.json" },
            { L"所有文件 (*.*)", L"*.*" },
        };
        dialog->SetFileTypes(2, filters);
        DWORD options = 0;
        if (SUCCEEDED(dialog->GetOptions(&options)))
            dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);

        if (FAILED(dialog->Show(owner))) return std::nullopt;
        com_ptr<IShellItem> item;
        if (FAILED(dialog->GetResult(item.put())) || !item) return std::nullopt;
        PWSTR rawPath = nullptr;
        if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath)) || !rawPath) return std::nullopt;
        std::wstring path(rawPath);
        CoTaskMemFree(rawPath);
        return path;
    }

    std::vector<std::wstring> PickOpenApkPaths(HWND owner)
    {
        std::vector<std::wstring> paths;
        com_ptr<IFileOpenDialog> dialog;
        if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                __uuidof(IFileOpenDialog), dialog.put_void())))
            return paths;

        COMDLG_FILTERSPEC filters[] = {
            { L"Android 安装包 (*.apk)", L"*.apk" },
            { L"所有文件 (*.*)", L"*.*" },
        };
        dialog->SetFileTypes(2, filters);
        DWORD options = 0;
        if (SUCCEEDED(dialog->GetOptions(&options)))
            dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT);

        if (FAILED(dialog->Show(owner))) return paths;
        com_ptr<IShellItemArray> items;
        if (FAILED(dialog->GetResults(items.put())) || !items) return paths;
        DWORD count = 0;
        if (FAILED(items->GetCount(&count))) return paths;
        for (DWORD i = 0; i < count; ++i)
        {
            com_ptr<IShellItem> item;
            if (FAILED(items->GetItemAt(i, item.put())) || !item) continue;
            PWSTR rawPath = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath)) && rawPath)
            {
                paths.emplace_back(rawPath);
                CoTaskMemFree(rawPath);
            }
        }
        return paths;
    }

    bool HasApkExtension(std::wstring const& path)
    {
        auto ext = std::filesystem::path(path).extension().wstring();
        for (auto& ch : ext) ch = static_cast<wchar_t>(towlower(ch));
        return ext == L".apk";
    }

    std::optional<bool> ParseWmSizeIs4k(std::wstring_view output)
    {
        auto parseWxH = [](std::wstring_view line) -> std::optional<std::pair<int, int>> {
            auto colon = line.rfind(L':');
            if (colon == std::wstring_view::npos) return std::nullopt;
            auto val = line.substr(colon + 1);
            while (!val.empty() && iswspace(val.front())) val.remove_prefix(1);
            while (!val.empty() && iswspace(val.back())) val.remove_suffix(1);
            auto xPos = val.find(L'x');
            if (xPos == std::wstring_view::npos) xPos = val.find(L'X');
            if (xPos == std::wstring_view::npos) return std::nullopt;
            try
            {
                int w = std::stoi(std::wstring(val.substr(0, xPos)));
                int h = std::stoi(std::wstring(val.substr(xPos + 1)));
                if (w > 0 && h > 0) return std::make_pair(w, h);
            }
            catch (...) {}
            return std::nullopt;
        };

        std::optional<std::pair<int, int>> physical;
        std::optional<std::pair<int, int>> overrideSz;
        size_t start = 0;
        while (start < output.size())
        {
            size_t end = output.find(L'\n', start);
            if (end == std::wstring_view::npos) end = output.size();
            auto line = output.substr(start, end - start);
            if (!line.empty() && line.back() == L'\r') line.remove_suffix(1);
            if (line.find(L"Override size") != std::wstring_view::npos)
                overrideSz = parseWxH(line);
            else if (line.find(L"Physical size") != std::wstring_view::npos)
                physical = parseWxH(line);
            start = end + 1;
        }
        auto chosen = overrideSz ? overrideSz : physical;
        if (!chosen) return std::nullopt;
        return chosen->first > 1920 || chosen->second > 1080;
    }

    std::optional<int> ParseWmOverrideDensity(std::wstring_view output)
    {
        size_t start = 0;
        while (start < output.size())
        {
            size_t end = output.find(L'\n', start);
            if (end == std::wstring_view::npos) end = output.size();
            auto line = output.substr(start, end - start);
            if (!line.empty() && line.back() == L'\r') line.remove_suffix(1);
            if (line.find(L"Override density") != std::wstring_view::npos)
            {
                auto colon = line.rfind(L':');
                if (colon != std::wstring_view::npos)
                {
                    auto val = line.substr(colon + 1);
                    while (!val.empty() && iswspace(val.front())) val.remove_prefix(1);
                    while (!val.empty() && iswspace(val.back())) val.remove_suffix(1);
                    try
                    {
                        int dpi = std::stoi(std::wstring(val));
                        if (dpi > 0) return dpi;
                    }
                    catch (...) {}
                }
            }
            start = end + 1;
        }
        return std::nullopt;
    }

    std::wstring FormatAdbInstallError(std::wstring const& output)
    {
        if (output.find(L"INSTALL_FAILED_NO_MATCHING_ABIS") != std::wstring::npos)
            return L"架构不匹配（请安装 armv7a / arm64-v8a 版本）";
        if (output.find(L"INSTALL_FAILED_INSUFFICIENT_STORAGE") != std::wstring::npos)
            return L"显示器存储空间不足";
        if (output.find(L"INSTALL_FAILED_UPDATE_INCOMPATIBLE") != std::wstring::npos)
            return L"签名冲突，请先卸载显示器上已安装的旧版本";
        if (output.find(L"INSTALL_FAILED_OLDER_SDK") != std::wstring::npos ||
            output.find(L"INSTALL_FAILED_NEWER_SDK") != std::wstring::npos)
            return L"Android 系统版本不兼容";
        if (output.find(L"INSTALL_PARSE_FAILED") != std::wstring::npos)
            return L"APK 文件解析失败或已损坏";
        if (output.find(L"unauthorized") != std::wstring::npos)
            return L"ADB 未授权，请在显示器遥控器上选择「始终允许」";
        if (output.find(L"offline") != std::wstring::npos)
            return L"设备离线，请检查显示器网络 ADB 状态";

        auto failPos = output.find(L"Failure");
        if (failPos != std::wstring::npos)
        {
            auto endPos = output.find_first_of(L"\r\n", failPos);
            auto line = output.substr(failPos, endPos == std::wstring::npos ? std::wstring::npos : endPos - failPos);
            if (!line.empty()) return line;
        }
        if (output.empty()) return L"ADB 无响应或安装超时";
        auto endPos = output.find_first_of(L"\r\n");
        auto firstLine = output.substr(0, endPos);
        if (firstLine.size() > 96) firstLine.resize(96);
        return firstLine;
    }

    std::wstring FormatImportMessageW(GPro::PresetImportResult const& res)
    {
        std::wstring msg = L"已导入 " + std::to_wstring(res.importedIds.size()) + L" 条预设";
        if (res.importedNames.size() == 1)
            msg += L"「" + Config::Utf8ToWide(res.importedNames.front()) + L"」";

        if (res.modelMismatch || res.osMismatch)
        {
            std::wstring modelLabel;
            if (res.unknownSourceModel)
                modelLabel = L"未知新款机型";
            else if (res.sourceModel != GPro::MonitorModel::Auto)
                modelLabel = GPro::MonitorModelDisplayNameW(res.sourceModel);

            std::wstring osLabel = (res.sourceOsMajor > 0)
                ? (L"OS" + std::to_wstring(res.sourceOsMajor)) : L"";

            if (!modelLabel.empty() && !osLabel.empty())
                msg += L"（来源：" + modelLabel + L" · " + osLabel + L"）";
            else if (!modelLabel.empty())
                msg += L"（来源机型：" + modelLabel + L"）";
            else if (!osLabel.empty())
                msg += L"（来源系统：" + osLabel + L"）";
        }
        if (res.droppedUnsupportedKeys > 0)
        {
            msg += L"，已自动跳过 " + std::to_wstring(res.droppedUnsupportedKeys) + L" 项当前机型不支持的参数";
        }
        msg += L"。";
        return msg;
    }
}

SettingsWindow::SettingsWindow()
{
    m_window = Window();
    m_window.SystemBackdrop(DesktopAcrylicBackdrop());
    check_hresult(m_window.as<IWindowNative>()->get_WindowHandle(&m_hwnd));
    m_appWindow = m_window.AppWindow();
    m_appWindow.Title(L"设置与预设管理 · GProControl");
    if (auto presenter = m_appWindow.Presenter().try_as<OverlappedPresenter>())
    {
        presenter.IsResizable(false);
        presenter.IsMaximizable(false);
        presenter.IsMinimizable(false);
    }
    SetWindowSubclass(m_hwnd, &SettingsWindow::FrameSubclassProc, 1, reinterpret_cast<DWORD_PTR>(this));
    m_appWindow.Closing([this](auto const&, AppWindowClosingEventArgs const& args) {
        args.Cancel(true);
        Hide();
    });
    BuildUi();
    ApplyTheme();
    SelectTab(0);
    m_root.ActualThemeChanged([this](auto const&, auto const&) { ApplyTheme(); });
    m_root.Loaded([this](auto const&, auto const&) {
        ResizeToContent();
        if (!m_xamlRootHooked)
        {
            if (auto xamlRoot = m_root.XamlRoot())
            {
                m_xamlRootHooked = true;
                m_lastScale = xamlRoot.RasterizationScale();
                xamlRoot.Changed([this](auto const& sender, auto const&) {
                    double scale = sender.RasterizationScale();
                    if (scale > 0.0 && std::abs(scale - m_lastScale) > 0.001)
                    {
                        m_lastScale = scale;
                        ScheduleDisplayRelayout();
                    }
                });
            }
        }
    });
}

SettingsWindow::~SettingsWindow()
{
    if (m_alive) m_alive->store(false);
    if (m_hwnd)
    {
        RemoveWindowSubclass(m_hwnd, &SettingsWindow::FrameSubclassProc, 1);
        m_hwnd = nullptr;
    }
}

LRESULT CALLBACK SettingsWindow::FrameSubclassProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
    UINT_PTR subclassId, DWORD_PTR refData)
{
    if (message == WM_NCDESTROY)
    {
        RemoveWindowSubclass(window, &SettingsWindow::FrameSubclassProc, subclassId);
        return DefSubclassProc(window, message, wParam, lParam);
    }
    LRESULT result = DefSubclassProc(window, message, wParam, lParam);
    if (refData && (message == WM_DISPLAYCHANGE || message == WM_DPICHANGED ||
        (message == WM_SETTINGCHANGE && wParam == SPI_SETWORKAREA)))
    {
        reinterpret_cast<SettingsWindow*>(refData)->ScheduleDisplayRelayout();
    }
    return result;
}

void SettingsWindow::BuildUi()
{
    m_root = Grid();

    Grid shell;
    RowDefinition r0, r1;
    r0.Height(GridLength{ 0, GridUnitType::Auto });
    r1.Height(GridLength{ 1, GridUnitType::Star });
    shell.RowDefinitions().Append(r0);
    shell.RowDefinitions().Append(r1);
    shell.RowSpacing(12);

    Grid tabBar;
    tabBar.Margin(Thickness{ 24, 14, 24, 0 });
    tabBar.ColumnSpacing(8);
    wchar_t const* titles[] = { L"连接设置", L"预设组管理", L"联动与系统", L"TV 专区" };
    for (int i = 0; i < 4; ++i)
    {
        AddCol(tabBar, GridUnitType::Star, 1);
        ToggleButton btn;
        btn.Content(box_value(titles[i]));
        btn.HorizontalAlignment(HorizontalAlignment::Stretch);
        btn.CornerRadius(CornerRadius{ 6, 6, 6, 6 });
        btn.Click([this, i](auto const&, auto const&) { SelectTab(i); });
        Grid::SetColumn(btn, i);
        tabBar.Children().Append(btn);
        m_tabButtons.push_back(btn);
    }
    shell.Children().Append(tabBar);

    ScrollViewer scroll;
    scroll.HorizontalScrollBarVisibility(ScrollBarVisibility::Disabled);
    scroll.VerticalScrollBarVisibility(ScrollBarVisibility::Auto);
    StackPanel pages;
    pages.Padding(Thickness{ 24, 0, 24, 18 });
    m_tabPanels.push_back(BuildConnectionTab());
    m_tabPanels.push_back(BuildPresetsTab());
    m_tabPanels.push_back(BuildSystemTab());
    m_tabPanels.push_back(BuildTvTab());
    for (auto const& p : m_tabPanels) pages.Children().Append(p);
    scroll.Content(pages);
    Grid::SetRow(scroll, 1);
    shell.Children().Append(scroll);

    m_root.Children().Append(shell);
    m_root.KeyDown([this](auto const&, KeyRoutedEventArgs const& args) {
        if (args.Key() == winrt::Windows::System::VirtualKey::Escape) { Hide(); args.Handled(true); }
    });
    m_window.Content(m_root);
}

StackPanel SettingsWindow::BuildConnectionTab()
{
    StackPanel tab;
    tab.Spacing(14);
    auto secondaryBrush = Application::Current().Resources().Lookup(box_value(L"TextFillColorSecondaryBrush")).as<Brush>();
    auto cardBg = Application::Current().Resources().Lookup(box_value(L"CardBackgroundFillColorDefaultBrush")).as<Brush>();
    auto cardBorder = Application::Current().Resources().Lookup(box_value(L"CardStrokeColorDefaultBrush")).as<Brush>();

    m_monitorModelCombo = ComboBox();
    m_monitorModelCombo.Header(box_value(L"显示器型号（支持自动识别或手动指定）"));
    m_monitorModelCombo.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_monitorModelCombo.Items().Append(box_value(L"自动识别（推荐）"));
    m_monitorModelCombo.Items().Append(box_value(L"Redmi G Pro 27U (2025 款 · 无 Type-C / eARC)"));
    m_monitorModelCombo.Items().Append(box_value(L"Redmi G Pro 27U (2026 款)"));
    m_monitorModelCombo.Items().Append(box_value(L"Redmi G Pro 32U (2026 款)"));
    m_monitorModelCombo.SelectionChanged([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        static constexpr char const* kModelKeys[] = { "auto", "27u_2025", "27u_2026", "32u_2026" };
        int idx = m_monitorModelCombo.SelectedIndex();
        if (idx >= 0 && idx < 4)
        {
            Config::SetMonitorModelOverride(kModelKeys[idx]);
            if (OnReloadSettings) OnReloadSettings();
        }
    });
    tab.Children().Append(m_monitorModelCombo);

    m_detectedModelText = TextBlock();
    m_detectedModelText.Text(L"当前自动识别：检测中...");
    m_detectedModelText.FontSize(12);
    m_detectedModelText.Opacity(0.72);
    m_detectedModelText.TextWrapping(TextWrapping::Wrap);
    m_detectedModelText.Margin({ 0, -8, 0, 2 });
    tab.Children().Append(m_detectedModelText);

    m_mode = ComboBox();
    m_mode.Header(box_value(L"连接方式"));
    m_mode.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_mode.Items().Append(box_value(L"局域网直连（推荐 · 极速低延迟，无需蓝牙，支持完整控制）"));
    m_mode.Items().Append(box_value(L"蓝牙直连 BLE（离线低功耗，显示器断网也可控）"));
    m_mode.Items().Append(box_value(L"纯 ADB 模式（免装伴侣 App，依赖无线 ADB 调试）"));
    tab.Children().Append(m_mode);

    // LAN Direct section
    m_lanSection = StackPanel();
    m_lanSection.Spacing(6);
    Grid lanHeaderRow;
    lanHeaderRow.ColumnSpacing(8);
    AddCol(lanHeaderRow, GridUnitType::Auto, 0);
    AddCol(lanHeaderRow, GridUnitType::Star, 1);

    TextBlock lanTitle;
    lanTitle.Text(L"显示器局域网地址");
    lanTitle.VerticalAlignment(VerticalAlignment::Bottom);
    lanHeaderRow.Children().Append(lanTitle);

    TextBlock lanHint;
    lanHint.Text(L"同局域网直连伴侣 App · 默认端口 27892");
    lanHint.FontSize(12);
    lanHint.Foreground(secondaryBrush);
    lanHint.HorizontalAlignment(HorizontalAlignment::Right);
    lanHint.VerticalAlignment(VerticalAlignment::Bottom);
    Grid::SetColumn(lanHint, 1);
    lanHeaderRow.Children().Append(lanHint);
    m_lanSection.Children().Append(lanHeaderRow);

    Grid lanRow;
    lanRow.ColumnSpacing(8);
    AddCol(lanRow, GridUnitType::Star, 1);
    AddCol(lanRow, GridUnitType::Auto, 0);

    m_lanAddressField = TextBox();
    m_lanAddressField.PlaceholderText(L"例如 192.168.1.100:27892");
    m_lanAddressField.MaxLength(64);
    m_lanAddressField.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_lanAddressField.TextChanged([this](auto const&, auto const&) { ClearError(); });
    lanRow.Children().Append(m_lanAddressField);

    m_discoverLanBtn = Button();
    m_discoverLanBtn.Content(box_value(L"自动发现"));
    m_discoverLanBtn.VerticalAlignment(VerticalAlignment::Center);
    m_discoverLanBtn.Click([this](auto const&, auto const&) { if (OnStartLanDiscovery) OnStartLanDiscovery(); });
    Grid::SetColumn(m_discoverLanBtn, 1);
    lanRow.Children().Append(m_discoverLanBtn);
    m_lanSection.Children().Append(lanRow);

    m_lanScanResultsPanel = StackPanel();
    m_lanScanResultsPanel.Spacing(4);
    m_lanScanResultsPanel.Visibility(Visibility::Collapsed);
    m_lanSection.Children().Append(m_lanScanResultsPanel);
    tab.Children().Append(m_lanSection);

    // BLE hint section (shown only in BLE mode)
    m_bleSection = StackPanel();
    m_bleSection.Spacing(8);
    TextBlock bleHint;
    bleHint.Text(L"显示器安装并开启伴侣 App 的蓝牙服务后，即使关闭显示器 Wi-Fi 也能通过低功耗蓝牙控制全部画质/游戏/灯效与预设。");
    bleHint.FontSize(12); bleHint.TextWrapping(TextWrapping::Wrap); bleHint.Foreground(secondaryBrush);
    m_bleSection.Children().Append(bleHint);
    tab.Children().Append(m_bleSection);

    // Shared Companion Token + Status (shown in both LAN and BLE modes)
    m_companionTokenSection = StackPanel();
    m_companionTokenSection.Spacing(8);
    m_tokenField = PasswordBox();
    m_tokenField.Header(box_value(L"伴侣 App 配对 Token"));
    m_tokenField.PlaceholderText(L"可在显示器端伴侣 App 首页查看，或通过下方一键安装自动同步");
    m_tokenField.MaxLength(113);
    m_tokenField.PasswordChanged([this](auto const&, auto const&) { ClearError(); });
    m_companionTokenSection.Children().Append(m_tokenField);

    Grid statusRow;
    statusRow.ColumnSpacing(10);
    AddCol(statusRow, GridUnitType::Star, 1);
    AddCol(statusRow, GridUnitType::Auto, 0);
    m_bleDetail = TextBlock();
    m_bleDetail.TextWrapping(TextWrapping::Wrap);
    m_bleDetail.VerticalAlignment(VerticalAlignment::Center);
    m_bleDetail.Foreground(secondaryBrush);
    statusRow.Children().Append(m_bleDetail);
    Button reconnectBtn;
    reconnectBtn.Content(box_value(L"应用并重连"));
    reconnectBtn.Click([this](auto const&, auto const&) { SaveConnection(false); });
    Grid::SetColumn(reconnectBtn, 1);
    statusRow.Children().Append(reconnectBtn);
    m_companionTokenSection.Children().Append(statusRow);
    tab.Children().Append(m_companionTokenSection);

    // One-Click ADB Companion App Installer Card (shown in LAN & BLE modes)
    m_installCard = Border();
    m_installCard.Background(cardBg);
    m_installCard.BorderBrush(cardBorder);
    m_installCard.BorderThickness(Thickness{ 1, 1, 1, 1 });
    m_installCard.CornerRadius(CornerRadius{ 8, 8, 8, 8 });
    m_installCard.Padding(Thickness{ 12, 10, 12, 10 });

    StackPanel installBox;
    installBox.Spacing(8);
    TextBlock installTitle;
    installTitle.Text(L"首次使用：通过 ADB 一键安装显示器伴侣 App");
    installTitle.FontSize(13);
    installTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    installBox.Children().Append(installTitle);

    TextBlock installDesc;
    installDesc.Text(L"在显示器「设置 → 关于 → 连续点击产品型号」开启开发者模式并打开「网络 ADB 调试」后，填入显示器 IP 点击一键安装，将自动推送安装伴侣 App、授权权限、生成随机安全 Token 并同步到本机。");
    installDesc.FontSize(12);
    installDesc.TextWrapping(TextWrapping::Wrap);
    installDesc.Foreground(secondaryBrush);
    installBox.Children().Append(installDesc);

    Grid installRow;
    installRow.ColumnSpacing(8);
    AddCol(installRow, GridUnitType::Star, 1);
    AddCol(installRow, GridUnitType::Auto, 0);
    AddCol(installRow, GridUnitType::Auto, 0);

    m_installIpField = TextBox();
    m_installIpField.PlaceholderText(L"显示器 IP（如 192.168.1.100）");
    m_installIpField.MaxLength(64);
    m_installIpField.HorizontalAlignment(HorizontalAlignment::Stretch);
    installRow.Children().Append(m_installIpField);

    m_installScanBtn = Button();
    m_installScanBtn.Content(box_value(L"扫描 ADB"));
    m_installScanBtn.Click([this](auto const&, auto const&) { if (OnStartLanScan) OnStartLanScan(); });
    Grid::SetColumn(m_installScanBtn, 1);
    installRow.Children().Append(m_installScanBtn);

    m_installCompanionBtn = Button();
    m_installCompanionBtn.Content(box_value(L"一键安装 App"));
    m_installCompanionBtn.Style(Application::Current().Resources().Lookup(box_value(L"AccentButtonStyle")).as<Style>());
    m_installCompanionBtn.Click([this](auto const&, auto const&) {
        if (OnInstallCompanion)
            OnInstallCompanion(Config::WideToUtf8(std::wstring(m_installIpField.Text())));
    });
    Grid::SetColumn(m_installCompanionBtn, 2);
    installRow.Children().Append(m_installCompanionBtn);
    installBox.Children().Append(installRow);

    m_installScanResultsPanel = StackPanel();
    m_installScanResultsPanel.Spacing(4);
    m_installScanResultsPanel.Visibility(Visibility::Collapsed);
    installBox.Children().Append(m_installScanResultsPanel);

    m_installStatusText = TextBlock();
    m_installStatusText.FontSize(12);
    m_installStatusText.TextWrapping(TextWrapping::Wrap);
    m_installStatusText.Foreground(secondaryBrush);
    m_installStatusText.Visibility(Visibility::Collapsed);
    installBox.Children().Append(m_installStatusText);

    m_installCard.Child(installBox);
    tab.Children().Append(m_installCard);

    // ADB section
    m_adbSection = StackPanel();
    m_adbSection.Spacing(10);
    Grid addrRow;
    addrRow.ColumnSpacing(8);
    AddCol(addrRow, GridUnitType::Star, 1);
    AddCol(addrRow, GridUnitType::Auto, 0);

    m_addressField = TextBox();
    m_addressField.Header(box_value(L"显示器 ADB 地址"));
    m_addressField.PlaceholderText(L"例如 192.168.1.100:5555");
    m_addressField.MaxLength(64);
    m_addressField.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_addressField.TextChanged([this](auto const&, auto const&) { ClearError(); });
    addrRow.Children().Append(m_addressField);

    m_scanBtn = Button();
    m_scanBtn.Content(box_value(L"扫描局域网"));
    m_scanBtn.VerticalAlignment(VerticalAlignment::Bottom);
    m_scanBtn.Click([this](auto const&, auto const&) { if (OnStartLanScan) OnStartLanScan(); });
    Grid::SetColumn(m_scanBtn, 1);
    addrRow.Children().Append(m_scanBtn);
    m_adbSection.Children().Append(addrRow);

    m_scanResultsPanel = StackPanel();
    m_scanResultsPanel.Spacing(4);
    m_scanResultsPanel.Visibility(Visibility::Collapsed);
    m_adbSection.Children().Append(m_scanResultsPanel);

    TextBlock adbHint;
    adbHint.Text(L"在显示器开启「网络 ADB 调试」，端口默认 5555。首次连接请在显示器遥控器上选「始终允许」。");
    adbHint.FontSize(12); adbHint.TextWrapping(TextWrapping::Wrap); adbHint.Foreground(secondaryBrush);
    m_adbSection.Children().Append(adbHint);
    tab.Children().Append(m_adbSection);

    m_errorInfo = InfoBar();
    m_errorInfo.Severity(InfoBarSeverity::Error);
    m_errorInfo.IsClosable(false);
    m_errorInfo.IsOpen(false);
    m_errorInfo.Visibility(Visibility::Collapsed);
    tab.Children().Append(m_errorInfo);

    StackPanel footerBtns;
    footerBtns.Orientation(Orientation::Horizontal);
    footerBtns.HorizontalAlignment(HorizontalAlignment::Right);
    footerBtns.Spacing(8);
    Button closeBtn;
    closeBtn.Content(box_value(L"关闭"));
    closeBtn.MinWidth(88);
    closeBtn.Click([this](auto const&, auto const&) { Hide(); });
    footerBtns.Children().Append(closeBtn);

    m_saveConnBtn = Button();
    m_saveConnBtn.Content(box_value(L"保存连接设置"));
    m_saveConnBtn.MinWidth(104);
    m_saveConnBtn.Style(Application::Current().Resources().Lookup(box_value(L"AccentButtonStyle")).as<Style>());
    m_saveConnBtn.Click([this](auto const&, auto const&) { SaveConnection(true); });
    footerBtns.Children().Append(m_saveConnBtn);
    tab.Children().Append(footerBtns);

    m_mode.SelectionChanged([this](auto const&, auto const&) { ChangeMode(); });
    m_mode.SelectedIndex(Config::Mode() == Config::ConnectionMode::Bluetooth ? 0 : 1);
    return tab;
}

StackPanel SettingsWindow::BuildPresetsTab()
{
    StackPanel tab;
    tab.Spacing(10);
    auto resources = Application::Current().Resources();
    auto cardBg = resources.Lookup(box_value(L"CardBackgroundFillColorDefaultBrush")).as<Brush>();
    auto cardBorder = resources.Lookup(box_value(L"CardStrokeColorDefaultBrush")).as<Brush>();

    // Compact toolbar container with Spacing(0) so collapsed import/feedback controls leave zero gap
    StackPanel topToolbar;

    // Row 1: Preset management actions
    StackPanel actions;
    actions.Orientation(Orientation::Horizontal);
    actions.Spacing(6);
    auto makeActBtn = [](wchar_t const* text, bool accent = false) {
        Button b;
        b.Content(box_value(text));
        b.FontSize(12);
        b.Padding(Thickness{ 9, 4, 9, 4 });
        if (accent) b.Style(Application::Current().Resources().Lookup(box_value(L"AccentButtonStyle")).as<Style>());
        return b;
    };

    auto snapNewBtn = makeActBtn(L"+ 快照新建", true);
    snapNewBtn.Click([this](auto const&, auto const&) {
        if (OnCapturePreset) OnCapturePreset("新预设");
    });
    actions.Children().Append(snapNewBtn);

    auto updateSlotBtn = makeActBtn(L"覆盖当前槽位");
    updateSlotBtn.Click([this](auto const&, auto const&) {
        if (!m_selectedPresetId.empty() && OnUpdatePresetSlot) OnUpdatePresetSlot(m_selectedPresetId);
    });
    actions.Children().Append(updateSlotBtn);

    auto applyBtn = makeActBtn(L"应用");
    applyBtn.Click([this](auto const&, auto const&) {
        if (!m_selectedPresetId.empty() && OnApplyPreset) OnApplyPreset(m_selectedPresetId);
    });
    actions.Children().Append(applyBtn);

    auto cloneBtn = makeActBtn(L"克隆");
    cloneBtn.Click([this](auto const&, auto const&) {
        if (auto newId = m_store.Clone(m_selectedPresetId))
        {
            m_selectedPresetId = *newId;
            if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
            RebuildPresetList();
        }
    });
    actions.Children().Append(cloneBtn);

    auto upBtn = makeActBtn(L"↑");
    upBtn.Click([this](auto const&, auto const&) {
        if (m_store.MoveUp(m_selectedPresetId))
        {
            if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
            RebuildPresetList();
        }
    });
    actions.Children().Append(upBtn);

    auto dnBtn = makeActBtn(L"↓");
    dnBtn.Click([this](auto const&, auto const&) {
        if (m_store.MoveDown(m_selectedPresetId))
        {
            if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
            RebuildPresetList();
        }
    });
    actions.Children().Append(dnBtn);

    auto delBtn = makeActBtn(L"删除");
    delBtn.Click([this](auto const&, auto const&) {
        if (m_store.Remove(m_selectedPresetId))
        {
            m_selectedPresetId = m_store.Presets().empty() ? "" : m_store.Presets().front().id;
            if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
            RebuildPresetList();
        }
    });
    actions.Children().Append(delBtn);
    topToolbar.Children().Append(actions);

    // Row 2: Share / Import / Export action bar
    StackPanel shareActions;
    shareActions.Orientation(Orientation::Horizontal);
    shareActions.Spacing(6);
    shareActions.Margin(Thickness{ 0, 6, 0, 0 });

    auto copyShareBtn = makeActBtn(L"复制分享码");
    copyShareBtn.Click([this](auto const&, auto const&) { CopySelectedShareCode(); });
    shareActions.Children().Append(copyShareBtn);

    auto importShareBtn = makeActBtn(L"导入分享码");
    importShareBtn.Click([this](auto const&, auto const&) {
        if (!m_shareImportCard) return;
        bool willShow = (m_shareImportCard.Visibility() != Visibility::Visible);
        m_shareImportCard.Visibility(willShow ? Visibility::Visible : Visibility::Collapsed);
        if (willShow && m_shareCodeInput)
        {
            if (m_shareCodeInput.Text().empty())
            {
                if (auto clip = GetClipboardTextW(m_hwnd); clip && ContainsSharePrefixW(*clip))
                    m_shareCodeInput.Text(*clip);
            }
            m_shareCodeInput.Focus(FocusState::Programmatic);
        }
        ResizeToContent();
    });
    shareActions.Children().Append(importShareBtn);

    auto exportFileBtn = makeActBtn(L"导出文件");
    exportFileBtn.Click([this](auto const&, auto const&) { ExportPresetsFile(); });
    shareActions.Children().Append(exportFileBtn);

    auto importFileBtn = makeActBtn(L"导入文件");
    importFileBtn.Click([this](auto const&, auto const&) { ImportPresetsFile(); });
    shareActions.Children().Append(importFileBtn);
    topToolbar.Children().Append(shareActions);

    // Collapsible inline share-code paste card (no ContentDialog / co_await)
    m_shareImportCard = Border();
    m_shareImportCard.CornerRadius(CornerRadius{ 8, 8, 8, 8 });
    m_shareImportCard.Padding(Thickness{ 12, 10, 12, 10 });
    m_shareImportCard.Margin(Thickness{ 0, 8, 0, 0 });
    m_shareImportCard.Background(cardBg);
    m_shareImportCard.BorderBrush(cardBorder);
    m_shareImportCard.BorderThickness(Thickness{ 1, 1, 1, 1 });
    m_shareImportCard.Visibility(Visibility::Collapsed);

    StackPanel shareBody;
    shareBody.Spacing(8);
    TextBlock shareHint;
    shareHint.Text(L"粘贴预设分享码（支持整段评论，也支持一次粘贴多条 GPROU:... 批量导入）");
    shareHint.FontSize(12);
    shareHint.TextWrapping(TextWrapping::Wrap);
    shareBody.Children().Append(shareHint);

    m_shareCodeInput = TextBox();
    m_shareCodeInput.AcceptsReturn(true);
    m_shareCodeInput.TextWrapping(TextWrapping::Wrap);
    m_shareCodeInput.MaxHeight(88);
    m_shareCodeInput.PlaceholderText(L"例如：GPROU:...");
    shareBody.Children().Append(m_shareCodeInput);

    StackPanel shareBtns;
    shareBtns.Orientation(Orientation::Horizontal);
    shareBtns.Spacing(6);
    auto confirmShareBtn = makeActBtn(L"确认导入", true);
    confirmShareBtn.Click([this](auto const&, auto const&) { ImportShareCodeFromInput(); });
    shareBtns.Children().Append(confirmShareBtn);

    auto pasteShareBtn = makeActBtn(L"从剪贴板粘贴");
    pasteShareBtn.Click([this](auto const&, auto const&) {
        if (auto clip = GetClipboardTextW(m_hwnd); clip && !clip->empty())
            m_shareCodeInput.Text(*clip);
        else
            ShowPresetActionFeedback(InfoBarSeverity::Warning, L"剪贴板中没有文本内容。");
    });
    shareBtns.Children().Append(pasteShareBtn);

    auto cancelShareBtn = makeActBtn(L"取消");
    cancelShareBtn.Click([this](auto const&, auto const&) {
        m_shareCodeInput.Text(L"");
        m_shareImportCard.Visibility(Visibility::Collapsed);
        ResizeToContent();
    });
    shareBtns.Children().Append(cancelShareBtn);
    shareBody.Children().Append(shareBtns);
    m_shareImportCard.Child(shareBody);
    topToolbar.Children().Append(m_shareImportCard);

    m_presetActionInfo = InfoBar();
    m_presetActionInfo.IsOpen(false);
    m_presetActionInfo.IsClosable(true);
    m_presetActionInfo.Visibility(Visibility::Collapsed);
    m_presetActionInfo.Margin(Thickness{ 0, 8, 0, 0 });
    m_presetActionInfo.Closed([this](auto const&, auto const&) {
        if (m_presetActionInfo) m_presetActionInfo.Visibility(Visibility::Collapsed);
        if (IsVisible()) ResizeToContent();
    });
    topToolbar.Children().Append(m_presetActionInfo);

    m_modelHintInfo = InfoBar();
    m_modelHintInfo.Severity(InfoBarSeverity::Informational);
    m_modelHintInfo.IsClosable(true);
    m_modelHintInfo.IsOpen(false);
    m_modelHintInfo.Visibility(Visibility::Collapsed);
    m_modelHintInfo.Margin(Thickness{ 0, 8, 0, 0 });
    m_modelHintInfo.Message(L"暂未自动识别到显示器型号，建议连接显示器或在「连接设置」中手动指定型号，以匹配对应菜单与分享码默认表。");
    Button goConnBtn;
    goConnBtn.Content(box_value(L"前往连接设置"));
    goConnBtn.Click([this](auto const&, auto const&) { SelectTab(0); });
    m_modelHintInfo.ActionButton(goConnBtn);
    m_modelHintInfo.Closed([this](auto const&, auto const&) {
        if (m_modelHintInfo) m_modelHintInfo.Visibility(Visibility::Collapsed);
        if (IsVisible()) ResizeToContent();
    });
    topToolbar.Children().Append(m_modelHintInfo);

    tab.Children().Append(topToolbar);

    Border presetListCard;
    presetListCard.CornerRadius(CornerRadius{ 8, 8, 8, 8 });
    presetListCard.Padding(Thickness{ 4, 4, 4, 4 });
    presetListCard.Background(cardBg);
    presetListCard.BorderBrush(cardBorder);
    presetListCard.BorderThickness(Thickness{ 1, 1, 1, 1 });

    m_presetList = ListView();
    m_presetList.MaxHeight(196);
    m_presetList.SelectionMode(ListViewSelectionMode::Single);
    m_presetList.SelectionChanged([this](auto const&, auto const&) {
        if (m_syncingEditor) return;
        int idx = m_presetList.SelectedIndex();
        if (idx >= 0 && idx < static_cast<int>(m_store.Presets().size()))
            LoadPresetIntoEditor(m_store.Presets()[idx].id);
    });
    presetListCard.Child(m_presetList);
    tab.Children().Append(presetListCard);

    // Editor Card
    Border editorCard;
    editorCard.CornerRadius(CornerRadius{ 8, 8, 8, 8 });
    editorCard.Padding(Thickness{ 14, 12, 14, 12 });
    editorCard.Background(Application::Current().Resources().Lookup(box_value(L"CardBackgroundFillColorDefaultBrush")).as<Brush>());

    StackPanel ed;
    ed.Spacing(10);

    Grid nameRow;
    nameRow.ColumnSpacing(10);
    AddCol(nameRow, GridUnitType::Star, 1);
    AddCol(nameRow, GridUnitType::Auto, 0);
    m_presetNameBox = TextBox();
    m_presetNameBox.Header(box_value(L"预设名称"));
    nameRow.Children().Append(m_presetNameBox);
    m_showQuickCheck = CheckBox();
    m_showQuickCheck.Content(box_value(L"在托盘首页显示"));
    m_showQuickCheck.VerticalAlignment(VerticalAlignment::Bottom);
    Grid::SetColumn(m_showQuickCheck, 1);
    nameRow.Children().Append(m_showQuickCheck);
    ed.Children().Append(nameRow);

    // Global Hotkey Row
    Grid hkRow;
    hkRow.ColumnSpacing(8);
    AddCol(hkRow, GridUnitType::Star, 1);
    AddCol(hkRow, GridUnitType::Star, 1);
    m_hkModCombo = ComboBox();
    m_hkModCombo.Header(box_value(L"全局快捷键修饰键"));
    m_hkModCombo.HorizontalAlignment(HorizontalAlignment::Stretch);
    for (auto l : { L"未绑定", L"Ctrl + Alt", L"Ctrl + Shift", L"Alt + Shift", L"Win + Shift" })
        m_hkModCombo.Items().Append(box_value(l));
    hkRow.Children().Append(m_hkModCombo);

    m_hkKeyCombo = ComboBox();
    m_hkKeyCombo.Header(box_value(L"快捷键按键"));
    m_hkKeyCombo.HorizontalAlignment(HorizontalAlignment::Stretch);
    for (auto const& kc : KeyChoices()) m_hkKeyCombo.Items().Append(box_value(KeyChoiceLabel(kc.vk)));
    Grid::SetColumn(m_hkKeyCombo, 1);
    hkRow.Children().Append(m_hkKeyCombo);
    ed.Children().Append(hkRow);

    m_edSystemHdr = ComboBox();
    m_edSystemHdr.Header(box_value(L"切换时联动电脑系统 HDR（跨平台预设项）"));
    m_edSystemHdr.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_edSystemHdr.Items().Append(box_value(L"保持当前系统 HDR 状态不变"));
    m_edSystemHdr.Items().Append(box_value(L"切换时自动关闭系统 HDR（进入 SDR）"));
    m_edSystemHdr.Items().Append(box_value(L"切换时自动开启系统 HDR（进入 HDR）"));
    m_edSystemHdr.SelectedIndex(0);
    ed.Children().Append(m_edSystemHdr);

    // Included Parameter Groups
    TextBlock grpLbl;
    grpLbl.Text(L"切换该预设时包含的参数大项：");
    grpLbl.FontSize(12);
    ed.Children().Append(grpLbl);

    Grid grpGrid;
    grpGrid.ColumnSpacing(6);
    for (int i = 0; i < 3; ++i) AddCol(grpGrid, GridUnitType::Star, 1);
    RowDefinition gr0, gr1;
    gr0.Height(GridLength{ 0, GridUnitType::Auto });
    gr1.Height(GridLength{ 0, GridUnitType::Auto });
    grpGrid.RowDefinitions().Append(gr0);
    grpGrid.RowDefinitions().Append(gr1);

    auto makeChk = [this](wchar_t const* text) {
        CheckBox c;
        c.Content(box_value(text));
        c.Checked([this](auto const&, auto const&) {
            if (!m_syncingEditor) UpdatePresetSectionVisibility();
        });
        c.Unchecked([this](auto const&, auto const&) {
            if (!m_syncingEditor) UpdatePresetSectionVisibility();
        });
        return c;
    };
    m_optPicture = makeChk(L"画面参数");   Grid::SetRow(m_optPicture, 0); Grid::SetColumn(m_optPicture, 0); grpGrid.Children().Append(m_optPicture);
    m_optSync    = makeChk(L"320Hz/同步"); Grid::SetRow(m_optSync,    0); Grid::SetColumn(m_optSync,    1); grpGrid.Children().Append(m_optSync);
    m_optGame    = makeChk(L"游戏工具");   Grid::SetRow(m_optGame,    0); Grid::SetColumn(m_optGame,    2); grpGrid.Children().Append(m_optGame);
    m_optLight   = makeChk(L"屏幕灯");     Grid::SetRow(m_optLight,   1); Grid::SetColumn(m_optLight,   0); grpGrid.Children().Append(m_optLight);
    m_optAudio   = makeChk(L"音频设置");   Grid::SetRow(m_optAudio,   1); Grid::SetColumn(m_optAudio,   1); grpGrid.Children().Append(m_optAudio);
    m_optSource  = makeChk(L"信号源");     Grid::SetRow(m_optSource,  1); Grid::SetColumn(m_optSource,  2); grpGrid.Children().Append(m_optSource);
    ed.Children().Append(grpGrid);

    m_emptyOptHint = TextBlock();
    m_emptyOptHint.Text(L"未勾选任何参数大项，勾选上方大项后将在此展开对应详细参数。");
    m_emptyOptHint.FontSize(12);
    m_emptyOptHint.Opacity(0.7);
    m_emptyOptHint.TextWrapping(TextWrapping::Wrap);
    m_emptyOptHint.Visibility(Visibility::Collapsed);
    ed.Children().Append(m_emptyOptHint);

    auto makeSectionCard = [](wchar_t const* title, StackPanel& outBody) {
        Border card;
        card.CornerRadius(CornerRadius{ 6, 6, 6, 6 });
        card.Padding(Thickness{ 12, 10, 12, 10 });
        card.Background(Application::Current().Resources().Lookup(box_value(L"CardBackgroundFillColorSecondaryBrush")).as<Brush>());
        card.Visibility(Visibility::Collapsed);

        outBody = StackPanel();
        outBody.Spacing(8);
        TextBlock hdr;
        hdr.Text(title);
        hdr.FontSize(13);
        hdr.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        outBody.Children().Append(hdr);
        card.Child(outBody);
        return card;
    };

    auto makeCombo = [](wchar_t const* h, std::vector<std::wstring> const& items) {
        ComboBox cb; cb.Header(box_value(h)); cb.HorizontalAlignment(HorizontalAlignment::Stretch);
        for (auto const& s : items) cb.Items().Append(box_value(s));
        return cb;
    };
    auto makeToggle = [](wchar_t const* h) {
        ToggleSwitch ts; ts.Header(box_value(h));
        ts.OnContent(box_value(L"开")); ts.OffContent(box_value(L"关"));
        return ts;
    };
    auto makeSliderRow = [](wchar_t const* label, int minVal, int maxVal, int defVal, Slider& outSlider, TextBlock& outText) {
        Grid row; row.ColumnSpacing(8);
        AddCol(row, GridUnitType::Pixel, 64);
        AddCol(row, GridUnitType::Star, 1);
        AddCol(row, GridUnitType::Pixel, 32);
        TextBlock lbl; lbl.Text(label); lbl.FontSize(12); lbl.VerticalAlignment(VerticalAlignment::Center);
        row.Children().Append(lbl);
        outSlider = Slider(); outSlider.Minimum(minVal); outSlider.Maximum(maxVal); outSlider.StepFrequency(1); outSlider.Value(defVal);
        outSlider.IsThumbToolTipEnabled(false); outSlider.VerticalAlignment(VerticalAlignment::Center);
        outText = TextBlock(); outText.Text(std::to_wstring(defVal)); outText.FontSize(12);
        outText.TextAlignment(TextAlignment::Right); outText.VerticalAlignment(VerticalAlignment::Center);
        outSlider.ValueChanged([txt = outText](auto const&, RangeBaseValueChangedEventArgs const& a) {
            txt.Text(std::to_wstring(static_cast<int>(std::lround(a.NewValue()))));
        });
        Grid::SetColumn(outSlider, 1); row.Children().Append(outSlider);
        Grid::SetColumn(outText, 2); row.Children().Append(outText);
        return row;
    };

    // 1. Picture Parameters Section
    StackPanel picBody{ nullptr };
    m_secPicture = makeSectionCard(L"画面参数（SDR / HDR 独立槽位）", picBody);

    Grid slotBar;
    slotBar.ColumnSpacing(8);
    AddCol(slotBar, GridUnitType::Star, 1);
    AddCol(slotBar, GridUnitType::Star, 1);
    m_slotSdrBtn = ToggleButton();
    m_slotSdrBtn.Content(box_value(L"编辑 SDR 画面槽位"));
    m_slotSdrBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_slotSdrBtn.Click([this](auto const&, auto const&) {
        if (!m_editingHdrSlot) { m_slotSdrBtn.IsChecked(true); return; }
        SaveSlotFieldsFromEditor(true);
        m_editingHdrSlot = false;
        LoadSlotFieldsToEditor(false);
    });
    slotBar.Children().Append(m_slotSdrBtn);

    m_slotHdrBtn = ToggleButton();
    m_slotHdrBtn.Content(box_value(L"编辑 HDR 画面槽位"));
    m_slotHdrBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_slotHdrBtn.Click([this](auto const&, auto const&) {
        if (m_editingHdrSlot) { m_slotHdrBtn.IsChecked(true); return; }
        SaveSlotFieldsFromEditor(false);
        m_editingHdrSlot = true;
        LoadSlotFieldsToEditor(true);
    });
    Grid::SetColumn(m_slotHdrBtn, 1);
    slotBar.Children().Append(m_slotHdrBtn);
    picBody.Children().Append(slotBar);

    Grid pRow1; pRow1.ColumnSpacing(8); AddCol(pRow1, GridUnitType::Star, 1); AddCol(pRow1, GridUnitType::Star, 1);
    m_edPicMode = makeCombo(L"画面模式", { L"标准", L"游戏", L"电影" });
    m_edLocalDimming = makeCombo(L"精密控光", { L"关", L"低", L"中", L"高" });
    pRow1.Children().Append(m_edPicMode);
    Grid::SetColumn(m_edLocalDimming, 1); pRow1.Children().Append(m_edLocalDimming);
    picBody.Children().Append(pRow1);

    Grid pRow2; pRow2.ColumnSpacing(8); AddCol(pRow2, GridUnitType::Star, 1); AddCol(pRow2, GridUnitType::Star, 1);
    m_edColorTemp = makeCombo(L"色温", { L"冷色", L"标准", L"暖色", L"原色", L"自定义" });
    m_edColorTemp.SelectionChanged([this](auto const&, auto const&) {
        if (m_edRgbSection)
            m_edRgbSection.Visibility(m_edColorTemp.SelectedIndex() == 4 ? Visibility::Visible : Visibility::Collapsed);
    });
    m_edGamut = makeCombo(L"色域", { L"自动", L"sRGB", L"DCI-P3", L"AdobeRGB", L"BT2020", L"BT709" });
    pRow2.Children().Append(m_edColorTemp);
    Grid::SetColumn(m_edGamut, 1); pRow2.Children().Append(m_edGamut);
    picBody.Children().Append(pRow2);

    m_edRgbSection = StackPanel();
    m_edRgbSection.Spacing(6);
    m_edRgbSection.Visibility(Visibility::Collapsed);
    auto addGain = [&](wchar_t const* title, Slider& s, TextBox& box) {
        Grid row;
        row.ColumnSpacing(8);
        AddCol(row, GridUnitType::Pixel, 56);
        AddCol(row, GridUnitType::Star, 1);
        AddCol(row, GridUnitType::Pixel, 52);

        TextBlock lbl;
        lbl.Text(title);
        lbl.FontSize(12);
        lbl.Opacity(0.75);
        lbl.VerticalAlignment(VerticalAlignment::Center);
        row.Children().Append(lbl);

        s = Slider();
        s.Minimum(524); s.Maximum(1524); s.StepFrequency(1); s.Value(1024);
        s.VerticalAlignment(VerticalAlignment::Center);
        Grid::SetColumn(s, 1);
        row.Children().Append(s);

        box = TextBox();
        box.Text(L"1024");
        box.FontSize(12);
        box.MaxLength(4);
        box.MinWidth(0);
        box.TextAlignment(TextAlignment::Center);
        box.Padding(ThicknessHelper::FromLengths(4, 4, 4, 4));
        box.MinHeight(28);
        box.VerticalAlignment(VerticalAlignment::Center);
        box.Loaded([box](auto const&, auto const&) {
            HideTextBoxDeleteButton(box);
        });
        box.BeforeTextChanging([](TextBox const&, TextBoxBeforeTextChangingEventArgs const& e) {
            for (wchar_t ch : e.NewText())
            {
                if (ch < L'0' || ch > L'9')
                {
                    e.Cancel(true);
                    return;
                }
            }
        });
        Grid::SetColumn(box, 2);
        row.Children().Append(box);

        auto commitBox = [s, box]() {
            int cur = std::clamp(static_cast<int>(std::lround(s.Value())), 524, 1524);
            try {
                std::wstring raw(box.Text());
                size_t idx = 0;
                int parsed = std::stoi(raw, &idx);
                if (idx == raw.size()) {
                    cur = std::clamp(parsed, 524, 1524);
                }
            } catch (...) {}
            auto normalized = std::to_wstring(cur);
            if (box.Text() != normalized) box.Text(normalized);
            if (static_cast<int>(std::lround(s.Value())) != cur) s.Value(cur);
        };

        s.ValueChanged([box](auto const&, auto const& e) {
            int v = std::clamp(static_cast<int>(std::lround(e.NewValue())), 524, 1524);
            if (box.FocusState() == FocusState::Unfocused) {
                auto txt = std::to_wstring(v);
                if (box.Text() != txt) box.Text(txt);
            }
        });
        box.LostFocus([commitBox](auto const&, auto const&) { commitBox(); });
        box.KeyDown([commitBox](auto const&, auto const& e) {
            if (e.Key() == winrt::Windows::System::VirtualKey::Enter) {
                commitBox();
                e.Handled(true);
            }
        });

        m_edRgbSection.Children().Append(row);
    };
    addGain(L"红增益", m_edRedGain, m_edRedGainBox);
    addGain(L"绿增益", m_edGreenGain, m_edGreenGainBox);
    addGain(L"蓝增益", m_edBlueGain, m_edBlueGainBox);
    picBody.Children().Append(m_edRgbSection);

    Grid pRow3; pRow3.ColumnSpacing(8); AddCol(pRow3, GridUnitType::Star, 1); AddCol(pRow3, GridUnitType::Star, 1);
    m_edResponse = makeCombo(L"灰阶响应", { L"普通", L"快速", L"高速" });
    m_edMemc = makeCombo(L"运动补偿", { L"关", L"低", L"中", L"高" });
    pRow3.Children().Append(m_edResponse);
    Grid::SetColumn(m_edMemc, 1); pRow3.Children().Append(m_edMemc);
    picBody.Children().Append(pRow3);

    m_edHdrTone = makeCombo(L"HDR 色调映射（仅 HDR 槽位生效）", { L"HGIG", L"层次", L"动态", L"明亮" });
    m_edHdrTone.Visibility(Visibility::Collapsed);
    picBody.Children().Append(m_edHdrTone);

    Grid pSwRow; pSwRow.ColumnSpacing(8); AddCol(pSwRow, GridUnitType::Star, 1); AddCol(pSwRow, GridUnitType::Star, 1);
    m_edLightSensor = makeToggle(L"自动光感");
    m_edDynDef = makeToggle(L"动态清晰度");
    pSwRow.Children().Append(m_edLightSensor);
    Grid::SetColumn(m_edDynDef, 1); pSwRow.Children().Append(m_edDynDef);
    picBody.Children().Append(pSwRow);

    picBody.Children().Append(makeSliderRow(L"亮度", 1, 100, 50, m_edBacklight, m_edBacklightText));

    Expander fineExp;
    fineExp.Header(box_value(L"画面微调（黑色级别 / 对比度 / 饱和度 / 色调 / 锐度）"));
    fineExp.HorizontalAlignment(HorizontalAlignment::Stretch);
    fineExp.HorizontalContentAlignment(HorizontalAlignment::Stretch);
    StackPanel fineBody; fineBody.Spacing(6);
    fineBody.Children().Append(makeSliderRow(L"黑色级别", 0, 100, 50, m_edBlackLevel, m_edBlackLevelText));
    fineBody.Children().Append(makeSliderRow(L"对比度",   0, 100, 50, m_edContrast,   m_edContrastText));
    fineBody.Children().Append(makeSliderRow(L"饱和度",   0, 100, 50, m_edSaturation, m_edSaturationText));
    fineBody.Children().Append(makeSliderRow(L"色调",     0, 100, 50, m_edHue,        m_edHueText));
    fineBody.Children().Append(makeSliderRow(L"锐度",     0, 100, 50, m_edSharpness,  m_edSharpnessText));
    fineExp.Content(fineBody);
    picBody.Children().Append(fineExp);
    ed.Children().Append(m_secPicture);

    // 2. Display Sync (320Hz / FreeSync Pro) Section
    StackPanel syncBody{ nullptr };
    m_secSync = makeSectionCard(L"320Hz / 刷新同步", syncBody);
    Grid syncRow; syncRow.ColumnSpacing(8);
    AddCol(syncRow, GridUnitType::Star, 1); AddCol(syncRow, GridUnitType::Star, 1);
    m_edMode320 = makeToggle(L"320Hz 竞技模式");
    m_edFreesync = makeToggle(L"FreeSync Pro");
    syncRow.Children().Append(m_edMode320);
    Grid::SetColumn(m_edFreesync, 1); syncRow.Children().Append(m_edFreesync);
    syncBody.Children().Append(syncRow);
    ed.Children().Append(m_secSync);

    // 3. Game Tools Section
    StackPanel gameBody{ nullptr };
    m_secGame = makeSectionCard(L"游戏工具", gameBody);

    Grid gRow1; gRow1.ColumnSpacing(8); AddCol(gRow1, GridUnitType::Star, 1); AddCol(gRow1, GridUnitType::Star, 1);
    m_edCrosshair = makeCombo(L"游戏准星", { L"关", L"准星 1", L"准星 2", L"准星 3", L"准星 4", L"准星 5" });
    m_edDynCrosshair = makeToggle(L"动态准星");
    gRow1.Children().Append(m_edCrosshair);
    Grid::SetColumn(m_edDynCrosshair, 1); gRow1.Children().Append(m_edDynCrosshair);
    gameBody.Children().Append(gRow1);

    Grid gRow2; gRow2.ColumnSpacing(8); AddCol(gRow2, GridUnitType::Star, 1); AddCol(gRow2, GridUnitType::Star, 1);
    m_edSniperScope = makeCombo(L"狙击镜", { L"关", L"1.1x", L"1.3x", L"1.5x", L"1.7x", L"2.0x" });
    m_edSniperNight = makeToggle(L"狙击夜视");
    gRow2.Children().Append(m_edSniperScope);
    Grid::SetColumn(m_edSniperNight, 1); gRow2.Children().Append(m_edSniperNight);
    gameBody.Children().Append(gRow2);

    Grid gRow3; gRow3.ColumnSpacing(8); AddCol(gRow3, GridUnitType::Star, 1); AddCol(gRow3, GridUnitType::Star, 1);
    m_edFpsCounter = makeCombo(L"FPS 计数器", { L"关", L"刷新率", L"柱状图" });
    m_edFpsLegacy = makeToggle(L"FPS 帧率显示");
    m_edFpsLegacy.Visibility(Visibility::Collapsed);
    m_edGameTimer = makeCombo(L"游戏定时器", { L"关", L"1 分钟", L"5 分钟", L"30 分钟", L"60 分钟" });
    gRow3.Children().Append(m_edFpsCounter);
    gRow3.Children().Append(m_edFpsLegacy);
    Grid::SetColumn(m_edGameTimer, 1); gRow3.Children().Append(m_edGameTimer);
    gameBody.Children().Append(gRow3);

    m_edGameExtraRow = Grid();
    m_edGameExtraRow.ColumnSpacing(8);
    AddCol(m_edGameExtraRow, GridUnitType::Star, 1);
    AddCol(m_edGameExtraRow, GridUnitType::Star, 1);
    m_edBlackStretch = makeCombo(L"暗场增强 Pro", { L"关闭", L"低", L"中", L"高" });
    m_edStopwatch = makeToggle(L"屏幕秒表");
    m_edGameExtraRow.Children().Append(m_edBlackStretch);
    Grid::SetColumn(m_edStopwatch, 1); m_edGameExtraRow.Children().Append(m_edStopwatch);
    gameBody.Children().Append(m_edGameExtraRow);
    ed.Children().Append(m_secGame);

    // 4. Screen Light (26/32U) & Back RGB Atmosphere Light (25-model 27U) Section
    StackPanel lightBody{ nullptr };
    m_secLight = makeSectionCard(L"屏幕炫彩灯", lightBody);
    m_secLightHeader = lightBody.Children().GetAt(0).as<TextBlock>();

    m_edScreenLightPanel = StackPanel();
    m_edScreenLightPanel.Spacing(8);
    m_edLightMode = makeCombo(L"灯效模式", { L"照明", L"氛围", L"纯色", L"七彩", L"关" });
    m_edLightMode.SelectionChanged([this](auto const&, auto const&) {
        if (!m_syncingEditor)
        {
            UpdateEditorLightModeVisibility();
            if (m_appWindow && m_appWindow.IsVisible()) ResizeToContent();
        }
    });
    m_edScreenLightPanel.Children().Append(m_edLightMode);
    m_edLightBrightRow = makeSliderRow(L"灯效亮度", 1, 15, 10, m_edLightBright, m_edLightBrightText);
    m_edScreenLightPanel.Children().Append(m_edLightBrightRow);
    m_edLightTemp = makeCombo(L"照明色温", { L"暖光", L"标准", L"冷白" });
    m_edLightColor = makeCombo(L"纯色预设", { L"青", L"橙", L"绿", L"黄", L"红" });
    m_edScreenLightPanel.Children().Append(m_edLightTemp);
    m_edScreenLightPanel.Children().Append(m_edLightColor);
    lightBody.Children().Append(m_edScreenLightPanel);

    m_edBackLightPanel = StackPanel();
    m_edBackLightPanel.Spacing(8);
    m_edBackLightPanel.Visibility(Visibility::Collapsed);
    m_edBackLightMode = makeCombo(L"灯效模式", { L"关", L"常亮", L"呼吸", L"七彩梦境", L"七彩跑马灯", L"屏幕同色" });
    m_edBackLightMode.SelectionChanged([this](auto const&, auto const&) {
        if (!m_syncingEditor)
        {
            UpdateEditorLightModeVisibility();
            if (m_appWindow && m_appWindow.IsVisible()) ResizeToContent();
        }
    });
    m_edBackLightColor = makeCombo(L"预设颜色（12 色）", { L"深蓝", L"天蓝", L"青色", L"绿色", L"浅黄", L"黄色", L"橙黄", L"橙红", L"红色", L"玫红", L"粉紫", L"紫色" });
    m_edBackLightPanel.Children().Append(m_edBackLightMode);
    m_edBackLightPanel.Children().Append(m_edBackLightColor);
    lightBody.Children().Append(m_edBackLightPanel);
    ed.Children().Append(m_secLight);

    // 5. Audio Section
    StackPanel audioBody{ nullptr };
    m_secAudio = makeSectionCard(L"音频设置", audioBody);
    m_edSoundOutput = makeCombo(L"声音输出设备", { L"扬声器", L"HDMI eARC", L"耳机孔" });
    audioBody.Children().Append(m_edSoundOutput);
    audioBody.Children().Append(makeSliderRow(L"音量", 0, 100, 20, m_edVolume, m_edVolumeText));
    m_edMuted = makeToggle(L"静音");
    audioBody.Children().Append(m_edMuted);
    ed.Children().Append(m_secAudio);

    // 6. Input Source Section
    StackPanel sourceBody{ nullptr };
    m_secSource = makeSectionCard(L"信号源", sourceBody);
    m_edSource = makeCombo(L"目标信号源", { L"DP", L"HDMI 1", L"HDMI 2", L"USB-C" });
    sourceBody.Children().Append(m_edSource);
    ed.Children().Append(m_secSource);

    m_presetInfo = InfoBar();
    m_presetInfo.Severity(InfoBarSeverity::Success);
    m_presetInfo.IsOpen(false);
    m_presetInfo.Visibility(Visibility::Collapsed);
    m_presetInfo.Closed([this](auto const&, auto const&) {
        if (m_presetInfo) m_presetInfo.Visibility(Visibility::Collapsed);
        if (IsVisible()) ResizeToContent();
    });
    ed.Children().Append(m_presetInfo);

    Button savePresetBtn;
    savePresetBtn.Content(box_value(L"保存预设修改并注册快捷键"));
    savePresetBtn.HorizontalAlignment(HorizontalAlignment::Right);
    savePresetBtn.Style(Application::Current().Resources().Lookup(box_value(L"AccentButtonStyle")).as<Style>());
    savePresetBtn.Click([this](auto const&, auto const&) { SaveEditorToPreset(); });
    ed.Children().Append(savePresetBtn);

    editorCard.Child(ed);
    tab.Children().Append(editorCard);
    return tab;
}

StackPanel SettingsWindow::BuildSystemTab()
{
    StackPanel tab;
    tab.Spacing(12);
    auto resources = Application::Current().Resources();
    auto secondaryBrush = resources.Lookup(box_value(L"TextFillColorSecondaryBrush")).as<Brush>();
    auto cardBg = resources.Lookup(box_value(L"CardBackgroundFillColorDefaultBrush")).as<Brush>();
    auto cardBorder = resources.Lookup(box_value(L"CardStrokeColorDefaultBrush")).as<Brush>();

    auto makeCard = [&](wchar_t const* title, StackPanel& outBody) {
        Border card;
        card.Background(cardBg);
        card.BorderBrush(cardBorder);
        card.BorderThickness(Thickness{ 1, 1, 1, 1 });
        card.CornerRadius(CornerRadius{ 8, 8, 8, 8 });
        card.Padding(Thickness{ 14, 12, 14, 12 });

        StackPanel body;
        body.Spacing(10);
        TextBlock hdr;
        hdr.Text(title);
        hdr.FontSize(13);
        hdr.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
        body.Children().Append(hdr);

        card.Child(body);
        outBody = body;
        return card;
    };

    auto makeSwitchRow = [](wchar_t const* label, ToggleSwitch& outSwitch, TextBlock* outTitle = nullptr, TextBlock* subHint = nullptr) {
        Grid row;
        row.ColumnSpacing(12);
        AddCol(row, GridUnitType::Star, 1);
        AddCol(row, GridUnitType::Auto, 0);

        TextBlock titleBlock;
        titleBlock.Text(label);
        titleBlock.FontSize(14);
        titleBlock.TextWrapping(TextWrapping::Wrap);
        if (outTitle) *outTitle = titleBlock;

        if (subHint != nullptr)
        {
            StackPanel textCol;
            textCol.Spacing(2);
            textCol.VerticalAlignment(VerticalAlignment::Center);
            textCol.Children().Append(titleBlock);
            textCol.Children().Append(*subHint);
            row.Children().Append(textCol);
        }
        else
        {
            titleBlock.VerticalAlignment(VerticalAlignment::Center);
            row.Children().Append(titleBlock);
        }

        outSwitch = ToggleSwitch();
        outSwitch.OnContent(box_value(L"开启"));
        outSwitch.OffContent(box_value(L"关闭"));
        outSwitch.MinWidth(0);
        outSwitch.Padding(Thickness{ 0, 0, 0, 0 });
        outSwitch.HorizontalAlignment(HorizontalAlignment::Right);
        outSwitch.VerticalAlignment(VerticalAlignment::Center);
        Grid::SetColumn(outSwitch, 1);
        row.Children().Append(outSwitch);
        return row;
    };

    // Card 1: Monitor Link
    StackPanel linkBody{ nullptr };
    tab.Children().Append(makeCard(L"显示器联动", linkBody));

    m_hdrDisplayCombo = ComboBox();
    m_hdrDisplayCombo.Header(box_value(L"HDR 检测目标显示器"));
    m_hdrDisplayCombo.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_hdrDisplayCombo.SelectionChanged([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        int idx = m_hdrDisplayCombo.SelectedIndex();
        if (idx <= 0) Config::SetHdrTargetDisplayId(L"");
        else if (idx - 1 < static_cast<int>(m_displays.size()))
            Config::SetHdrTargetDisplayId(m_displays[idx - 1].deviceId);
        if (OnReloadSettings) OnReloadSettings();
    });
    linkBody.Children().Append(m_hdrDisplayCombo);

    linkBody.Children().Append(makeSwitchRow(L"Windows 切换 SDR / HDR 时自动应用当前预设对应槽位", m_hdrAutoPresetSwitch));
    m_hdrAutoPresetSwitch.Toggled([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        Config::SetHdrAutoFollowPreset(m_hdrAutoPresetSwitch.IsOn());
        if (OnReloadSettings) OnReloadSettings();
    });

    m_volumeKeyModeCombo = ComboBox();
    m_volumeKeyModeCombo.Header(box_value(L"键盘音量键控制模式"));
    m_volumeKeyModeCombo.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_volumeKeyModeCombo.Items().Append(box_value(L"关闭（仅控制系统音量）"));
    m_volumeKeyModeCombo.Items().Append(box_value(L"直接控制显示器（按住 Alt 临时调系统音量）"));
    m_volumeKeyModeCombo.Items().Append(box_value(L"按住 Alt 控制显示器（直接按正常调系统音量）"));
    m_volumeKeyModeCombo.SelectionChanged([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        int mode = std::clamp(m_volumeKeyModeCombo.SelectedIndex(), 0, 2);
        if (OnCaptureChanged && OnCaptureChanged(mode))
            Config::SetVolumeKeyCaptureMode(mode);
        else
        {
            m_syncingSystem = true;
            m_volumeKeyModeCombo.SelectedIndex(Config::VolumeKeyCaptureMode());
            m_syncingSystem = false;
        }
    });
    linkBody.Children().Append(m_volumeKeyModeCombo);

    m_systemBrightnessHintText = TextBlock();
    m_systemBrightnessHintText.FontSize(12);
    m_systemBrightnessHintText.Foreground(secondaryBrush);
    m_systemBrightnessHintText.TextWrapping(TextWrapping::Wrap);
    linkBody.Children().Append(makeSwitchRow(
        L"联动 Windows 系统亮度滑块（同步调节显示器背光）",
        m_syncSystemBrightnessSwitch,
        &m_systemBrightnessTitle,
        &m_systemBrightnessHintText));
    m_syncSystemBrightnessSwitch.Toggled([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        Config::SetSyncSystemBrightness(m_syncSystemBrightnessSwitch.IsOn());
        if (OnReloadSettings) OnReloadSettings();
    });

    // Card 2: App & System
    StackPanel sysBody{ nullptr };
    tab.Children().Append(makeCard(L"应用与系统", sysBody));

    sysBody.Children().Append(makeSwitchRow(L"开机自启动并最小化到系统托盘", m_startupSwitch));
    m_startupSwitch.Toggled([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        Startup::SetEnabled(m_startupSwitch.IsOn());
    });

    sysBody.Children().Append(makeSwitchRow(L"启动时自动检查新版本（仅正式版）", m_autoUpdateSwitch));
    m_autoUpdateSwitch.Toggled([this](auto const&, auto const&) {
        if (m_syncingSystem) return;
        Config::SetAutoCheckUpdates(m_autoUpdateSwitch.IsOn());
    });

    Border divider;
    divider.Height(1);
    divider.Background(cardBorder);
    divider.Margin(Thickness{ 0, 2, 0, 2 });
    sysBody.Children().Append(divider);

    Grid bottomRow;
    bottomRow.ColumnSpacing(10);
    AddCol(bottomRow, GridUnitType::Star, 1);
    AddCol(bottomRow, GridUnitType::Auto, 0);

    StackPanel verCol;
    verCol.Spacing(2);
    verCol.VerticalAlignment(VerticalAlignment::Center);

    m_versionText = TextBlock();
    m_versionText.Text(hstring(L"当前版本 v" + Config::Utf8ToWide(GPRO_APP_VERSION)));
    m_versionText.FontSize(13);
    verCol.Children().Append(m_versionText);

    m_updateStatusText = TextBlock();
    m_updateStatusText.FontSize(12);
    m_updateStatusText.Foreground(secondaryBrush);
    m_updateStatusText.TextWrapping(TextWrapping::Wrap);
    m_updateStatusText.Visibility(Visibility::Collapsed);
    verCol.Children().Append(m_updateStatusText);
    bottomRow.Children().Append(verCol);

    StackPanel btnRow;
    btnRow.Orientation(Orientation::Horizontal);
    btnRow.Spacing(8);
    btnRow.VerticalAlignment(VerticalAlignment::Center);

    m_checkUpdateBtn = Button();
    m_checkUpdateBtn.Content(box_value(L"检查更新"));
    m_checkUpdateBtn.Click([this](auto const&, auto const&) {
        if (OnCheckForUpdates) OnCheckForUpdates();
    });
    btnRow.Children().Append(m_checkUpdateBtn);

    m_downloadUpdateBtn = Button();
    m_downloadUpdateBtn.Content(box_value(L"前往下载"));
    m_downloadUpdateBtn.Visibility(Visibility::Collapsed);
    m_downloadUpdateBtn.Click([this](auto const&, auto const&) {
        std::wstring url = m_lastSnapshot.updateUrl[0] ? std::wstring(m_lastSnapshot.updateUrl)
                                                       : L"https://github.com/lingjiameng/MiMonitorTool/releases";
        ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    });
    btnRow.Children().Append(m_downloadUpdateBtn);

    Button openLogsBtn;
    openLogsBtn.Content(box_value(L"打开日志"));
    openLogsBtn.Click([](auto const&, auto const&) {
        ShellExecuteW(nullptr, L"open", Log::DirectoryPath().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    });
    btnRow.Children().Append(openLogsBtn);

    Grid::SetColumn(btnRow, 1);
    bottomRow.Children().Append(btnRow);
    sysBody.Children().Append(bottomRow);

    return tab;
}

StackPanel SettingsWindow::BuildTvTab()
{
    StackPanel tab;
    tab.Spacing(10);
    auto resources = Application::Current().Resources();
    auto secondaryBrush = resources.Lookup(box_value(L"TextFillColorSecondaryBrush")).as<Brush>();
    auto cardBg = resources.Lookup(box_value(L"CardBackgroundFillColorDefaultBrush")).as<Brush>();
    auto cardSecondaryBg = resources.Lookup(box_value(L"CardBackgroundFillColorSecondaryBrush")).as<Brush>();
    auto cardBorder = resources.Lookup(box_value(L"CardStrokeColorDefaultBrush")).as<Brush>();
    auto accentBtnStyle = resources.Lookup(box_value(L"AccentButtonStyle")).as<Style>();

    // 1. Shared ADB Target Strip (compact single row + in-place status underneath)
    Border adbCard;
    adbCard.Background(cardBg);
    adbCard.BorderBrush(cardBorder);
    adbCard.BorderThickness(Thickness{ 1, 1, 1, 1 });
    adbCard.CornerRadius(CornerRadius{ 8, 8, 8, 8 });
    adbCard.Padding(Thickness{ 12, 9, 12, 9 });

    StackPanel adbBox;
    adbBox.Spacing(6);

    Grid adbRow;
    adbRow.ColumnSpacing(8);
    AddCol(adbRow, GridUnitType::Auto, 0);
    AddCol(adbRow, GridUnitType::Star, 1);
    AddCol(adbRow, GridUnitType::Auto, 0);

    TextBlock adbLbl;
    adbLbl.Text(L"TV ADB 目标");
    adbLbl.FontSize(12);
    adbLbl.Foreground(secondaryBrush);
    adbLbl.VerticalAlignment(VerticalAlignment::Center);
    adbRow.Children().Append(adbLbl);

    m_tvAdbAddressField = TextBox();
    m_tvAdbAddressField.PlaceholderText(L"显示器 IP（如 192.168.1.100:5555）");
    m_tvAdbAddressField.MaxLength(64);
    m_tvAdbAddressField.HorizontalAlignment(HorizontalAlignment::Stretch);
    Grid::SetColumn(m_tvAdbAddressField, 1);
    adbRow.Children().Append(m_tvAdbAddressField);

    m_tvProbeBtn = Button();
    m_tvProbeBtn.Content(box_value(L"检测"));
    m_tvProbeBtn.Click([this](auto const&, auto const&) { ProbeTvAdbAnd4kState(); });
    Grid::SetColumn(m_tvProbeBtn, 2);
    adbRow.Children().Append(m_tvProbeBtn);
    adbBox.Children().Append(adbRow);

    m_tvAdbStatusText = TextBlock();
    m_tvAdbStatusText.FontSize(12);
    m_tvAdbStatusText.TextWrapping(TextWrapping::Wrap);
    m_tvAdbStatusText.Foreground(secondaryBrush);
    m_tvAdbStatusText.Visibility(Visibility::Collapsed);
    adbBox.Children().Append(m_tvAdbStatusText);

    adbCard.Child(adbBox);
    tab.Children().Append(adbCard);

    // 2. Maintenance Card: 4K UI Mode
    Border maintCard;
    maintCard.Background(cardBg);
    maintCard.BorderBrush(cardBorder);
    maintCard.BorderThickness(Thickness{ 1, 1, 1, 1 });
    maintCard.CornerRadius(CornerRadius{ 8, 8, 8, 8 });
    maintCard.Padding(Thickness{ 12, 10, 12, 10 });

    StackPanel maintBody;
    maintBody.Spacing(10);

    Grid maintHeader;
    AddCol(maintHeader, GridUnitType::Star, 1);
    AddCol(maintHeader, GridUnitType::Auto, 0);

    TextBlock maintTitle;
    maintTitle.Text(L"系统与维护（ADB 一次性操作）");
    maintTitle.FontSize(13);
    maintTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    maintHeader.Children().Append(maintTitle);

    TextBlock maintTag;
    maintTag.Text(L"仅影响内置 TV 系统");
    maintTag.FontSize(12);
    maintTag.Foreground(secondaryBrush);
    maintTag.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(maintTag, 1);
    maintHeader.Children().Append(maintTag);
    maintBody.Children().Append(maintHeader);

    // Section A: 4K UI Mode
    StackPanel ui4kBox;
    ui4kBox.Spacing(6);

    Grid ui4kRow;
    ui4kRow.ColumnSpacing(10);
    AddCol(ui4kRow, GridUnitType::Star, 1);
    AddCol(ui4kRow, GridUnitType::Auto, 0);

    StackPanel ui4kLeft;
    ui4kLeft.Spacing(2);

    StackPanel ui4kTitleRow;
    ui4kTitleRow.Orientation(Orientation::Horizontal);
    ui4kTitleRow.Spacing(8);

    TextBlock ui4kTitle;
    ui4kTitle.Text(L"4K UI 模式");
    ui4kTitle.FontSize(12.5);
    ui4kTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    ui4kTitle.VerticalAlignment(VerticalAlignment::Center);
    ui4kTitleRow.Children().Append(ui4kTitle);

    Border ui4kBadge;
    ui4kBadge.Background(cardSecondaryBg);
    ui4kBadge.CornerRadius(CornerRadius{ 4, 4, 4, 4 });
    ui4kBadge.Padding(Thickness{ 6, 1, 6, 2 });
    m_tv4kStateText = TextBlock();
    m_tv4kStateText.Text(L"当前：未检测");
    m_tv4kStateText.FontSize(11.5);
    m_tv4kStateText.Foreground(secondaryBrush);
    ui4kBadge.Child(m_tv4kStateText);
    ui4kTitleRow.Children().Append(ui4kBadge);
    ui4kLeft.Children().Append(ui4kTitleRow);

    TextBlock ui4kDesc;
    ui4kDesc.Text(L"实验性功能：设为 3840×2160 / DPI 640，会显著增加 TV 系统负载，可能导致卡顿、黑屏或死机（需重启）");
    ui4kDesc.FontSize(12);
    ui4kDesc.TextWrapping(TextWrapping::Wrap);
    ui4kDesc.Foreground(secondaryBrush);
    ui4kLeft.Children().Append(ui4kDesc);
    ui4kRow.Children().Append(ui4kLeft);

    StackPanel ui4kBtns;
    ui4kBtns.Orientation(Orientation::Horizontal);
    ui4kBtns.Spacing(6);
    ui4kBtns.VerticalAlignment(VerticalAlignment::Center);

    m_tvEnable4kBtn = Button();
    m_tvEnable4kBtn.Content(box_value(L"开启 4K"));
    m_tvEnable4kBtn.Style(accentBtnStyle);
    m_tvEnable4kBtn.Click([this](auto const&, auto const&) { ShowTv4kConfirm(true); });
    ui4kBtns.Children().Append(m_tvEnable4kBtn);

    m_tvReset1080Btn = Button();
    m_tvReset1080Btn.Content(box_value(L"恢复默认"));
    m_tvReset1080Btn.Click([this](auto const&, auto const&) { ShowTv4kConfirm(false); });
    ui4kBtns.Children().Append(m_tvReset1080Btn);

    Grid::SetColumn(ui4kBtns, 1);
    ui4kRow.Children().Append(ui4kBtns);
    ui4kBox.Children().Append(ui4kRow);

    // Inline confirmation bar right under 4K UI buttons (collapsed by default)
    m_tv4kConfirmBar = Border();
    m_tv4kConfirmBar.Background(cardSecondaryBg);
    m_tv4kConfirmBar.BorderBrush(cardBorder);
    m_tv4kConfirmBar.BorderThickness(Thickness{ 1, 1, 1, 1 });
    m_tv4kConfirmBar.CornerRadius(CornerRadius{ 6, 6, 6, 6 });
    m_tv4kConfirmBar.Padding(Thickness{ 10, 6, 10, 6 });
    m_tv4kConfirmBar.Visibility(Visibility::Collapsed);

    Grid confirmRow;
    confirmRow.ColumnSpacing(8);
    AddCol(confirmRow, GridUnitType::Star, 1);
    AddCol(confirmRow, GridUnitType::Auto, 0);

    m_tv4kConfirmText = TextBlock();
    m_tv4kConfirmText.FontSize(12);
    m_tv4kConfirmText.TextWrapping(TextWrapping::Wrap);
    m_tv4kConfirmText.VerticalAlignment(VerticalAlignment::Center);
    confirmRow.Children().Append(m_tv4kConfirmText);

    StackPanel confirmBtns;
    confirmBtns.Orientation(Orientation::Horizontal);
    confirmBtns.Spacing(6);
    confirmBtns.VerticalAlignment(VerticalAlignment::Center);

    m_tv4kConfirmOkBtn = Button();
    m_tv4kConfirmOkBtn.Content(box_value(L"确认重启"));
    m_tv4kConfirmOkBtn.Style(accentBtnStyle);
    m_tv4kConfirmOkBtn.Click([this](auto const&, auto const&) {
        bool target = m_tvPendingEnable4k;
        HideTv4kConfirm();
        ExecuteTv4kToggle(target);
    });
    confirmBtns.Children().Append(m_tv4kConfirmOkBtn);

    m_tv4kConfirmCancelBtn = Button();
    m_tv4kConfirmCancelBtn.Content(box_value(L"取消"));
    m_tv4kConfirmCancelBtn.Click([this](auto const&, auto const&) { HideTv4kConfirm(); });
    confirmBtns.Children().Append(m_tv4kConfirmCancelBtn);

    Grid::SetColumn(confirmBtns, 1);
    confirmRow.Children().Append(confirmBtns);
    m_tv4kConfirmBar.Child(confirmRow);
    ui4kBox.Children().Append(m_tv4kConfirmBar);

    m_tv4kStatusText = TextBlock();
    m_tv4kStatusText.FontSize(12);
    m_tv4kStatusText.TextWrapping(TextWrapping::Wrap);
    m_tv4kStatusText.Foreground(secondaryBrush);
    m_tv4kStatusText.Visibility(Visibility::Collapsed);
    ui4kBox.Children().Append(m_tv4kStatusText);

    maintBody.Children().Append(ui4kBox);
    maintCard.Child(maintBody);
    tab.Children().Append(maintCard);

    // 3. Install Third-Party APK Card (dashed dropzone; click anywhere or drag-and-drop)
    Border apkCard;
    apkCard.Background(cardBg);
    apkCard.BorderBrush(cardBorder);
    apkCard.BorderThickness(Thickness{ 1, 1, 1, 1 });
    apkCard.CornerRadius(CornerRadius{ 8, 8, 8, 8 });
    apkCard.Padding(Thickness{ 12, 10, 12, 10 });

    StackPanel apkCardBody;
    apkCardBody.Spacing(10);

    StackPanel apkHeader;
    apkHeader.Orientation(Orientation::Horizontal);
    apkHeader.Spacing(8);

    FontIcon apkHeaderIcon;
    apkHeaderIcon.Glyph(L"\uE7B8");
    apkHeaderIcon.FontSize(14);
    apkHeaderIcon.Foreground(secondaryBrush);
    apkHeaderIcon.VerticalAlignment(VerticalAlignment::Center);
    apkHeader.Children().Append(apkHeaderIcon);

    TextBlock apkTitle;
    apkTitle.Text(L"安装第三方 APK 到显示器");
    apkTitle.FontSize(13);
    apkTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    apkTitle.VerticalAlignment(VerticalAlignment::Center);
    apkHeader.Children().Append(apkTitle);
    apkCardBody.Children().Append(apkHeader);

    m_tvApkDropZone = Grid();
    m_tvApkDropZone.AllowDrop(true);
    m_tvApkDropZone.Background(Ui::Brush(Ui::Rgba(0, 0, 0, 0)));
    m_tvApkDropZone.MinHeight(124);

    m_tvApkDropOutline = winrt::Microsoft::UI::Xaml::Shapes::Rectangle();
    m_tvApkDropOutline.RadiusX(8);
    m_tvApkDropOutline.RadiusY(8);
    m_tvApkDropOutline.StrokeThickness(1.5);
    DoubleCollection dashes;
    dashes.Append(4.0);
    dashes.Append(3.0);
    m_tvApkDropOutline.StrokeDashArray(dashes);
    m_tvApkDropOutline.IsHitTestVisible(false);
    m_tvApkDropOutline.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_tvApkDropOutline.VerticalAlignment(VerticalAlignment::Stretch);
    m_tvApkDropZone.Children().Append(m_tvApkDropOutline);

    StackPanel apkDropContent;
    apkDropContent.Spacing(8);
    apkDropContent.Padding(Thickness{ 16, 18, 16, 18 });
    apkDropContent.HorizontalAlignment(HorizontalAlignment::Center);
    apkDropContent.VerticalAlignment(VerticalAlignment::Center);

    m_tvApkDropIcon = FontIcon();
    m_tvApkDropIcon.Glyph(L"\uE896");
    m_tvApkDropIcon.FontSize(26);
    m_tvApkDropIcon.HorizontalAlignment(HorizontalAlignment::Center);
    apkDropContent.Children().Append(m_tvApkDropIcon);

    m_tvApkHintText = TextBlock();
    m_tvApkHintText.Text(L"将 .apk 文件拖拽到此处，或点击此处选择安装包（支持多选）");
    m_tvApkHintText.FontSize(12.5);
    m_tvApkHintText.TextWrapping(TextWrapping::Wrap);
    m_tvApkHintText.TextAlignment(TextAlignment::Center);
    m_tvApkHintText.HorizontalAlignment(HorizontalAlignment::Center);
    apkDropContent.Children().Append(m_tvApkHintText);

    m_tvInstallApkBtn = Button();
    m_tvInstallApkBtn.Content(box_value(L"选择 .apk 文件…"));
    m_tvInstallApkBtn.HorizontalAlignment(HorizontalAlignment::Center);
    m_tvInstallApkBtn.Margin(Thickness{ 0, 2, 0, 0 });
    m_tvInstallApkBtn.Click([this](auto const&, auto const&) { PickAndInstallTvApks(); });
    m_tvInstallApkBtn.Tapped([](auto const&, TappedRoutedEventArgs const& e) { e.Handled(true); });
    apkDropContent.Children().Append(m_tvInstallApkBtn);

    m_tvApkDropZone.Children().Append(apkDropContent);

    m_tvApkDropZone.PointerEntered([this](auto const&, PointerRoutedEventArgs const&) {
        m_tvApkHovered = true;
        UpdateApkDropZoneVisual();
    });
    m_tvApkDropZone.PointerExited([this](auto const&, PointerRoutedEventArgs const&) {
        m_tvApkHovered = false;
        UpdateApkDropZoneVisual();
    });
    m_tvApkDropZone.Tapped([this](auto const&, TappedRoutedEventArgs const& e) {
        if (e.Handled() || m_tvBusy) return;
        e.Handled(true);
        PickAndInstallTvApks();
    });
    m_tvApkDropZone.DragOver([this](auto const&, DragEventArgs const& e) {
        using namespace winrt::Windows::ApplicationModel::DataTransfer;
        if (m_tvBusy)
        {
            e.AcceptedOperation(DataPackageOperation::None);
            return;
        }
        if (e.DataView().Contains(StandardDataFormats::StorageItems()))
        {
            e.AcceptedOperation(DataPackageOperation::Copy);
            e.DragUIOverride().Caption(L"安装 APK 到显示器");
            e.DragUIOverride().IsCaptionVisible(true);
            m_tvApkDragging = true;
            UpdateApkDropZoneVisual();
        }
    });
    m_tvApkDropZone.DragLeave([this](auto const&, DragEventArgs const&) {
        m_tvApkDragging = false;
        UpdateApkDropZoneVisual();
    });
    m_tvApkDropZone.Drop([this](auto const&, DragEventArgs const& e) {
        using namespace winrt::Windows::ApplicationModel::DataTransfer;
        using namespace winrt::Windows::Foundation;
        using namespace winrt::Windows::Foundation::Collections;
        using namespace winrt::Windows::Storage;
        m_tvApkDragging = false;
        UpdateApkDropZoneVisual();
        if (m_tvBusy)
        {
            SetTvInlineStatus(m_tvApkStatusText, L"当前有正在执行的 TV 操作，请稍候完成后再拖入。", 2);
            return;
        }
        if (!e.DataView().Contains(StandardDataFormats::StorageItems())) return;

        auto deferral = e.GetDeferral();
        auto op = e.DataView().GetStorageItemsAsync();
        auto dq = m_root.DispatcherQueue();
        auto alive = m_alive;
        op.Completed([this, alive, dq, deferral](
            IAsyncOperation<IVectorView<IStorageItem>> const& asyncOp,
            AsyncStatus status) {
            std::vector<std::wstring> paths;
            if (status == AsyncStatus::Completed)
            {
                try
                {
                    auto items = asyncOp.GetResults();
                    for (uint32_t i = 0; i < items.Size(); ++i)
                    {
                        auto p = std::wstring(items.GetAt(i).Path());
                        if (!p.empty()) paths.push_back(std::move(p));
                    }
                }
                catch (...) {}
            }
            dq.TryEnqueue([this, alive, deferral, paths = std::move(paths)]() mutable {
                deferral.Complete();
                if (!*alive) return;
                if (paths.empty())
                {
                    SetTvInlineStatus(m_tvApkStatusText, L"未读取到有效的本地文件路径。", 2);
                    return;
                }
                InstallTvApks(paths);
            });
        });
    });

    UpdateApkDropZoneVisual();
    apkCardBody.Children().Append(m_tvApkDropZone);

    m_tvApkStatusText = TextBlock();
    m_tvApkStatusText.FontSize(12);
    m_tvApkStatusText.TextWrapping(TextWrapping::Wrap);
    m_tvApkStatusText.Foreground(secondaryBrush);
    m_tvApkStatusText.Visibility(Visibility::Collapsed);
    apkCardBody.Children().Append(m_tvApkStatusText);

    apkCard.Child(apkCardBody);
    tab.Children().Append(apkCard);

    // 3. Independent Display Microphone Card (default OFF, multiplexed on TCP 27892)
    Border micCard;
    micCard.Background(cardBg);
    micCard.BorderBrush(cardBorder);
    micCard.BorderThickness(Thickness{ 1, 1, 1, 1 });
    micCard.CornerRadius(CornerRadius{ 8, 8, 8, 8 });
    micCard.Padding(Thickness{ 12, 10, 12, 10 });

    StackPanel micBody;
    micBody.Spacing(8);

    Grid micHeader;
    AddCol(micHeader, GridUnitType::Star, 1);
    AddCol(micHeader, GridUnitType::Auto, 0);

    TextBlock micTitle;
    micTitle.Text(L"显示器远场麦克风");
    micTitle.FontSize(13);
    micTitle.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    micHeader.Children().Append(micTitle);

    TextBlock micTag;
    micTag.Text(L"独立模块");
    micTag.FontSize(12);
    micTag.Foreground(secondaryBrush);
    micTag.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(micTag, 1);
    micHeader.Children().Append(micTag);
    micBody.Children().Append(micHeader);

    Grid micToggleRow;
    micToggleRow.ColumnSpacing(10);
    AddCol(micToggleRow, GridUnitType::Star, 1);
    AddCol(micToggleRow, GridUnitType::Auto, 0);

    StackPanel micDescBox;
    micDescBox.Spacing(2);
    TextBlock micDesc;
    micDesc.Text(L"启用显示器远场麦克风");
    micDesc.FontSize(13);
    micDescBox.Children().Append(micDesc);

    TextBlock micHint;
    micHint.Text(L"将显示器内置 4 麦阵列以虚拟麦克风接入本机。需先在显示器伴侣 App 手动开启「麦克风推流」总开关；关闭本开关即彻底断联，零后台占用。");
    micHint.FontSize(12);
    micHint.TextWrapping(TextWrapping::Wrap);
    micHint.Foreground(secondaryBrush);
    micDescBox.Children().Append(micHint);
    micToggleRow.Children().Append(micDescBox);

    m_tvMicSwitch = ToggleSwitch();
    m_tvMicSwitch.OnContent(box_value(L"开启"));
    m_tvMicSwitch.OffContent(box_value(L"关闭"));
    m_tvMicSwitch.MinWidth(0);
    m_tvMicSwitch.VerticalAlignment(VerticalAlignment::Center);
    m_tvMicSwitch.Toggled([this](auto const&, auto const&) {
        if (m_syncingMic) return;
        bool on = m_tvMicSwitch.IsOn();
        Config::SetMicStreamEnabled(on);
        if (m_tvMicDetailsPanel)
        {
            m_tvMicDetailsPanel.Visibility(on ? Visibility::Visible : Visibility::Collapsed);
            if (IsVisible()) ResizeToContent();
        }
        if (OnReloadSettings) OnReloadSettings();
    });
    Grid::SetColumn(m_tvMicSwitch, 1);
    micToggleRow.Children().Append(m_tvMicSwitch);
    micBody.Children().Append(micToggleRow);

    // Collapsible details panel: hidden completely when L2 switch is OFF
    m_tvMicDetailsPanel = StackPanel();
    m_tvMicDetailsPanel.Spacing(8);
    m_tvMicDetailsPanel.Visibility(Config::MicStreamEnabled() ? Visibility::Visible : Visibility::Collapsed);

    Border micDivider;
    micDivider.Height(1);
    micDivider.Background(cardBorder);
    m_tvMicDetailsPanel.Children().Append(micDivider);

    // Row 1: Live status + L3 Mute/Unmute action button + Takeover button (when busy)
    Grid micStatusActionRow;
    micStatusActionRow.ColumnSpacing(8);
    AddCol(micStatusActionRow, GridUnitType::Star, 1);
    AddCol(micStatusActionRow, GridUnitType::Auto, 0);
    AddCol(micStatusActionRow, GridUnitType::Auto, 0);

    m_tvMicStatusText = TextBlock();
    m_tvMicStatusText.Text(L"状态：已关闭");
    m_tvMicStatusText.FontSize(12);
    m_tvMicStatusText.TextWrapping(TextWrapping::Wrap);
    m_tvMicStatusText.Foreground(secondaryBrush);
    m_tvMicStatusText.VerticalAlignment(VerticalAlignment::Center);
    micStatusActionRow.Children().Append(m_tvMicStatusText);

    m_tvMicTakeoverBtn = Button();
    m_tvMicTakeoverBtn.Content(box_value(L"接管麦克风"));
    m_tvMicTakeoverBtn.Visibility(Visibility::Collapsed);
    m_tvMicTakeoverBtn.VerticalAlignment(VerticalAlignment::Center);
    m_tvMicTakeoverBtn.Click([this](auto const&, auto const&) {
        if (m_micActionIsRetry)
        {
            if (OnRetryMic) OnRetryMic();
        }
        else
        {
            if (OnForceTakeoverMic) OnForceTakeoverMic();
        }
    });
    Grid::SetColumn(m_tvMicTakeoverBtn, 1);
    micStatusActionRow.Children().Append(m_tvMicTakeoverBtn);

    m_tvMicMuteBtn = Button();
    m_tvMicMuteBtn.Content(box_value(L"静音"));
    m_tvMicMuteBtn.MinWidth(68);
    m_tvMicMuteBtn.VerticalAlignment(VerticalAlignment::Center);
    m_tvMicMuteBtn.Click([this](auto const&, auto const&) {
        if (OnToggleMicMute) OnToggleMicMute();
    });
    Grid::SetColumn(m_tvMicMuteBtn, 2);
    micStatusActionRow.Children().Append(m_tvMicMuteBtn);
    m_tvMicDetailsPanel.Children().Append(micStatusActionRow);

    // Row 2: Software gain (0..+48 dB) + 3-second calibration button
    auto gainPctToDb = [](int pct) -> int {
        double clamped = std::clamp(static_cast<double>(pct), 100.0, 25119.0);
        return std::clamp(static_cast<int>(std::lround(20.0 * std::log10(clamped / 100.0))), 0, 48);
    };
    auto gainDbToPct = [](int db) -> int {
        int c = std::clamp(db, 0, 48);
        return std::clamp(static_cast<int>(std::lround(100.0 * std::pow(10.0, c / 20.0))), 100, 25119);
    };
    auto formatGainDb = [](int db) -> std::wstring {
        wchar_t buf[32]{};
        swprintf_s(buf, L"+%d dB", db);
        return buf;
    };

    Grid micGainRow;
    micGainRow.ColumnSpacing(8);
    AddCol(micGainRow, GridUnitType::Auto, 0);
    AddCol(micGainRow, GridUnitType::Star, 1);
    AddCol(micGainRow, GridUnitType::Auto, 0);
    AddCol(micGainRow, GridUnitType::Auto, 0);

    TextBlock gainLbl;
    gainLbl.Text(L"软件增益");
    gainLbl.FontSize(12);
    gainLbl.Foreground(secondaryBrush);
    gainLbl.VerticalAlignment(VerticalAlignment::Center);
    micGainRow.Children().Append(gainLbl);

    int initDb = gainPctToDb(Config::MicStreamGainPercent());
    m_tvMicGainSlider = Slider();
    m_tvMicGainSlider.Minimum(0);
    m_tvMicGainSlider.Maximum(48);
    m_tvMicGainSlider.StepFrequency(1);
    m_tvMicGainSlider.Value(initDb);
    m_tvMicGainSlider.VerticalAlignment(VerticalAlignment::Center);
    ToolTipService::SetToolTip(m_tvMicGainSlider,
        box_value(L"已内置软限幅防爆音；增益过高会同步放大环境底噪，建议优先使用「3 秒校准」"));
    m_tvMicGainSlider.ValueChanged([this, gainDbToPct, formatGainDb](auto const&, RangeBaseValueChangedEventArgs const& e) {
        int db = std::clamp(static_cast<int>(std::lround(e.NewValue())), 0, 48);
        if (m_tvMicGainText) m_tvMicGainText.Text(hstring(formatGainDb(db)));
        if (m_syncingMic) return;
        Config::SetMicStreamGainPercent(gainDbToPct(db));
        if (OnReloadSettings) OnReloadSettings();
    });
    Grid::SetColumn(m_tvMicGainSlider, 1);
    micGainRow.Children().Append(m_tvMicGainSlider);

    m_tvMicGainText = TextBlock();
    m_tvMicGainText.Text(hstring(formatGainDb(initDb)));
    m_tvMicGainText.FontSize(12);
    m_tvMicGainText.MinWidth(44);
    m_tvMicGainText.TextAlignment(TextAlignment::Right);
    m_tvMicGainText.VerticalAlignment(VerticalAlignment::Center);
    Grid::SetColumn(m_tvMicGainText, 2);
    micGainRow.Children().Append(m_tvMicGainText);

    m_tvMicCalibBtn = Button();
    m_tvMicCalibBtn.Content(box_value(L"3 秒校准"));
    m_tvMicCalibBtn.VerticalAlignment(VerticalAlignment::Center);
    m_tvMicCalibBtn.Click([this](auto const&, auto const&) {
        if (OnStartMicCalibration) OnStartMicCalibration();
    });
    Grid::SetColumn(m_tvMicCalibBtn, 3);
    micGainRow.Children().Append(m_tvMicCalibBtn);
    m_tvMicDetailsPanel.Children().Append(micGainRow);

    m_tvMicCalibText = TextBlock();
    m_tvMicCalibText.FontSize(12);
    m_tvMicCalibText.TextWrapping(TextWrapping::Wrap);
    m_tvMicCalibText.Foreground(secondaryBrush);
    m_tvMicCalibText.Visibility(Visibility::Collapsed);
    m_tvMicDetailsPanel.Children().Append(m_tvMicCalibText);

    // Row 3: Virtual cable selector (full MMDevice names, virtual devices first) + refresh + download
    Grid micDevRow;
    micDevRow.ColumnSpacing(8);
    AddCol(micDevRow, GridUnitType::Auto, 0);
    AddCol(micDevRow, GridUnitType::Star, 1);
    AddCol(micDevRow, GridUnitType::Auto, 0);
    AddCol(micDevRow, GridUnitType::Auto, 0);

    TextBlock devLbl;
    devLbl.Text(L"虚拟声卡");
    devLbl.FontSize(12);
    devLbl.Foreground(secondaryBrush);
    devLbl.VerticalAlignment(VerticalAlignment::Center);
    micDevRow.Children().Append(devLbl);

    m_tvMicDeviceCombo = ComboBox();
    m_tvMicDeviceCombo.HorizontalAlignment(HorizontalAlignment::Stretch);
    m_tvMicDeviceCombo.SelectionChanged([this](auto const&, auto const&) {
        if (m_syncingMic) return;
        int idx = m_tvMicDeviceCombo.SelectedIndex();
        if (idx >= 0 && static_cast<size_t>(idx) < m_tvMicDeviceNames.size())
        {
            Config::SetMicStreamDevice(m_tvMicDeviceNames[static_cast<size_t>(idx)]);
            if (OnReloadSettings) OnReloadSettings();
        }
    });
    Grid::SetColumn(m_tvMicDeviceCombo, 1);
    micDevRow.Children().Append(m_tvMicDeviceCombo);

    Button probeCableBtn;
    probeCableBtn.Content(box_value(L"刷新"));
    probeCableBtn.VerticalAlignment(VerticalAlignment::Center);
    probeCableBtn.Click([this](auto const&, auto const&) {
        RefreshMicOutputDevices();
    });
    Grid::SetColumn(probeCableBtn, 2);
    micDevRow.Children().Append(probeCableBtn);

    Button dlCableBtn;
    dlCableBtn.Content(box_value(L"下载 VB-CABLE"));
    dlCableBtn.VerticalAlignment(VerticalAlignment::Center);
    dlCableBtn.Click([](auto const&, auto const&) {
        ShellExecuteW(nullptr, L"open", L"https://vb-audio.com/Cable/", nullptr, nullptr, SW_SHOWNORMAL);
    });
    Grid::SetColumn(dlCableBtn, 3);
    micDevRow.Children().Append(dlCableBtn);
    m_tvMicDetailsPanel.Children().Append(micDevRow);

    // Row 4: Optional global mute hotkey + pin to Quick tab
    Grid micShortcutRow;
    micShortcutRow.ColumnSpacing(8);
    AddCol(micShortcutRow, GridUnitType::Auto, 0);
    AddCol(micShortcutRow, GridUnitType::Auto, 0);
    AddCol(micShortcutRow, GridUnitType::Auto, 0);
    AddCol(micShortcutRow, GridUnitType::Star, 1);

    TextBlock hkLbl;
    hkLbl.Text(L"静音快捷键");
    hkLbl.FontSize(12);
    hkLbl.Foreground(secondaryBrush);
    hkLbl.VerticalAlignment(VerticalAlignment::Center);
    micShortcutRow.Children().Append(hkLbl);

    auto saveMicHotkey = [this] {
        if (m_syncingMic || !m_tvMicHkModCombo || !m_tvMicHkKeyCombo) return;
        int modIdx = m_tvMicHkModCombo.SelectedIndex();
        int keyIdx = m_tvMicHkKeyCombo.SelectedIndex();
        auto const& keys = KeyChoices();
        uint32_t mod = (modIdx >= 0 && modIdx < static_cast<int>(std::size(kModChoices))) ? kModChoices[modIdx] : 0;
        uint32_t vk = (keyIdx >= 0 && static_cast<size_t>(keyIdx) < keys.size()) ? keys[static_cast<size_t>(keyIdx)].vk : 0;
        if (mod == 0 || vk == 0) { mod = 0; vk = 0; }
        Config::SetMicStreamHotkeyMod(mod);
        Config::SetMicStreamHotkeyVk(vk);
        if (OnReloadSettings) OnReloadSettings();
    };

    m_tvMicHkModCombo = ComboBox();
    m_tvMicHkModCombo.MinWidth(108);
    for (wchar_t const* lbl : { L"无", L"Ctrl+Alt", L"Ctrl+Shift", L"Alt+Shift", L"Win+Shift" })
        m_tvMicHkModCombo.Items().Append(box_value(lbl));
    m_tvMicHkModCombo.SelectionChanged([saveMicHotkey](auto const&, auto const&) { saveMicHotkey(); });
    Grid::SetColumn(m_tvMicHkModCombo, 1);
    micShortcutRow.Children().Append(m_tvMicHkModCombo);

    m_tvMicHkKeyCombo = ComboBox();
    m_tvMicHkKeyCombo.MinWidth(72);
    for (auto const& k : KeyChoices())
        m_tvMicHkKeyCombo.Items().Append(box_value(k.label ? hstring(k.label) : hstring(KeyChoiceLabel(k.vk))));
    m_tvMicHkKeyCombo.SelectionChanged([saveMicHotkey](auto const&, auto const&) { saveMicHotkey(); });
    Grid::SetColumn(m_tvMicHkKeyCombo, 2);
    micShortcutRow.Children().Append(m_tvMicHkKeyCombo);

    m_tvMicPinQuickCheck = CheckBox();
    m_tvMicPinQuickCheck.Content(box_value(L"固定到快捷页"));
    m_tvMicPinQuickCheck.MinWidth(0);
    m_tvMicPinQuickCheck.HorizontalAlignment(HorizontalAlignment::Right);
    m_tvMicPinQuickCheck.VerticalAlignment(VerticalAlignment::Center);
    auto onPinChanged = [this](auto const&, auto const&) {
        if (m_syncingMic || !m_tvMicPinQuickCheck) return;
        Config::SetMicStreamPinQuick(m_tvMicPinQuickCheck.IsChecked().GetBoolean());
        if (OnReloadSettings) OnReloadSettings();
    };
    m_tvMicPinQuickCheck.Checked(onPinChanged);
    m_tvMicPinQuickCheck.Unchecked(onPinChanged);
    Grid::SetColumn(m_tvMicPinQuickCheck, 3);
    micShortcutRow.Children().Append(m_tvMicPinQuickCheck);
    m_tvMicDetailsPanel.Children().Append(micShortcutRow);

    // Row 5: Virtual cable status & soft-limiter / privacy note
    m_tvMicCableText = TextBlock();
    m_tvMicCableText.FontSize(12);
    m_tvMicCableText.TextWrapping(TextWrapping::Wrap);
    m_tvMicCableText.Foreground(secondaryBrush);
    m_tvMicDetailsPanel.Children().Append(m_tvMicCableText);

    TextBlock micNote;
    micNote.Text(L"使用方式：本软件会将音频输出至所选虚拟声卡（推荐使用免费 VB-CABLE，也支持 VoiceMeeter 等任意虚拟声卡）；请在会议/语音软件的麦克风输入中选择对应的虚拟麦克风（如 VB-CABLE 对应「CABLE Output」）。已内置软限幅防爆音（增益过高会放大环境底噪，建议优先使用「3 秒校准」）；建议仅在可信局域网内使用。");
    micNote.FontSize(11);
    micNote.TextWrapping(TextWrapping::Wrap);
    micNote.Foreground(secondaryBrush);
    m_tvMicDetailsPanel.Children().Append(micNote);

    micBody.Children().Append(m_tvMicDetailsPanel);
    micCard.Child(micBody);
    tab.Children().Append(micCard);

    return tab;
}

void SettingsWindow::RefreshMicOutputDevices()
{
    if (!m_tvMicDeviceCombo) return;
    bool prevSync = m_syncingMic;
    m_syncingMic = true;

    m_tvMicDeviceCombo.Items().Clear();
    m_tvMicDeviceNames.clear();

    m_tvMicDeviceNames.push_back(L"CABLE Input");
    m_tvMicDeviceCombo.Items().Append(box_value(L"自动匹配虚拟声卡"));

    auto devices = Mic::ListOutputDevices();
    for (auto const& d : devices)
    {
        m_tvMicDeviceNames.push_back(d.name);
        std::wstring label = d.isVirtual ? (d.name + L"（虚拟声卡）") : (d.name + L"（实体设备，慎选）");
        m_tvMicDeviceCombo.Items().Append(box_value(label));
    }

    std::wstring configured = Config::MicStreamDevice();
    int selectedIdx = -1;
    for (size_t i = 0; i < m_tvMicDeviceNames.size(); ++i)
    {
        if (m_tvMicDeviceNames[i] == configured)
        {
            selectedIdx = static_cast<int>(i);
            break;
        }
    }
    if (selectedIdx < 0)
    {
        if (configured.empty() || configured == L"CABLE Input")
        {
            selectedIdx = 0;
        }
        else
        {
            // Keep configured offline device visible rather than silently reverting display to auto.
            selectedIdx = static_cast<int>(m_tvMicDeviceNames.size());
            m_tvMicDeviceNames.push_back(configured);
            m_tvMicDeviceCombo.Items().Append(box_value(configured + L"（当前未连接）"));
        }
    }
    m_tvMicDeviceCombo.SelectedIndex(selectedIdx);

    if (m_tvMicCableText)
    {
        auto dev = Mic::FindVirtualCable(configured);
        m_tvMicCableText.Text(dev
            ? hstring(L"虚拟声卡：已就绪（" + dev->name + L"）")
            : L"虚拟声卡：未检测到（请安装任意虚拟声卡驱动，如 VB-CABLE，然后点击「刷新」）");
    }

    m_syncingMic = prevSync;
}

void SettingsWindow::PrefillTvAdbAddress()
{
    if (!m_tvAdbAddressField) return;
    if (!std::wstring(m_tvAdbAddressField.Text()).empty()) return;

    auto adbAddr = Config::DeviceAddress();
    if (adbAddr && !adbAddr->empty())
    {
        m_tvAdbAddressField.Text(*adbAddr);
        return;
    }
    auto lanAddr = Config::LanAddress();
    if (lanAddr && !lanAddr->empty())
    {
        std::wstring ipOnly = *lanAddr;
        auto colon = ipOnly.find(L':');
        if (colon != std::wstring::npos) ipOnly = ipOnly.substr(0, colon);
        if (auto norm = Config::Normalize(ipOnly))
            m_tvAdbAddressField.Text(*norm);
    }
}

std::optional<std::wstring> SettingsWindow::ResolveTvAdbAddress()
{
    if (!m_tvAdbAddressField) return std::nullopt;
    auto norm = Config::Normalize(std::wstring(m_tvAdbAddressField.Text()));
    if (norm) m_tvAdbAddressField.Text(*norm);
    return norm;
}

void SettingsWindow::SetTvBusy(bool busy)
{
    m_tvBusy = busy;
    if (m_tvProbeBtn) m_tvProbeBtn.IsEnabled(!busy);
    if (m_tvEnable4kBtn) m_tvEnable4kBtn.IsEnabled(!busy);
    if (m_tvReset1080Btn) m_tvReset1080Btn.IsEnabled(!busy);
    if (m_tvInstallApkBtn) m_tvInstallApkBtn.IsEnabled(!busy);
    if (m_tv4kConfirmOkBtn) m_tv4kConfirmOkBtn.IsEnabled(!busy);
    if (m_tvApkDropZone) m_tvApkDropZone.Opacity(busy ? 0.6 : 1.0);
    UpdateApkDropZoneVisual();
}

void SettingsWindow::UpdateApkDropZoneVisual()
{
    if (!m_tvApkDropOutline) return;
    bool dark = m_root && m_root.ActualTheme() == ElementTheme::Dark;
    auto pal = Ui::Palette(dark);

    if (m_tvApkDragging)
    {
        m_tvApkDropOutline.Stroke(Ui::Brush(pal.Accent));
        m_tvApkDropOutline.Fill(Ui::Brush(pal.AccentFill));
        if (m_tvApkDropIcon) m_tvApkDropIcon.Foreground(Ui::Brush(pal.Accent));
        if (m_tvApkHintText) m_tvApkHintText.Text(L"松开鼠标，立即通过 ADB 安装拖入的 APK");
    }
    else if (m_tvApkHovered && !m_tvBusy)
    {
        m_tvApkDropOutline.Stroke(Ui::Brush(pal.Accent));
        m_tvApkDropOutline.Fill(Ui::Brush(dark ? Ui::Rgba(0x16, 0xFF, 0xFF, 0xFF) : Ui::Rgba(0x0E, 0x00, 0x00, 0x00)));
        if (m_tvApkDropIcon) m_tvApkDropIcon.Foreground(Ui::Brush(pal.PrimaryText));
        if (m_tvApkHintText) m_tvApkHintText.Text(L"将 .apk 文件拖拽到此处，或点击此处选择安装包（支持多选）");
    }
    else
    {
        m_tvApkDropOutline.Stroke(Ui::Brush(dark ? Ui::Rgba(0x40, 0xFF, 0xFF, 0xFF) : Ui::Rgba(0x28, 0x00, 0x00, 0x00)));
        m_tvApkDropOutline.Fill(Ui::Brush(dark ? Ui::Rgba(0x0C, 0xFF, 0xFF, 0xFF) : Ui::Rgba(0x07, 0x00, 0x00, 0x00)));
        if (m_tvApkDropIcon) m_tvApkDropIcon.Foreground(Ui::Brush(pal.SecondaryText));
        if (m_tvApkHintText) m_tvApkHintText.Text(L"将 .apk 文件拖拽到此处，或点击此处选择安装包（支持多选）");
    }
}

void SettingsWindow::SetTvInlineStatus(TextBlock const& target, std::wstring const& text, int severity)
{
    if (!target) return;
    if (text.empty())
    {
        target.Text(L"");
        target.Visibility(Visibility::Collapsed);
    }
    else
    {
        auto pal = Ui::Palette(m_root && m_root.ActualTheme() == ElementTheme::Dark);
        if (severity == 1)
            target.Foreground(Ui::Brush(pal.Online));
        else if (severity == 2)
            target.Foreground(Ui::Brush(pal.Offline));
        else
            target.Foreground(Application::Current().Resources().Lookup(box_value(L"TextFillColorSecondaryBrush")).as<Brush>());
        target.Text(hstring(text));
        target.Visibility(Visibility::Visible);
    }
    if (m_appWindow && m_appWindow.IsVisible()) ResizeToContent();
}

void SettingsWindow::ProbeTvAdbAnd4kState()
{
    if (m_tvBusy) return;
    auto addr = ResolveTvAdbAddress();
    if (!addr)
    {
        SetTvInlineStatus(m_tvAdbStatusText, L"请输入有效的显示器 IPv4 地址（端口默认 5555）。", 2);
        return;
    }

    SetTvBusy(true);
    SetTvInlineStatus(m_tvAdbStatusText, L"正在连接 " + *addr + L" 并读取状态…", 0);
    auto dq = m_root.DispatcherQueue();
    auto alive = m_alive;
    std::wstring target = *addr;
    std::thread([this, alive, dq, target]() {
        bool connected = Adb::ConnectTo(target);
        std::optional<bool> is4k;
        std::optional<int> overrideDensity;
        if (connected)
        {
            if (auto out = Adb::ShellOn(target, L"wm size", 5000))
                is4k = ParseWmSizeIs4k(*out);
            if (auto out = Adb::ShellOn(target, L"wm density", 5000))
                overrideDensity = ParseWmOverrideDensity(*out);
        }
        dq.TryEnqueue([this, alive, target, connected, is4k, overrideDensity]() {
            if (!*alive) return;
            SetTvBusy(false);
            if (!connected)
            {
                SetTvInlineStatus(m_tvAdbStatusText, L"无法连接 " + target + L"，请确认显示器已开启「网络 ADB 调试」。", 2);
                return;
            }
            SetTvInlineStatus(m_tvAdbStatusText, L"ADB 在线（" + target + L"）", 1);
            if (m_tv4kStateText)
            {
                if (!is4k.has_value())
                {
                    m_tv4kStateText.Text(L"当前：未知");
                }
                else if (!*is4k && overrideDensity && *overrideDensity >= 480)
                {
                    m_tv4kStateText.Text(L"当前：1080p / DPI " + std::to_wstring(*overrideDensity) + L"（错配，请恢复默认）");
                }
                else if (*is4k && overrideDensity && *overrideDensity < 480)
                {
                    m_tv4kStateText.Text(L"当前：4K / DPI " + std::to_wstring(*overrideDensity) + L"（错配，请重试）");
                }
                else
                {
                    m_tv4kStateText.Text(*is4k ? L"当前：4K UI" : L"当前：1080p 默认");
                }
            }
        });
    }).detach();
}

void SettingsWindow::ShowTv4kConfirm(bool enable)
{
    if (m_tvBusy) return;
    if (!ResolveTvAdbAddress())
    {
        SetTvInlineStatus(m_tv4kStatusText, L"请先在上方填入有效的显示器 ADB 地址。", 2);
        return;
    }
    m_tvPendingEnable4k = enable;
    SetTvInlineStatus(m_tv4kStatusText, L"", 0);
    auto resources = Application::Current().Resources();
    if (m_tv4kConfirmText)
    {
        m_tv4kConfirmText.Text(enable
            ? L"风险提示与免责声明：开启 4K UI 属于实验性修改，可能因芯片/内存负载过高导致系统卡顿、应用异常、黑屏或死机（异常时需断电重启或通过「恢复 1080p」还原）。继续操作即表示你已明确知晓风险并自行承担后果，是否继续并重启显示器？"
            : L"将恢复默认 1080p UI 并重启显示器，是否继续？");
        m_tv4kConfirmText.Foreground(enable
            ? Brush(SolidColorBrush(winrt::Windows::UI::ColorHelper::FromArgb(255, 252, 211, 77)))
            : resources.Lookup(box_value(L"TextFillColorPrimaryBrush")).as<Brush>());
    }
    if (m_tv4kConfirmOkBtn)
    {
        m_tv4kConfirmOkBtn.Content(box_value(enable ? L"知晓风险并开启" : L"确认重启"));
    }
    if (m_tv4kConfirmBar)
    {
        m_tv4kConfirmBar.BorderBrush(enable
            ? Brush(SolidColorBrush(winrt::Windows::UI::ColorHelper::FromArgb(180, 252, 211, 77)))
            : resources.Lookup(box_value(L"CardStrokeColorDefaultBrush")).as<Brush>());
        m_tv4kConfirmBar.Visibility(Visibility::Visible);
    }
    if (m_appWindow && m_appWindow.IsVisible()) ResizeToContent();
}

void SettingsWindow::HideTv4kConfirm()
{
    if (m_tv4kConfirmBar && m_tv4kConfirmBar.Visibility() == Visibility::Visible)
    {
        m_tv4kConfirmBar.Visibility(Visibility::Collapsed);
        if (m_appWindow && m_appWindow.IsVisible()) ResizeToContent();
    }
}

void SettingsWindow::ExecuteTv4kToggle(bool enable)
{
    if (m_tvBusy) return;
    auto addr = ResolveTvAdbAddress();
    if (!addr)
    {
        SetTvInlineStatus(m_tv4kStatusText, L"请输入有效的显示器 ADB 地址。", 2);
        return;
    }

    SetTvBusy(true);
    SetTvInlineStatus(m_tv4kStatusText, enable ? L"正在写入 4K UI 参数并重启显示器…" : L"正在恢复默认 1080p UI 并重启显示器…", 0);
    auto dq = m_root.DispatcherQueue();
    auto alive = m_alive;
    std::wstring target = *addr;
    std::thread([this, alive, dq, target, enable]() {
        bool ok = false;
        bool partialMismatch = false;
        std::wstring err;
        if (!Adb::ConnectTo(target))
        {
            err = L"无法连接 ADB（" + target + L"），请确认显示器已开启「网络 ADB 调试」。";
        }
        else
        {
            auto r1 = Adb::ShellOn(target, enable ? L"wm size 3840x2160" : L"wm size reset", 10000);
            auto r2 = Adb::ShellOn(target, enable ? L"wm density 640" : L"wm density reset", 10000);
            if (!r1 || !r2)
            {
                Log::Line(L"TV 4K UI toggle failed (enable=" + std::wstring(enable ? L"1" : L"0") +
                          L", sizeOk=" + std::wstring(r1 ? L"1" : L"0") +
                          L", densityOk=" + std::wstring(r2 ? L"1" : L"0") + L")");
                if (!r1 && !r2)
                {
                    err = L"分辨率与 DPI 均写入失败（未重启），请检查 ADB 连接后重试。";
                }
                else if (r1 && !r2)
                {
                    partialMismatch = true;
                    err = enable
                        ? L"分辨率已设为 4K，但 DPI 640 写入失败（未重启），请再次点击重试以避免显示比例错配。"
                        : L"分辨率已恢复默认，但 DPI 重置失败（未重启），请再次点击「恢复默认」重试以避免显示比例错配。";
                }
                else
                {
                    partialMismatch = true;
                    err = enable
                        ? L"DPI 已设为 640，但 4K 分辨率写入失败（未重启），请再次点击重试以避免显示比例错配。"
                        : L"DPI 已重置，但分辨率恢复失败（未重启），请再次点击「恢复默认」重试以避免显示比例错配。";
                }
            }
            else
            {
                // reboot may drop the ADB socket before returning exit code 0
                (void)Adb::ShellOn(target, L"reboot", 5000);
                ok = true;
            }
        }
        dq.TryEnqueue([this, alive, enable, ok, partialMismatch, err]() {
            if (!*alive) return;
            SetTvBusy(false);
            if (!ok)
            {
                if (partialMismatch && m_tv4kStateText)
                    m_tv4kStateText.Text(L"当前：分辨率/DPI 错配（请重试）");
                SetTvInlineStatus(m_tv4kStatusText, err, 2);
                return;
            }
            if (m_tv4kStateText)
                m_tv4kStateText.Text(enable ? L"当前：4K UI（重启后生效）" : L"当前：1080p 默认（重启后生效）");
            SetTvInlineStatus(
                m_tv4kStatusText,
                enable ? L"已下发 4K UI (3840×2160 / DPI 640)，显示器正在重启…"
                       : L"已恢复默认 1080p UI，显示器正在重启…",
                1);
        });
    }).detach();
}

void SettingsWindow::PickAndInstallTvApks()
{
    if (m_tvBusy) return;
    auto paths = PickOpenApkPaths(m_hwnd);
    if (paths.empty()) return;
    InstallTvApks(paths);
}

void SettingsWindow::InstallTvApks(std::vector<std::wstring> const& paths)
{
    if (m_tvBusy) return;
    auto addr = ResolveTvAdbAddress();
    if (!addr)
    {
        SetTvInlineStatus(m_tvApkStatusText, L"请先在上方填入有效的显示器 ADB 地址。", 2);
        return;
    }

    std::vector<std::wstring> apks;
    int skipped = 0;
    for (auto const& p : paths)
    {
        if (HasApkExtension(p) && std::filesystem::is_regular_file(p))
            apks.push_back(p);
        else
            ++skipped;
    }
    if (apks.empty())
    {
        SetTvInlineStatus(m_tvApkStatusText, L"仅支持本地 .apk 安装包文件。", 2);
        return;
    }

    SetTvBusy(true);
    std::wstring firstFile = std::filesystem::path(apks.front()).filename().wstring();
    SetTvInlineStatus(m_tvApkStatusText, L"正在连接 ADB 并准备安装 " + firstFile + L"…", 0);
    auto dq = m_root.DispatcherQueue();
    auto alive = m_alive;
    std::wstring target = *addr;

    std::thread([this, alive, dq, target, apks = std::move(apks), skipped]() {
        if (!Adb::ConnectTo(target))
        {
            dq.TryEnqueue([this, alive, target]() {
                if (!*alive) return;
                SetTvBusy(false);
                SetTvInlineStatus(m_tvApkStatusText, L"无法连接 ADB（" + target + L"），请确认显示器已开启「网络 ADB 调试」。", 2);
            });
            return;
        }

        size_t total = apks.size();
        size_t succeeded = 0;
        std::wstring lastError;
        std::wstring lastFailedName;

        for (size_t i = 0; i < total; ++i)
        {
            std::wstring name = std::filesystem::path(apks[i]).filename().wstring();
            dq.TryEnqueue([this, alive, i, total, name]() {
                if (!*alive) return;
                std::wstring progress = total > 1
                    ? (L"正在推送安装 (" + std::to_wstring(i + 1) + L"/" + std::to_wstring(total) + L")：" + name + L"…")
                    : (L"正在推送安装：" + name + L"（大包可能需要 30–120 秒）…");
                SetTvInlineStatus(m_tvApkStatusText, progress, 0);
            });

            auto res = Adb::InstallApkDetailedOn(target, apks[i], 180000);
            bool ok = res && res->exitCode == 0 && res->output.find(L"Failure") == std::wstring::npos;
            if (ok)
            {
                ++succeeded;
            }
            else
            {
                lastFailedName = name;
                lastError = res ? FormatAdbInstallError(res->output) : L"未找到内置 ADB 工具";
            }
        }

        dq.TryEnqueue([this, alive, total, succeeded, skipped, lastFailedName, lastError, apks]() {
            if (!*alive) return;
            SetTvBusy(false);
            if (succeeded == total)
            {
                std::wstring msg = total == 1
                    ? (L"安装成功：" + std::filesystem::path(apks.front()).filename().wstring())
                    : (L"已全部安装成功（共 " + std::to_wstring(succeeded) + L" 个 APK）");
                if (skipped > 0) msg += L"，已跳过 " + std::to_wstring(skipped) + L" 个非 APK 文件";
                SetTvInlineStatus(m_tvApkStatusText, msg, 1);
            }
            else if (succeeded == 0)
            {
                SetTvInlineStatus(m_tvApkStatusText, L"安装失败（" + lastFailedName + L"）：" + lastError, 2);
            }
            else
            {
                SetTvInlineStatus(
                    m_tvApkStatusText,
                    L"成功 " + std::to_wstring(succeeded) + L"/" + std::to_wstring(total) +
                    L"，失败（" + lastFailedName + L"）：" + lastError,
                    2);
            }
        });
    }).detach();
}

void SettingsWindow::SelectTab(int index)
{
    int maxTab = static_cast<int>(m_tabPanels.size()) - 1;
    m_activeTab = std::clamp(index, 0, maxTab);
    for (int i = 0; i <= maxTab; ++i)
    {
        bool act = (i == m_activeTab);
        m_tabButtons[i].IsChecked(act);
        m_tabPanels[i].Visibility(act ? Visibility::Visible : Visibility::Collapsed);
    }
    if (m_activeTab == 2) RefreshDisplaysList();
    if (m_activeTab == 3) PrefillTvAdbAddress();
    ResizeToContent();
}

void SettingsWindow::ApplyTheme()
{
    m_root.Background(Ui::Brush(Ui::Rgba(0, 0, 0, 0)));
    BOOL dark = m_root.ActualTheme() == ElementTheme::Dark;
    DwmSetWindowAttribute(m_hwnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    UpdateApkDropZoneVisual();
}

void SettingsWindow::ClearError()
{
    if (m_errorInfo && m_errorInfo.IsOpen())
    {
        m_errorInfo.IsOpen(false);
        m_errorInfo.Visibility(Visibility::Collapsed);
        ResizeToContent();
    }
}

void SettingsWindow::ChangeMode()
{
    int idx = m_mode.SelectedIndex();
    bool lan = (idx == 0);
    bool ble = (idx == 1);
    bool adb = (idx == 2);
    if (m_lanSection) m_lanSection.Visibility(lan ? Visibility::Visible : Visibility::Collapsed);
    if (m_bleSection) m_bleSection.Visibility(ble ? Visibility::Visible : Visibility::Collapsed);
    if (m_companionTokenSection) m_companionTokenSection.Visibility((lan || ble) ? Visibility::Visible : Visibility::Collapsed);
    if (m_installCard) m_installCard.Visibility((lan || ble) ? Visibility::Visible : Visibility::Collapsed);
    if (m_adbSection) m_adbSection.Visibility(adb ? Visibility::Visible : Visibility::Collapsed);
    m_errorInfo.IsOpen(false);
    m_errorInfo.Visibility(Visibility::Collapsed);
    ResizeToContent();
}

void SettingsWindow::SaveConnection(bool close)
{
    auto err = [this](wchar_t const* msg) {
        m_errorInfo.Message(msg);
        m_errorInfo.Visibility(Visibility::Visible);
        m_errorInfo.IsOpen(true);
        ResizeToContent();
    };
    int idx = m_mode.SelectedIndex();
    bool ok = false;
    if (idx == 0)
    {
        auto addr = Config::NormalizeLan(std::wstring(m_lanAddressField.Text()));
        if (!addr) { err(L"请输入有效的局域网 IPv4 地址（端口默认 27892）。"); return; }
        std::wstring token(m_tokenField.Password());
        if (!Ble::AuthLineUtf8(Config::WideToUtf8(token))) { err(L"Token 需为 1–113 字节且不含控制字符。"); return; }
        ok = Config::SetLanAddress(*addr) && Config::SetBleToken(token) && Config::SetMode(Config::ConnectionMode::Lan);
    }
    else if (idx == 1)
    {
        std::wstring token(m_tokenField.Password());
        if (!Ble::AuthLineUtf8(Config::WideToUtf8(token))) { err(L"Token 需为 1–113 字节且不含控制字符。"); return; }
        ok = Config::SetBleToken(token) && Config::SetMode(Config::ConnectionMode::Bluetooth);
    }
    else
    {
        auto addr = Config::Normalize(std::wstring(m_addressField.Text()));
        if (!addr) { err(L"请输入有效的 IPv4 地址，端口 1–65535。"); return; }
        ok = Config::SetDeviceAddress(*addr) && Config::SetMode(Config::ConnectionMode::Adb);
    }
    if (!ok) { err(L"无法保存设置，请稍后重试。"); return; }
    if (OnSaved) OnSaved();
    if (close) Hide();
}

void SettingsWindow::ApplyState(
    TrayProtocol::Snapshot const& state,
    std::string const& presetsJson,
    std::string const& scanResultsJson)
{
    bool capsChanged =
        (m_lastSnapshot.effectiveModel != state.effectiveModel) ||
        (m_lastSnapshot.hasBackRgbLight != state.hasBackRgbLight) ||
        (m_lastSnapshot.fpsBinaryOnly != state.fpsBinaryOnly) ||
        (m_lastSnapshot.hasGameTimer != state.hasGameTimer) ||
        (m_lastSnapshot.hasStopwatch != state.hasStopwatch) ||
        (m_lastSnapshot.hasDynamicDefinition != state.hasDynamicDefinition) ||
        (m_lastSnapshot.hasBlackStretch != state.hasBlackStretch);
    m_lastSnapshot = state;
    if (capsChanged)
    {
        UpdateEditorCapabilityVisibility();
        if (m_appWindow && m_appWindow.IsVisible()) ResizeToContent();
    }
    if (m_detectedModelText)
    {
        std::wstring detail(state.detectedModelDetail);
        if (detail.empty()) detail = L"检测中...";
        m_detectedModelText.Text(hstring(L"当前自动识别：" + detail));
    }
    if (m_versionText && state.currentVersion[0] != L'\0')
    {
        m_versionText.Text(hstring(L"当前版本 v" + std::wstring(state.currentVersion)));
    }
    if (m_tvMicStatusText)
    {
        std::wstring micSt(state.micStatus);
        if (micSt.empty()) micSt = L"已关闭";
        m_tvMicStatusText.Text(hstring(L"状态：" + micSt));
    }
    if (m_tvMicMuteBtn)
    {
        m_tvMicMuteBtn.IsEnabled(state.micEnabled && !state.micBusy && !state.micCalibrating);
        m_tvMicMuteBtn.Content(box_value(state.micMuted ? L"开麦" : L"静音"));
    }
    if (m_tvMicTakeoverBtn)
    {
        if (state.micBusy)
        {
            m_micActionIsRetry = false;
            m_tvMicTakeoverBtn.Content(box_value(L"接管麦克风"));
            m_tvMicTakeoverBtn.Visibility(Visibility::Visible);
        }
        else if (state.micRetryPaused)
        {
            m_micActionIsRetry = true;
            m_tvMicTakeoverBtn.Content(box_value(L"重试"));
            m_tvMicTakeoverBtn.Visibility(Visibility::Visible);
        }
        else
        {
            m_micActionIsRetry = false;
            m_tvMicTakeoverBtn.Visibility(Visibility::Collapsed);
        }
    }
    if (m_tvMicCalibBtn)
    {
        m_tvMicCalibBtn.IsEnabled(state.micEnabled && !state.micBusy && !state.micCalibrating);
        m_tvMicCalibBtn.Content(box_value(state.micCalibrating ? L"校准中…" : L"3 秒校准"));
    }
    if (m_tvMicCalibText)
    {
        std::wstring msg(state.micCalibMessage);
        if (msg.empty())
        {
            m_tvMicCalibText.Visibility(Visibility::Collapsed);
        }
        else
        {
            m_tvMicCalibText.Text(hstring(msg));
            m_tvMicCalibText.Visibility(Visibility::Visible);
        }
    }
    if (m_tvMicGainSlider && !state.micCalibrating)
    {
        int gainPct = Config::MicStreamGainPercent();
        int gainDb = std::clamp(static_cast<int>(std::lround(20.0 * std::log10(std::clamp(static_cast<double>(gainPct), 100.0, 25119.0) / 100.0))), 0, 48);
        if (static_cast<int>(std::lround(m_tvMicGainSlider.Value())) != gainDb)
        {
            bool prevSync = m_syncingMic;
            m_syncingMic = true;
            m_tvMicGainSlider.Value(gainDb);
            if (m_tvMicGainText) m_tvMicGainText.Text(hstring(L"+" + std::to_wstring(gainDb) + L" dB"));
            m_syncingMic = prevSync;
        }
    }
    if (m_checkUpdateBtn)
    {
        bool checking = (state.updateStatus == static_cast<int>(GProUpdate::Status::Checking));
        m_checkUpdateBtn.IsEnabled(!checking);
        m_checkUpdateBtn.Content(box_value(checking ? L"检查中…" : L"检查更新"));
    }
    if (m_downloadUpdateBtn)
    {
        bool available = (state.updateStatus == static_cast<int>(GProUpdate::Status::Available));
        m_downloadUpdateBtn.Visibility(available ? Visibility::Visible : Visibility::Collapsed);
    }
    if (m_updateStatusText)
    {
        std::wstring msg(state.updateMessage);
        if (msg != m_lastUpdateMessage)
        {
            m_lastUpdateMessage = msg;
            if (msg.empty())
            {
                m_updateStatusText.Visibility(Visibility::Collapsed);
            }
            else
            {
                m_updateStatusText.Text(hstring(msg));
                m_updateStatusText.Visibility(Visibility::Visible);
            }
            if (m_appWindow && m_appWindow.IsVisible()) ResizeToContent();
        }
    }
    if (m_bleDetail)
    {
        if (state.lan)
            m_bleDetail.Text(hstring(L"局域网状态：" + Ble::Detail(state.bleStatus, state.bleError, state.bleCommand, true)));
        else if (state.bluetooth)
            m_bleDetail.Text(hstring(L"蓝牙状态：" + Ble::Detail(state.bleStatus, state.bleError, state.bleCommand, false)));
        else
            m_bleDetail.Text(L"当前为纯 ADB 模式");
    }
    if (m_discoverLanBtn)
    {
        m_discoverLanBtn.IsEnabled(!state.scanningLan);
        m_discoverLanBtn.Content(box_value(state.scanningLan ? L"发现中…" : L"自动发现"));
    }
    if (m_scanBtn)
    {
        m_scanBtn.IsEnabled(!state.scanningLan);
        m_scanBtn.Content(box_value(state.scanningLan ? L"扫描中…" : L"扫描局域网"));
    }
    if (m_installScanBtn)
    {
        m_installScanBtn.IsEnabled(!state.scanningLan && !state.installingCompanion);
        m_installScanBtn.Content(box_value(state.scanningLan ? L"扫描中…" : L"扫描 ADB"));
    }
    if (m_installCompanionBtn)
    {
        m_installCompanionBtn.IsEnabled(!state.installingCompanion);
        m_installCompanionBtn.Content(box_value(state.installingCompanion ? L"安装中…" : L"一键安装 App"));
    }
    std::wstring installStatus(state.installStatus);
    if (m_installStatusText && installStatus != m_lastInstallStatus)
    {
        m_lastInstallStatus = installStatus;
        if (installStatus.empty())
        {
            m_installStatusText.Visibility(Visibility::Collapsed);
        }
        else
        {
            m_installStatusText.Text(hstring(installStatus));
            m_installStatusText.Visibility(Visibility::Visible);
            if (installStatus.rfind(L"安装成功", 0) == 0)
            {
                if (m_lanAddressField) m_lanAddressField.Text(Config::LanAddress().value_or(L""));
                if (m_tokenField) m_tokenField.Password(Config::BleToken());
            }
            ResizeToContent();
        }
    }
    if (!presetsJson.empty() && presetsJson != m_lastPresetsJson)
    {
        m_lastPresetsJson = presetsJson;
        m_store.LoadFromJson(presetsJson);
        RebuildPresetList();
    }
    if (scanResultsJson != m_lastScanJson)
    {
        m_lastScanJson = scanResultsJson;
        RebuildScanResults(scanResultsJson);
    }
}

void SettingsWindow::RebuildScanResults(std::string const& json)
{
    if (m_scanResultsPanel) m_scanResultsPanel.Children().Clear();
    if (m_lanScanResultsPanel) m_lanScanResultsPanel.Children().Clear();
    if (m_installScanResultsPanel) m_installScanResultsPanel.Children().Clear();

    bool isLanDiscovery = json.find("\"kind\":\"lan\"") != std::string::npos;
    size_t pos = 0;
    while ((pos = json.find("\"ip\":\"", pos)) != std::string::npos)
    {
        pos += 6;
        auto endIp = json.find('"', pos);
        if (endIp == std::string::npos) break;
        std::string ip = json.substr(pos, endIp - pos);
        std::string model = isLanDiscovery ? "GProControl 伴侣" : "ADB 设备";
        auto mPos = json.find("\"model\":\"", endIp);
        if (mPos != std::string::npos)
        {
            mPos += 9;
            auto endM = json.find('"', mPos);
            if (endM != std::string::npos) model = json.substr(mPos, endM - mPos);
        }
        std::wstring ipW = Config::Utf8ToWide(ip);
        std::wstring label = L"发现设备：" + ipW + L" (" + Config::Utf8ToWide(model) + L") — 点击填入";

        if (isLanDiscovery)
        {
            if (m_lanScanResultsPanel)
            {
                Button itemBtn;
                itemBtn.Content(box_value(label));
                itemBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
                itemBtn.Click([this, ipW](auto const&, auto const&) {
                    if (m_lanAddressField) m_lanAddressField.Text(ipW + L":27892");
                });
                m_lanScanResultsPanel.Children().Append(itemBtn);
            }
        }
        else
        {
            if (m_scanResultsPanel)
            {
                Button itemBtn;
                itemBtn.Content(box_value(label));
                itemBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
                itemBtn.Click([this, ipW](auto const&, auto const&) {
                    if (m_addressField) m_addressField.Text(ipW);
                });
                m_scanResultsPanel.Children().Append(itemBtn);
            }
            if (m_installScanResultsPanel)
            {
                Button itemBtn;
                itemBtn.Content(box_value(label));
                itemBtn.HorizontalAlignment(HorizontalAlignment::Stretch);
                itemBtn.Click([this, ipW](auto const&, auto const&) {
                    if (m_installIpField) m_installIpField.Text(ipW);
                });
                m_installScanResultsPanel.Children().Append(itemBtn);
            }
        }
        pos = endIp + 1;
    }
    if (!json.empty() && !isLanDiscovery && NetworkScan::HasLocalProxyOrTun())
    {
        auto appendProxyHint = [](StackPanel const& panel) {
            if (!panel) return;
            TextBlock hint;
            hint.Text(L"提示：检测到本机开启了代理/虚拟网卡，若扫描不全或 ADB 无法连接，请暂时关闭代理或将局域网网段加入直连绕过。");
            hint.FontSize(12);
            hint.TextWrapping(TextWrapping::Wrap);
            hint.Foreground(SolidColorBrush(winrt::Windows::UI::ColorHelper::FromArgb(255, 252, 211, 77)));
            panel.Children().Append(hint);
        };
        appendProxyHint(m_scanResultsPanel);
        appendProxyHint(m_installScanResultsPanel);
    }
    if (m_scanResultsPanel)
        m_scanResultsPanel.Visibility(m_scanResultsPanel.Children().Size() > 0 ? Visibility::Visible : Visibility::Collapsed);
    if (m_lanScanResultsPanel)
        m_lanScanResultsPanel.Visibility(m_lanScanResultsPanel.Children().Size() > 0 ? Visibility::Visible : Visibility::Collapsed);
    if (m_installScanResultsPanel)
        m_installScanResultsPanel.Visibility(m_installScanResultsPanel.Children().Size() > 0 ? Visibility::Visible : Visibility::Collapsed);
    ResizeToContent();
}

void SettingsWindow::RebuildPresetList()
{
    m_syncingEditor = true;
    m_presetList.Items().Clear();
    int selectIdx = -1;
    auto const& presets = m_store.Presets();
    for (size_t i = 0; i < presets.size(); ++i)
    {
        auto const& p = presets[i];
        std::wstring row = Config::Utf8ToWide(p.name);
        if (!p.hotkey.Empty()) row += L"  (" + Config::Utf8ToWide(p.hotkey.FormatUtf8()) + L")";
        ListViewItem item;
        item.Content(box_value(row));
        item.MinHeight(32);
        item.Padding(Thickness{ 10, 4, 10, 4 });
        item.FontSize(13);
        m_presetList.Items().Append(item);
        if (p.id == m_selectedPresetId) selectIdx = static_cast<int>(i);
    }
    if (selectIdx < 0 && !presets.empty())
    {
        selectIdx = 0;
        m_selectedPresetId = presets.front().id;
    }
    if (selectIdx >= 0) m_presetList.SelectedIndex(selectIdx);
    m_syncingEditor = false;
    if (!m_selectedPresetId.empty()) LoadPresetIntoEditor(m_selectedPresetId);
}

void SettingsWindow::LoadPresetIntoEditor(std::string const& id)
{
    auto const* p = m_store.FindById(id);
    if (!p) return;
    m_selectedPresetId = id;
    m_syncingEditor = true;
    m_presetNameBox.Text(Config::Utf8ToWide(p->name));
    m_showQuickCheck.IsChecked(p->showInQuickPanel);
    m_optPicture.IsChecked(p->options.picture);
    m_optSync.IsChecked(p->options.displaySync);
    m_optGame.IsChecked(p->options.gameTools);
    m_optLight.IsChecked(p->options.screenLight);
    m_optAudio.IsChecked(p->options.audio);
    m_optSource.IsChecked(p->options.inputSource);

    int modIdx = 0;
    for (int i = 0; i < 5; ++i) if (kModChoices[i] == p->hotkey.modifiers) { modIdx = i; break; }
    m_hkModCombo.SelectedIndex(modIdx);
    int keyIdx = 0;
    auto const& keys = KeyChoices();
    for (size_t i = 0; i < keys.size(); ++i) if (keys[i].vk == p->hotkey.vkCode) { keyIdx = static_cast<int>(i); break; }
    m_hkKeyCombo.SelectedIndex(keyIdx);
    if (m_edSystemHdr)
        m_edSystemHdr.SelectedIndex(std::clamp(static_cast<int>(p->systemHdr), 0, 2));

    auto sharedOr = [&](char const* k, int def) {
        auto it = p->sharedValues.find(k);
        return it != p->sharedValues.end() ? it->second : def;
    };

    // Display Sync (320Hz / FreeSync Pro)
    m_edMode320.IsOn(sharedOr("mode_320", 0) == 1);
    m_edFreesync.IsOn(sharedOr("freesync", 0) == 1);

    // Game Tools
    m_edCrosshair.SelectedIndex(IndexOf(kCrosshairValues, sharedOr("crosshair", 0)));
    m_edDynCrosshair.IsOn(sharedOr("dynamic_crosshair", 0) == 1);
    m_edSniperScope.SelectedIndex(IndexOf(kSniperValues, sharedOr("sniper_scope", 0)));
    m_edSniperNight.IsOn(sharedOr("sniper_night", 0) == 1);
    m_edFpsCounter.SelectedIndex(IndexOf(kFpsValues, sharedOr("fps_counter", 0)));
    if (m_edFpsLegacy) m_edFpsLegacy.IsOn(sharedOr("fps_counter_legacy", 0) == 1);
    m_edGameTimer.SelectedIndex(IndexOf(kTimerValues, sharedOr("game_timer", 0)));
    if (m_edBlackStretch)
        m_edBlackStretch.SelectedIndex(IndexOf(kBlackStretchValues, sharedOr("black_stretch", 0), 0));
    m_edStopwatch.IsOn(sharedOr("stopwatch", 0) == 1);

    // Screen Light (26/32U) & Back RGB Atmosphere Light (25-model 27U)
    m_edLightMode.SelectedIndex(std::clamp(sharedOr("light_mode", 4), 0, 4));
    int lb = std::clamp(sharedOr("light_brightness", 9), 0, 14) + 1;
    m_edLightBright.Value(lb);
    m_edLightBrightText.Text(std::to_wstring(lb));
    m_edLightTemp.SelectedIndex(std::clamp(sharedOr("light_temp", 1), 0, 2));
    m_edLightColor.SelectedIndex(std::clamp(sharedOr("light_color", 0), 0, 4));
    if (m_edBackLightMode) m_edBackLightMode.SelectedIndex(std::clamp(sharedOr("back_light_mode", 0), 0, 5));
    if (m_edBackLightColor) m_edBackLightColor.SelectedIndex(std::clamp(sharedOr("back_light_color", 0), 0, 11));

    // Audio & Source
    m_edSoundOutput.SelectedIndex(IndexOf(kSoundOutputs, sharedOr("sound_output", 0)));
    m_edSource.SelectedIndex(IndexOf(kSources, sharedOr("source", 29)));
    int vol = std::clamp(sharedOr("volume", 20), 0, 100);
    m_edVolume.Value(vol);
    m_edVolumeText.Text(std::to_wstring(vol));
    m_edMuted.IsOn(sharedOr("muted", 0) == 1);

    m_syncingEditor = false;
    LoadSlotFieldsToEditor(m_editingHdrSlot);
    UpdateEditorCapabilityVisibility();
    UpdatePresetSectionVisibility();
}

void SettingsWindow::UpdateEditorLightModeVisibility()
{
    int lm = m_edLightMode ? m_edLightMode.SelectedIndex() : 4;
    if (m_edLightBrightRow)
        m_edLightBrightRow.Visibility((lm == 0 || lm == 2) ? Visibility::Visible : Visibility::Collapsed);
    if (m_edLightTemp)
        m_edLightTemp.Visibility(lm == 0 ? Visibility::Visible : Visibility::Collapsed);
    if (m_edLightColor)
        m_edLightColor.Visibility(lm == 2 ? Visibility::Visible : Visibility::Collapsed);

    int blm = m_edBackLightMode ? m_edBackLightMode.SelectedIndex() : 0;
    if (m_edBackLightColor)
        m_edBackLightColor.Visibility((blm == 1 || blm == 2) ? Visibility::Visible : Visibility::Collapsed);
}

void SettingsWindow::UpdateEditorCapabilityVisibility()
{
    bool backRgb = m_lastSnapshot.hasBackRgbLight;
    if (m_optLight) m_optLight.Content(box_value(backRgb ? L"氛围灯" : L"屏幕灯"));
    if (m_secLightHeader) m_secLightHeader.Text(backRgb ? L"背部氛围灯" : L"屏幕炫彩灯");
    if (m_edScreenLightPanel) m_edScreenLightPanel.Visibility(backRgb ? Visibility::Collapsed : Visibility::Visible);
    if (m_edBackLightPanel) m_edBackLightPanel.Visibility(backRgb ? Visibility::Visible : Visibility::Collapsed);
    if (m_edDynDef) m_edDynDef.Visibility(m_lastSnapshot.hasDynamicDefinition ? Visibility::Visible : Visibility::Collapsed);
    if (m_edBlackStretch) m_edBlackStretch.Visibility(m_lastSnapshot.hasBlackStretch ? Visibility::Visible : Visibility::Collapsed);
    if (m_edFpsCounter) m_edFpsCounter.Visibility(m_lastSnapshot.fpsBinaryOnly ? Visibility::Collapsed : Visibility::Visible);
    if (m_edFpsLegacy) m_edFpsLegacy.Visibility(m_lastSnapshot.fpsBinaryOnly ? Visibility::Visible : Visibility::Collapsed);
    if (m_edGameTimer) m_edGameTimer.Visibility(m_lastSnapshot.hasGameTimer ? Visibility::Visible : Visibility::Collapsed);
    if (m_edStopwatch) m_edStopwatch.Visibility(m_lastSnapshot.hasStopwatch ? Visibility::Visible : Visibility::Collapsed);
    if (m_edGameExtraRow)
        m_edGameExtraRow.Visibility((m_lastSnapshot.hasBlackStretch || m_lastSnapshot.hasStopwatch) ? Visibility::Visible : Visibility::Collapsed);
    if (m_modelHintInfo)
    {
        bool showHint = (m_lastSnapshot.effectiveModel == GPro::MonitorModel::Auto);
        m_modelHintInfo.IsOpen(showHint);
        m_modelHintInfo.Visibility(showHint ? Visibility::Visible : Visibility::Collapsed);
    }
    UpdateEditorLightModeVisibility();
}

void SettingsWindow::UpdatePresetSectionVisibility()
{
    auto isChecked = [](CheckBox const& box) {
        if (!box) return false;
        auto v = box.IsChecked();
        return v && v.Value();
    };
    bool pic = isChecked(m_optPicture);
    bool sync = isChecked(m_optSync);
    bool game = isChecked(m_optGame);
    bool light = isChecked(m_optLight);
    bool audio = isChecked(m_optAudio);
    bool source = isChecked(m_optSource);

    if (m_secPicture) m_secPicture.Visibility(pic ? Visibility::Visible : Visibility::Collapsed);
    if (m_secSync)    m_secSync.Visibility(sync ? Visibility::Visible : Visibility::Collapsed);
    if (m_secGame)    m_secGame.Visibility(game ? Visibility::Visible : Visibility::Collapsed);
    if (m_secLight)   m_secLight.Visibility(light ? Visibility::Visible : Visibility::Collapsed);
    if (m_secAudio)   m_secAudio.Visibility(audio ? Visibility::Visible : Visibility::Collapsed);
    if (m_secSource)  m_secSource.Visibility(source ? Visibility::Visible : Visibility::Collapsed);
    if (m_emptyOptHint)
    {
        bool any = pic || sync || game || light || audio || source;
        m_emptyOptHint.Visibility(any ? Visibility::Collapsed : Visibility::Visible);
    }
    if (m_appWindow && m_appWindow.IsVisible()) ResizeToContent();
}

void SettingsWindow::LoadSlotFieldsToEditor(bool hdrSlot)
{
    auto const* p = m_store.FindById(m_selectedPresetId);
    if (!p) return;
    m_slotSdrBtn.IsChecked(!hdrSlot);
    m_slotHdrBtn.IsChecked(hdrSlot);
    auto const& vals = hdrSlot ? p->hdrPicture.values : p->sdrPicture.values;

    auto getOr = [&](char const* k, int def) {
        auto it = vals.find(k);
        return it != vals.end() ? it->second : def;
    };

    int pm = getOr("picture_mode", hdrSlot ? 18 : 14);
    auto primary = GPro::PrimaryPictureMode(pm).value_or(14);
    m_edPicMode.SelectedIndex(primary == 10 ? 1 : primary == 9 ? 2 : 0);

    m_edLocalDimming.SelectedIndex(std::clamp(getOr("local_dimming", hdrSlot ? 2 : 0), 0, 3));

    int ct = getOr("color_temp", 1);
    m_edColorTemp.SelectedIndex(IndexOf(kColorTemps, ct, 1));
    m_edRgbSection.Visibility(ct == 3 ? Visibility::Visible : Visibility::Collapsed);
    int rGain = std::clamp(getOr("red_gain", 1024), 524, 1524);
    int gGain = std::clamp(getOr("green_gain", 1024), 524, 1524);
    int bGain = std::clamp(getOr("blue_gain", 1024), 524, 1524);
    m_edRedGain.Value(rGain);
    m_edGreenGain.Value(gGain);
    m_edBlueGain.Value(bGain);
    if (m_edRedGainBox) m_edRedGainBox.Text(std::to_wstring(rGain));
    if (m_edGreenGainBox) m_edGreenGainBox.Text(std::to_wstring(gGain));
    if (m_edBlueGainBox) m_edBlueGainBox.Text(std::to_wstring(bGain));

    m_edGamut.SelectedIndex(IndexOf(kGamuts, getOr("gamut", 0), 0));
    m_edResponse.SelectedIndex(IndexOf(kResponses, getOr("response_time", 2), 1));
    m_edMemc.SelectedIndex(IndexOf(kMemcValues, getOr("memc", 0), 0));

    m_edHdrTone.Visibility(hdrSlot ? Visibility::Visible : Visibility::Collapsed);
    m_edHdrTone.SelectedIndex(IndexOf(kHdrToneValues, getOr("hdr_tone_mapping", 0), 0));

    m_edLightSensor.IsOn(getOr("light_sensor", 0) == 1);
    m_edDynDef.Visibility(m_lastSnapshot.hasDynamicDefinition ? Visibility::Visible : Visibility::Collapsed);
    m_edDynDef.IsOn(getOr("dynamic_definition", 0) == 1);

    auto setSlider = [](Slider const& s, TextBlock const& t, int v) {
        s.Value(v);
        t.Text(std::to_wstring(v));
    };
    setSlider(m_edBacklight,  m_edBacklightText,  std::clamp(getOr("backlight", hdrSlot ? 80 : 50), 1, 100));
    setSlider(m_edBlackLevel, m_edBlackLevelText, std::clamp(getOr("black_level", 50), 0, 100));
    setSlider(m_edContrast,   m_edContrastText,   std::clamp(getOr("contrast", 50), 0, 100));
    setSlider(m_edSaturation, m_edSaturationText, std::clamp(getOr("saturation", 50), 0, 100));
    setSlider(m_edHue,        m_edHueText,        std::clamp(getOr("hue", 50), 0, 100));
    setSlider(m_edSharpness,  m_edSharpnessText,  std::clamp(getOr("sharpness", 0), 0, 100));
}

void SettingsWindow::SaveSlotFieldsFromEditor(bool hdrSlot)
{
    auto* p = m_store.FindById(m_selectedPresetId);
    if (!p) return;
    auto& slot = hdrSlot ? p->hdrPicture : p->sdrPicture;
    slot.populated = true;
    int pmIdx = std::clamp(m_edPicMode.SelectedIndex(), 0, 2);
    slot.values["picture_mode"] = hdrSlot ? kHdrModes[pmIdx] : kSdrModes[pmIdx];
    slot.values["local_dimming"] = std::clamp(m_edLocalDimming.SelectedIndex(), 0, 3);
    int ct = kColorTemps[std::clamp(m_edColorTemp.SelectedIndex(), 0, 4)];
    slot.values["color_temp"] = ct;
    if (ct == 3)
    {
        slot.values["red_gain"] = std::clamp(static_cast<int>(std::lround(m_edRedGain.Value())), 524, 1524);
        slot.values["green_gain"] = std::clamp(static_cast<int>(std::lround(m_edGreenGain.Value())), 524, 1524);
        slot.values["blue_gain"] = std::clamp(static_cast<int>(std::lround(m_edBlueGain.Value())), 524, 1524);
    }
    else
    {
        slot.values.erase("red_gain");
        slot.values.erase("green_gain");
        slot.values.erase("blue_gain");
    }
    slot.values["gamut"] = kGamuts[std::clamp(m_edGamut.SelectedIndex(), 0, 5)];
    slot.values["response_time"] = kResponses[std::clamp(m_edResponse.SelectedIndex(), 0, 2)];
    slot.values["memc"] = kMemcValues[std::clamp(m_edMemc.SelectedIndex(), 0, 3)];
    if (hdrSlot)
        slot.values["hdr_tone_mapping"] = kHdrToneValues[std::clamp(m_edHdrTone.SelectedIndex(), 0, 3)];
    slot.values["light_sensor"] = m_edLightSensor.IsOn() ? 1 : 0;
    if (m_lastSnapshot.hasDynamicDefinition)
        slot.values["dynamic_definition"] = m_edDynDef.IsOn() ? 1 : 0;
    else
        slot.values.erase("dynamic_definition");
    slot.values["backlight"] = std::clamp(static_cast<int>(std::lround(m_edBacklight.Value())), 1, 100);
    slot.values["black_level"] = std::clamp(static_cast<int>(std::lround(m_edBlackLevel.Value())), 0, 100);
    slot.values["contrast"] = std::clamp(static_cast<int>(std::lround(m_edContrast.Value())), 0, 100);
    slot.values["saturation"] = std::clamp(static_cast<int>(std::lround(m_edSaturation.Value())), 0, 100);
    slot.values["hue"] = std::clamp(static_cast<int>(std::lround(m_edHue.Value())), 0, 100);
    slot.values["sharpness"] = std::clamp(static_cast<int>(std::lround(m_edSharpness.Value())), 0, 100);
}

void SettingsWindow::SaveEditorToPreset()
{
    auto* p = m_store.FindById(m_selectedPresetId);
    if (!p) return;
    auto nameUtf8 = Config::WideToUtf8(std::wstring(m_presetNameBox.Text()));
    if (!nameUtf8.empty()) p->name = nameUtf8;
    auto checked = [](CheckBox const& box) {
        auto v = box.IsChecked();
        return v && v.Value();
    };
    p->showInQuickPanel    = checked(m_showQuickCheck);
    p->options.picture     = checked(m_optPicture);
    p->options.displaySync = checked(m_optSync);
    p->options.gameTools   = checked(m_optGame);
    p->options.screenLight = checked(m_optLight);
    p->options.audio       = checked(m_optAudio);
    p->options.inputSource = checked(m_optSource);

    int modIdx = std::clamp(m_hkModCombo.SelectedIndex(), 0, 4);
    int keyIdx = std::clamp(m_hkKeyCombo.SelectedIndex(), 0, static_cast<int>(KeyChoices().size()) - 1);
    p->hotkey.modifiers = kModChoices[modIdx];
    p->hotkey.vkCode = (modIdx == 0) ? 0 : KeyChoices()[keyIdx].vk;
    if (m_edSystemHdr)
        p->systemHdr = static_cast<GPro::SystemHdrAction>(std::clamp(m_edSystemHdr.SelectedIndex(), 0, 2));

    // Display Sync
    p->sharedValues["mode_320"] = m_edMode320.IsOn() ? 1 : 0;
    p->sharedValues["freesync"] = m_edFreesync.IsOn() ? 1 : 0;

    // Game Tools
    p->sharedValues["crosshair"] = kCrosshairValues[std::clamp(m_edCrosshair.SelectedIndex(), 0, 5)];
    p->sharedValues["dynamic_crosshair"] = m_edDynCrosshair.IsOn() ? 1 : 0;
    p->sharedValues["sniper_scope"] = kSniperValues[std::clamp(m_edSniperScope.SelectedIndex(), 0, 5)];
    p->sharedValues["sniper_night"] = m_edSniperNight.IsOn() ? 1 : 0;
    if (m_lastSnapshot.fpsBinaryOnly && m_edFpsLegacy)
    {
        p->sharedValues["fps_counter_legacy"] = m_edFpsLegacy.IsOn() ? 1 : 0;
        p->sharedValues.erase("fps_counter");
    }
    else
    {
        p->sharedValues["fps_counter"] = kFpsValues[std::clamp(m_edFpsCounter.SelectedIndex(), 0, 2)];
        p->sharedValues.erase("fps_counter_legacy");
    }
    if (m_lastSnapshot.hasGameTimer)
        p->sharedValues["game_timer"] = kTimerValues[std::clamp(m_edGameTimer.SelectedIndex(), 0, 4)];
    else
        p->sharedValues.erase("game_timer");
    if (m_lastSnapshot.hasBlackStretch && m_edBlackStretch)
        p->sharedValues["black_stretch"] = kBlackStretchValues[std::clamp(m_edBlackStretch.SelectedIndex(), 0, 3)];
    else
        p->sharedValues.erase("black_stretch");
    if (m_lastSnapshot.hasStopwatch)
        p->sharedValues["stopwatch"] = m_edStopwatch.IsOn() ? 1 : 0;
    else
        p->sharedValues.erase("stopwatch");

    // Screen Light (26/32U) vs Back RGB Atmosphere Light (25-model 27U) — erase stale opposite & inactive sub-keys!
    if (m_lastSnapshot.hasBackRgbLight && m_edBackLightMode && m_edBackLightColor)
    {
        int blm = std::clamp(m_edBackLightMode.SelectedIndex(), 0, 5);
        p->sharedValues["back_light_mode"] = blm;
        if (blm == 1 || blm == 2)
            p->sharedValues["back_light_color"] = std::clamp(m_edBackLightColor.SelectedIndex(), 0, 11);
        else
            p->sharedValues.erase("back_light_color");
        p->sharedValues.erase("light_mode");
        p->sharedValues.erase("light_brightness");
        p->sharedValues.erase("light_temp");
        p->sharedValues.erase("light_color");
    }
    else
    {
        int lm = std::clamp(m_edLightMode.SelectedIndex(), 0, 4);
        p->sharedValues["light_mode"] = lm;
        if (lm == 0 || lm == 2)
            p->sharedValues["light_brightness"] = std::clamp(static_cast<int>(std::lround(m_edLightBright.Value())) - 1, 0, 14);
        else
            p->sharedValues.erase("light_brightness");
        if (lm == 0)
            p->sharedValues["light_temp"] = std::clamp(m_edLightTemp.SelectedIndex(), 0, 2);
        else
            p->sharedValues.erase("light_temp");
        if (lm == 2)
            p->sharedValues["light_color"] = std::clamp(m_edLightColor.SelectedIndex(), 0, 4);
        else
            p->sharedValues.erase("light_color");
        p->sharedValues.erase("back_light_mode");
        p->sharedValues.erase("back_light_color");
    }

    // Audio & Source
    p->sharedValues["sound_output"] = kSoundOutputs[std::clamp(m_edSoundOutput.SelectedIndex(), 0, 2)];
    p->sharedValues["source"] = kSources[std::clamp(m_edSource.SelectedIndex(), 0, 3)];
    p->sharedValues["volume"] = std::clamp(static_cast<int>(std::lround(m_edVolume.Value())), 0, 100);
    p->sharedValues["muted"] = m_edMuted.IsOn() ? 1 : 0;

    SaveSlotFieldsFromEditor(m_editingHdrSlot);

    if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
    RebuildPresetList();
    m_presetInfo.Message(L"预设已保存，全局快捷键已同步更新。");
    m_presetInfo.Visibility(Visibility::Visible);
    m_presetInfo.IsOpen(true);
}

void SettingsWindow::ShowPresetActionFeedback(InfoBarSeverity severity, std::wstring const& message)
{
    if (!m_presetActionInfo) return;
    m_presetActionInfo.Severity(severity);
    m_presetActionInfo.Message(hstring(message));
    m_presetActionInfo.Visibility(Visibility::Visible);
    m_presetActionInfo.IsOpen(true);
    ResizeToContent();
}

void SettingsWindow::CopySelectedShareCode()
{
    if (m_selectedPresetId.empty())
    {
        ShowPresetActionFeedback(InfoBarSeverity::Warning, L"请先在列表中选择一条预设。");
        return;
    }
    auto const* p = m_store.FindById(m_selectedPresetId);
    if (!p)
    {
        ShowPresetActionFeedback(InfoBarSeverity::Warning, L"未找到当前选中的预设。");
        return;
    }
    std::string shareText = m_store.ExportShareText(
        m_selectedPresetId, m_lastSnapshot.effectiveModel, m_lastSnapshot.monitor.osMajor);
    if (shareText.empty())
    {
        ShowPresetActionFeedback(InfoBarSeverity::Error, L"生成分享码失败。");
        return;
    }
    std::wstring shareTextW = Config::Utf8ToWide(shareText);
    if (SetClipboardTextW(m_hwnd, shareTextW))
    {
        std::wstring msg = L"已复制「" + Config::Utf8ToWide(p->name) + L"」分享码（" +
            std::to_wstring(shareTextW.size()) + L" 字），可直接粘贴到评论区或群聊。";
        ShowPresetActionFeedback(InfoBarSeverity::Success, msg);
    }
    else
    {
        ShowPresetActionFeedback(InfoBarSeverity::Error, L"写入剪贴板失败，请稍后重试。");
    }
}

void SettingsWindow::ImportShareCodeFromInput()
{
    if (!m_shareCodeInput) return;
    std::wstring rawW(m_shareCodeInput.Text());
    std::string rawUtf8 = Config::WideToUtf8(rawW);
    auto res = m_store.ImportFromShareCode(
        rawUtf8, m_lastSnapshot.effectiveModel, m_lastSnapshot.monitor.osMajor);
    if (!res.ok)
    {
        ShowPresetActionFeedback(InfoBarSeverity::Error, Config::Utf8ToWide(res.error));
        return;
    }
    m_selectedPresetId = res.importedIds.front();
    if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
    RebuildPresetList();
    m_shareCodeInput.Text(L"");
    if (m_shareImportCard) m_shareImportCard.Visibility(Visibility::Collapsed);
    auto sev = (res.modelMismatch || res.osMismatch || res.droppedUnsupportedKeys > 0)
        ? InfoBarSeverity::Warning : InfoBarSeverity::Success;
    ShowPresetActionFeedback(sev, FormatImportMessageW(res));
}

void SettingsWindow::ExportPresetsFile()
{
    if (m_store.Presets().empty())
    {
        ShowPresetActionFeedback(InfoBarSeverity::Warning, L"当前没有可导出的预设。");
        return;
    }
    auto pathOpt = PickSaveJsonPath(m_hwnd, L"gpro-presets.json");
    if (!pathOpt) return;

    std::string json = m_store.ExportPresetsToJson(
        {}, m_lastSnapshot.effectiveModel, m_lastSnapshot.monitor.osMajor);
    std::filesystem::path fsPath(*pathOpt);
    std::ofstream out(fsPath, std::ios::binary | std::ios::trunc);
    if (!out)
    {
        ShowPresetActionFeedback(InfoBarSeverity::Error, L"无法写入导出文件，请检查路径权限。");
        return;
    }
    out.write(json.data(), static_cast<std::streamsize>(json.size()));
    out.flush();
    if (!out.good())
    {
        ShowPresetActionFeedback(InfoBarSeverity::Error, L"写入导出文件失败。");
        return;
    }
    std::wstring msg = L"已导出 " + std::to_wstring(m_store.Presets().size()) +
        L" 条预设至：" + fsPath.filename().wstring();
    ShowPresetActionFeedback(InfoBarSeverity::Success, msg);
}

void SettingsWindow::ImportPresetsFile()
{
    auto pathOpt = PickOpenJsonPath(m_hwnd);
    if (!pathOpt) return;

    std::filesystem::path fsPath(*pathOpt);
    std::error_code ec;
    auto size = std::filesystem::file_size(fsPath, ec);
    if (ec || size > 1024 * 1024)
    {
        ShowPresetActionFeedback(InfoBarSeverity::Error,
            ec ? L"无法读取预设文件。" : L"文件过大（上限 1 MB），请选择有效的预设 JSON 文件。");
        return;
    }
    std::ifstream in(fsPath, std::ios::binary);
    if (!in)
    {
        ShowPresetActionFeedback(InfoBarSeverity::Error, L"无法打开预设文件。");
        return;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    auto res = m_store.ImportFromJson(
        ss.str(), m_lastSnapshot.effectiveModel, m_lastSnapshot.monitor.osMajor);
    if (!res.ok)
    {
        ShowPresetActionFeedback(InfoBarSeverity::Error, Config::Utf8ToWide(res.error));
        return;
    }
    m_selectedPresetId = res.importedIds.front();
    if (OnSavePresetsJson) OnSavePresetsJson(m_store.SaveToJson());
    RebuildPresetList();
    auto sev = (res.modelMismatch || res.osMismatch || res.droppedUnsupportedKeys > 0)
        ? InfoBarSeverity::Warning : InfoBarSeverity::Success;
    ShowPresetActionFeedback(sev, FormatImportMessageW(res));
}

void SettingsWindow::RefreshDisplaysList()
{
    m_syncingSystem = true;
    m_displays = HdrMonitor::EnumerateDisplays();
    m_hdrDisplayCombo.Items().Clear();

    std::wstring autoLabel = L"自动识别小米系显示器（未检测到直连）";
    if (auto autoTarget = HdrMonitor::ResolveTargetDisplay(m_displays, L""))
    {
        std::wstring slot = autoTarget->deviceName;
        if (auto slash = slot.rfind(L'\\'); slash != std::wstring::npos)
            slot = slot.substr(slash + 1);
        std::wstring shortName = !autoTarget->friendlyName.empty() ? autoTarget->friendlyName : autoTarget->productCode;
        if (!shortName.empty() && !slot.empty())
            autoLabel = L"自动识别小米系显示器（当前：" + shortName + L" · " + slot + L"）";
        else if (!shortName.empty())
            autoLabel = L"自动识别小米系显示器（当前：" + shortName + L"）";
    }
    m_hdrDisplayCombo.Items().Append(box_value(autoLabel));

    auto configured = Config::HdrTargetDisplayId();
    auto configuredLower = configured;
    for (auto& ch : configuredLower) ch = static_cast<wchar_t>(towlower(ch));

    int sel = 0;
    bool matchedConfigured = false;
    for (size_t i = 0; i < m_displays.size(); ++i)
    {
        m_hdrDisplayCombo.Items().Append(box_value(m_displays[i].label));
        if (!configuredLower.empty())
        {
            auto idLower = m_displays[i].deviceId;
            for (auto& ch : idLower) ch = static_cast<wchar_t>(towlower(ch));
            if (idLower == configuredLower)
            {
                sel = static_cast<int>(i) + 1;
                matchedConfigured = true;
            }
        }
    }
    if (!configured.empty() && !matchedConfigured)
    {
        m_hdrDisplayCombo.Items().Append(box_value(L"已选定的显示器（当前未连接）"));
        sel = static_cast<int>(m_displays.size()) + 1;
    }
    m_hdrDisplayCombo.SelectedIndex(sel);
    m_syncingSystem = false;
}

void SettingsWindow::SyncSystemSwitches()
{
    m_syncingSystem = true;
    if (m_monitorModelCombo)
    {
        auto model = GPro::ParseMonitorModel(Config::MonitorModelOverride());
        int idx = 0;
        if (model == GPro::MonitorModel::RedmiGPro27U_2025) idx = 1;
        else if (model == GPro::MonitorModel::RedmiGPro27U_2026) idx = 2;
        else if (model == GPro::MonitorModel::RedmiGPro32U_2026) idx = 3;
        m_monitorModelCombo.SelectedIndex(idx);
    }
    if (m_detectedModelText && m_lastSnapshot.detectedModelDetail[0] != L'\0')
    {
        m_detectedModelText.Text(hstring(L"当前自动识别：" + std::wstring(m_lastSnapshot.detectedModelDetail)));
    }
    m_hdrAutoPresetSwitch.IsOn(Config::HdrAutoFollowPreset());
    m_volumeKeyModeCombo.SelectedIndex(Config::VolumeKeyCaptureMode());
    if (m_syncSystemBrightnessSwitch)
    {
        bool enabled = Config::SyncSystemBrightness();
        m_syncSystemBrightnessSwitch.IsOn(enabled);
        auto applyAvailability = [this](bool available) {
            bool currentEnabled = Config::SyncSystemBrightness();
            bool canToggle = available || currentEnabled;
            if (m_syncSystemBrightnessSwitch)
                m_syncSystemBrightnessSwitch.IsEnabled(canToggle);
            if (m_systemBrightnessTitle)
                m_systemBrightnessTitle.Opacity(canToggle ? 1.0 : 0.45);
            if (m_systemBrightnessHintText)
            {
                m_systemBrightnessHintText.Opacity(canToggle ? 1.0 : 0.65);
                m_systemBrightnessHintText.Text(available
                    ? L"已检测到 WMI 亮度接口：拖动系统亮度滑块或按快捷键时同步调节背光（需保持内置屏开启/扩展）。"
                    : L"当前设备未检测到系统原生亮度接口（通常仅笔记本/一体机内置屏支持）。");
            }
        };
        if (m_cachedSystemBrightnessAvailable.has_value())
        {
            applyAvailability(*m_cachedSystemBrightnessAvailable);
        }
        else
        {
            m_syncSystemBrightnessSwitch.IsEnabled(enabled);
            if (m_systemBrightnessTitle)
                m_systemBrightnessTitle.Opacity(enabled ? 1.0 : 0.45);
            if (m_systemBrightnessHintText)
            {
                m_systemBrightnessHintText.Opacity(enabled ? 1.0 : 0.65);
                m_systemBrightnessHintText.Text(L"正在检测系统原生亮度接口…");
            }
        }

        uint64_t gen = ++m_brightnessProbeGen;
        auto dq = m_window ? m_window.DispatcherQueue() : nullptr;
        auto alive = m_alive;
        if (dq)
        {
            SystemBrightnessMonitor::ProbeAvailabilityAsync([this, alive, dq, gen](bool available) {
                dq.TryEnqueue([this, alive, gen, available] {
                    if (!alive->load() || gen != m_brightnessProbeGen.load()) return;
                    m_cachedSystemBrightnessAvailable = available;
                    bool currentEnabled = Config::SyncSystemBrightness();
                    bool canToggle = available || currentEnabled;
                    if (m_syncSystemBrightnessSwitch)
                        m_syncSystemBrightnessSwitch.IsEnabled(canToggle);
                    if (m_systemBrightnessTitle)
                        m_systemBrightnessTitle.Opacity(canToggle ? 1.0 : 0.45);
                    if (m_systemBrightnessHintText)
                    {
                        m_systemBrightnessHintText.Opacity(canToggle ? 1.0 : 0.65);
                        m_systemBrightnessHintText.Text(available
                            ? L"已检测到 WMI 亮度接口：拖动系统亮度滑块或按快捷键时同步调节背光（需保持内置屏开启/扩展）。"
                            : L"当前设备未检测到系统原生亮度接口（通常仅笔记本/一体机内置屏支持）。");
                    }
                    if (IsVisible()) ResizeToContent();
                });
            });
        }
    }
    m_startupSwitch.IsOn(Startup::IsEnabled().value_or(false));
    if (m_autoUpdateSwitch) m_autoUpdateSwitch.IsOn(Config::AutoCheckUpdates());
    m_syncingMic = true;
    bool micOn = Config::MicStreamEnabled();
    if (m_tvMicSwitch) m_tvMicSwitch.IsOn(micOn);
    if (m_tvMicDetailsPanel) m_tvMicDetailsPanel.Visibility(micOn ? Visibility::Visible : Visibility::Collapsed);
    int gainPct = Config::MicStreamGainPercent();
    int gainDb = std::clamp(static_cast<int>(std::lround(20.0 * std::log10(std::clamp(static_cast<double>(gainPct), 100.0, 25119.0) / 100.0))), 0, 48);
    if (m_tvMicGainSlider) m_tvMicGainSlider.Value(gainDb);
    if (m_tvMicGainText) m_tvMicGainText.Text(hstring(L"+" + std::to_wstring(gainDb) + L" dB"));
    if (m_tvMicPinQuickCheck) m_tvMicPinQuickCheck.IsChecked(Config::MicStreamPinQuick());
    if (m_tvMicHkModCombo && m_tvMicHkKeyCombo)
    {
        uint32_t mod = Config::MicStreamHotkeyMod();
        uint32_t vk = Config::MicStreamHotkeyVk();
        int modIdx = 0;
        for (int i = 0; i < static_cast<int>(std::size(kModChoices)); ++i)
        {
            if (kModChoices[i] == mod) { modIdx = i; break; }
        }
        int keyIdx = 0;
        auto const& keys = KeyChoices();
        for (size_t i = 0; i < keys.size(); ++i)
        {
            if (keys[i].vk == vk) { keyIdx = static_cast<int>(i); break; }
        }
        m_tvMicHkModCombo.SelectedIndex(modIdx);
        m_tvMicHkKeyCombo.SelectedIndex(keyIdx);
    }
    RefreshMicOutputDevices();
    m_syncingMic = false;
    m_syncingSystem = false;
    RefreshDisplaysList();
}

void SettingsWindow::Show(int initialTab)
{
    SyncSystemSwitches();
    UpdateEditorCapabilityVisibility();
    bool wasVisible = m_appWindow.IsVisible();
    if (!wasVisible)
    {
        auto adbAddr = Config::DeviceAddress().value_or(L"");
        auto lanAddr = Config::LanAddress().value_or(L"");
        m_addressField.Text(adbAddr);
        if (m_lanAddressField) m_lanAddressField.Text(lanAddr);
        if (m_installIpField)
        {
            std::wstring ipOnly = !adbAddr.empty() ? adbAddr : lanAddr;
            auto colon = ipOnly.find(L':');
            if (colon != std::wstring::npos) ipOnly = ipOnly.substr(0, colon);
            m_installIpField.Text(ipOnly);
        }
        m_tokenField.Password(Config::BleToken());
        auto mode = Config::Mode();
        int modeIdx = (mode == Config::ConnectionMode::Lan) ? 0 : (mode == Config::ConnectionMode::Bluetooth ? 1 : 2);
        m_mode.SelectedIndex(modeIdx);
        ChangeMode();
        m_errorInfo.IsOpen(false);
        m_errorInfo.Visibility(Visibility::Collapsed);
        m_presetInfo.IsOpen(false);
        m_presetInfo.Visibility(Visibility::Collapsed);
        if (m_presetActionInfo)
        {
            m_presetActionInfo.IsOpen(false);
            m_presetActionInfo.Visibility(Visibility::Collapsed);
        }
        if (m_shareImportCard) m_shareImportCard.Visibility(Visibility::Collapsed);
        if (m_tv4kConfirmBar) m_tv4kConfirmBar.Visibility(Visibility::Collapsed);
        PrefillTvAdbAddress();
        SelectTab(initialTab);
        ResizeToContent();
        CenterOnScreen();
    }
    else
    {
        SelectTab(initialTab);
    }
    m_appWindow.Show();
    m_window.Activate();
    SetForegroundWindow(m_hwnd);
    ResizeToContent();
    if (!wasVisible) CenterOnScreen();
    else EnsureOnScreen();
}

void SettingsWindow::Hide() { m_appWindow.Hide(); }

void SettingsWindow::ResizeToContent()
{
    if (!m_root || !m_appWindow || !m_hwnd) return;
    constexpr float widthDip = 560.0f;
    m_root.Measure({ widthDip, std::numeric_limits<float>::infinity() });
    UINT dpi = GetDpiForWindow(m_hwnd);
    double scale = dpi == 0 ? 1.0 : static_cast<double>(dpi) / 96.0;
    auto height = std::clamp(m_root.DesiredSize().Height, 400.0f, 700.0f);
    MONITORINFO monitor{ sizeof(monitor) };
    if (GetMonitorInfoW(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
    {
        float maxH = static_cast<float>((monitor.rcWork.bottom - monitor.rcWork.top) / scale - 60.0);
        height = std::min(height, std::max(320.0f, maxH));
    }
    m_appWindow.ResizeClient({ static_cast<int>(std::ceil(widthDip * scale)), static_cast<int>(std::ceil(height * scale)) });
}

void SettingsWindow::CenterOnScreen()
{
    if (!m_appWindow) return;
    POINT cursor{}; GetCursorPos(&cursor);
    MONITORINFO info{ sizeof(info) };
    if (!GetMonitorInfoW(MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST), &info)) return;
    auto size = m_appWindow.Size();
    int x = info.rcWork.left + (info.rcWork.right - info.rcWork.left - size.Width) / 2;
    int y = info.rcWork.top + (info.rcWork.bottom - info.rcWork.top - size.Height) / 2;
    int maxX = std::max<int>(info.rcWork.left, info.rcWork.right - size.Width);
    int maxY = std::max<int>(info.rcWork.top, info.rcWork.bottom - size.Height);
    m_appWindow.Move({ std::clamp(x, static_cast<int>(info.rcWork.left), maxX),
                       std::clamp(y, static_cast<int>(info.rcWork.top), maxY) });
}

void SettingsWindow::EnsureOnScreen()
{
    if (!m_appWindow || !m_hwnd) return;
    MONITORINFO info{ sizeof(info) };
    if (!GetMonitorInfoW(MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST), &info)) return;
    auto pos = m_appWindow.Position();
    auto size = m_appWindow.Size();
    int maxX = std::max<int>(info.rcWork.left, info.rcWork.right - size.Width);
    int maxY = std::max<int>(info.rcWork.top, info.rcWork.bottom - size.Height);
    int clampedX = std::clamp(pos.X, static_cast<int>(info.rcWork.left), maxX);
    int clampedY = std::clamp(pos.Y, static_cast<int>(info.rcWork.top), maxY);
    if (clampedX != pos.X || clampedY != pos.Y)
        m_appWindow.Move({ clampedX, clampedY });
}

void SettingsWindow::ScheduleDisplayRelayout()
{
    if (m_relayoutPending) return;
    auto dq = m_window ? m_window.DispatcherQueue() : nullptr;
    if (!dq) return;
    m_relayoutPending = true;
    dq.TryEnqueue([this] {
        m_relayoutPending = false;
        RelayoutForDisplayChange();
    });
}

void SettingsWindow::RelayoutForDisplayChange()
{
    if (!m_appWindow || !m_hwnd || !IsVisible()) return;
    ResizeToContent();
    EnsureOnScreen();
    SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    if (m_root) m_root.UpdateLayout();
}
