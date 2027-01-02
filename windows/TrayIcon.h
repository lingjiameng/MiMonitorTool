#pragma once

#include <windows.h>

#include <functional>
#include <string>
#include <utility>
#include <vector>

inline constexpr wchar_t kTrayWindowClass[] = L"GProControlTrayWindow";
inline constexpr UINT kTrayShowPanelMessage = WM_APP + 100;
inline constexpr UINT kTrayCallbackMessage  = WM_APP + 101;
inline constexpr UINT kTrayIconId = 1;

enum class TrayVisualState
{
    Online,
    Offline,
    NotConfigured,
    AdbMissing,
};

enum class TrayMicBadge
{
    None,
    Live,
    Muted,
};

struct TrayPresetMenuEntry
{
    std::string id;
    std::wstring label;
    bool active{ false };
};

class TrayIcon
{
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon(TrayIcon const&) = delete;
    TrayIcon& operator=(TrayIcon const&) = delete;

    bool Install(
        std::function<void()> onActivate,
        std::function<void(int)> onCommand,
        std::function<void(std::string const&)> onPresetSelect);
    void Remove();
    void SetVisualState(TrayVisualState state, std::wstring const& tooltip, TrayMicBadge micBadge = TrayMicBadge::None);
    void SetPresetMenuEntries(std::vector<TrayPresetMenuEntry> entries);
    HWND Window() const { return m_window; }
    static bool GetIconRect(HWND window, RECT& rect);

private:
    static LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    void OnTrayEvent(UINT event);
    void ShowContextMenu();
    void UpdateIcon();
    void UpdateTheme();
    HICON RenderIcon() const;

    HWND m_window{ nullptr };
    HICON m_icon{ nullptr };
    TrayVisualState m_state{ TrayVisualState::NotConfigured };
    TrayMicBadge m_micBadge{ TrayMicBadge::None };
    std::wstring m_tooltip{ L"GProControl" };
    bool m_installed{ false };
    bool m_darkTaskbar{ false };
    std::vector<TrayPresetMenuEntry> m_presetEntries;
    std::function<void()> m_onActivate;
    std::function<void(int)> m_onCommand;
    std::function<void(std::string const&)> m_onPresetSelect;
};
