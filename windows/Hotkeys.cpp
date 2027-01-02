#include "pch.h"

#include "Hotkeys.h"
#include "Config.h"
#include "Log.h"

namespace
{
    constexpr int kBaseHotkeyId = 4100;
    constexpr int kCyclePresetHotkeyId = 4099;
    constexpr int kToggleMicHotkeyId = 4098;
}

void HotkeyManager::UnregisterAll()
{
    if (!m_hwnd)
    {
        m_idToAction.clear();
        return;
    }
    for (auto const& [id, _] : m_idToAction)
        UnregisterHotKey(m_hwnd, id);
    m_idToAction.clear();
}

void HotkeyManager::SyncFromPresets(std::vector<GPro::PresetGroup> const& presets)
{
    UnregisterAll();
    if (!m_hwnd) return;

    // Built-in cycle preset hotkey: Ctrl+Alt+P
    if (RegisterHotKey(m_hwnd, kCyclePresetHotkeyId, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'P'))
    {
        m_idToAction[kCyclePresetHotkeyId] = "__cycle__";
    }

    // Optional user-configured microphone mute hotkey (only registered when mic is enabled)
    if (Config::MicStreamEnabled())
    {
        uint32_t micMod = Config::MicStreamHotkeyMod();
        uint32_t micVk = Config::MicStreamHotkeyVk();
        if (micMod != 0 && micVk != 0)
        {
            if (RegisterHotKey(m_hwnd, kToggleMicHotkeyId, static_cast<UINT>(micMod) | MOD_NOREPEAT, static_cast<UINT>(micVk)))
            {
                m_idToAction[kToggleMicHotkeyId] = "__toggle_mic_mute__";
            }
        }
    }

    int nextId = kBaseHotkeyId;
    for (auto const& preset : presets)
    {
        if (preset.hotkey.Empty()) continue;
        UINT mods = static_cast<UINT>(preset.hotkey.modifiers) | MOD_NOREPEAT;
        UINT vk = static_cast<UINT>(preset.hotkey.vkCode);
        if (RegisterHotKey(m_hwnd, nextId, mods, vk))
        {
            m_idToAction[nextId] = preset.id;
            ++nextId;
        }
        else
        {
            Log::Line(L"Failed to register global hotkey for preset");
        }
    }
}

std::string HotkeyManager::ResolveAction(int hotkeyId) const
{
    auto it = m_idToAction.find(hotkeyId);
    return it == m_idToAction.end() ? std::string{} : it->second;
}
