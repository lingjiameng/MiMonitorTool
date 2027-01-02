import SwiftUI

struct RemotePanelView: View {
    @ObservedObject var state: AppState

    var body: some View {
        VStack(spacing: 12) {
            // Top bar: Power / Home / Menu
            HStack(spacing: 8) {
                RemoteActionButton(title: "电源", icon: "power", tint: .red, disabled: !state.online) {
                    state.sendRemoteKey("KEYCODE_POWER")
                }
                RemoteActionButton(title: "主页", icon: "house.fill", disabled: !state.online) {
                    state.sendRemoteKey("KEYCODE_HOME")
                }
                RemoteActionButton(title: "菜单", icon: "line.3.horizontal", disabled: !state.online) {
                    state.sendRemoteKey("KEYCODE_MENU")
                }
            }

            // D-Pad Card
            GProGroupBox(padding: 12) {
                VStack(spacing: 8) {
                    RemoteDpadButton(symbol: "chevron.up", disabled: !state.online) {
                        state.sendRemoteKey("KEYCODE_DPAD_UP")
                    }
                    HStack(spacing: 10) {
                        RemoteDpadButton(symbol: "chevron.left", disabled: !state.online) {
                            state.sendRemoteKey("KEYCODE_DPAD_LEFT")
                        }
                        RemoteOkButton(disabled: !state.online) {
                            state.sendRemoteKey("KEYCODE_DPAD_CENTER")
                        }
                        RemoteDpadButton(symbol: "chevron.right", disabled: !state.online) {
                            state.sendRemoteKey("KEYCODE_DPAD_RIGHT")
                        }
                    }
                    RemoteDpadButton(symbol: "chevron.down", disabled: !state.online) {
                        state.sendRemoteKey("KEYCODE_DPAD_DOWN")
                    }
                }
                .frame(maxWidth: .infinity)
            }

            // Bottom bar: Back / Mute / Vol- / Vol+
            HStack(spacing: 7) {
                RemoteActionButton(title: "返回", icon: "arrow.uturn.backward", disabled: !state.online) {
                    state.sendRemoteKey("KEYCODE_BACK")
                }
                RemoteActionButton(title: "静音", icon: "speaker.slash.fill", disabled: !state.online) {
                    state.sendRemoteKey("KEYCODE_VOLUME_MUTE")
                }
                RemoteActionButton(title: "音量-", icon: "speaker.wave.1.fill", disabled: !state.online) {
                    state.sendRemoteKey("KEYCODE_VOLUME_DOWN")
                }
                RemoteActionButton(title: "音量+", icon: "speaker.wave.3.fill", disabled: !state.online) {
                    state.sendRemoteKey("KEYCODE_VOLUME_UP")
                }
            }

            Text(state.online ? "置顶窗口 · 支持方向键 / 回车 / Esc" : "显示器未连接")
                .font(.system(size: 11.5))
                .foregroundStyle(state.online ? Color.secondary : Color.orange)
        }
        .padding(14)
        .frame(width: 268)
    }
}

private struct RemoteDpadButton: View {
    let symbol: String
    let disabled: Bool
    let action: () -> Void
    @State private var isHovered = false

    var body: some View {
        Button(action: action) {
            Image(systemName: symbol)
                .font(.system(size: 16, weight: .semibold))
                .foregroundStyle(.primary)
                .frame(width: 54, height: 44)
                .background(
                    RoundedRectangle(cornerRadius: 10, style: .continuous)
                        .fill(isHovered && !disabled ? GProTheme.subtleHoverFill : GProTheme.subtleFill)
                )
                .overlay(
                    RoundedRectangle(cornerRadius: 10, style: .continuous)
                        .strokeBorder(GProTheme.hairlineBorder.opacity(0.6), lineWidth: 0.6)
                )
                .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .disabled(disabled)
        .opacity(disabled ? 0.45 : 1.0)
        .onHover { isHovered = $0 }
    }
}

private struct RemoteOkButton: View {
    let disabled: Bool
    let action: () -> Void
    @State private var isHovered = false

    var body: some View {
        Button(action: action) {
            Text("OK")
                .font(.system(size: 14, weight: .bold))
                .foregroundStyle(Color.white)
                .frame(width: 60, height: 60)
                .background(
                    Circle()
                        .fill(Color.accentColor.opacity(isHovered && !disabled ? 0.92 : 0.82))
                )
                .contentShape(Circle())
        }
        .buttonStyle(.plain)
        .disabled(disabled)
        .opacity(disabled ? 0.45 : 1.0)
        .onHover { isHovered = $0 }
    }
}

private struct RemoteActionButton: View {
    let title: String
    let icon: String
    var tint: Color? = nil
    let disabled: Bool
    let action: () -> Void
    @State private var isHovered = false

    var body: some View {
        Button(action: action) {
            VStack(spacing: 4) {
                Image(systemName: icon)
                    .font(.system(size: 14, weight: .medium))
                    .foregroundStyle(tint ?? .primary)
                Text(title)
                    .font(.system(size: 11.5, weight: .medium))
                    .foregroundStyle(.secondary)
            }
            .frame(maxWidth: .infinity)
            .frame(height: 46)
            .background(
                RoundedRectangle(cornerRadius: 9, style: .continuous)
                    .fill(
                        tint != nil
                            ? (tint ?? .red).opacity(isHovered && !disabled ? 0.18 : 0.10)
                            : (isHovered && !disabled ? GProTheme.subtleHoverFill : GProTheme.subtleFill)
                    )
            )
            .overlay(
                RoundedRectangle(cornerRadius: 9, style: .continuous)
                    .strokeBorder(
                        tint != nil ? (tint ?? .red).opacity(0.35) : GProTheme.hairlineBorder.opacity(0.55),
                        lineWidth: 0.6
                    )
            )
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .disabled(disabled)
        .opacity(disabled ? 0.45 : 1.0)
        .onHover { isHovered = $0 }
    }
}
