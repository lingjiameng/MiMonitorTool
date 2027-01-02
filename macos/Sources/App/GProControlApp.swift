import AppKit
import SwiftUI

@main
struct GProControlApp: App {
    @StateObject private var state = AppState()

    init() {
        NSApplication.shared.setActivationPolicy(.accessory)
        NotificationCenter.default.addObserver(
            forName: NSApplication.willTerminateNotification,
            object: nil,
            queue: .main
        ) { _ in
            Adb.killBundledServer()
        }
    }

    var body: some Scene {
        MenuBarExtra {
            PanelContent(state: state)
        } label: {
            if state.adbMissing {
                Image(systemName: "exclamationmark.circle")
            } else if !state.configured {
                Image(systemName: "questionmark.circle")
            } else {
                Image(systemName: state.online ? "display" : "display.trianglebadge.exclamationmark")
            }
        }
        .menuBarExtraStyle(.window)
    }
}

@MainActor
final class FloatingWindows {
    static let shared = FloatingWindows()
    private var settingsWindow: NSWindow?
    private var remotePanel: NSPanel?
    private var remoteKeyMonitor: Any?

    func showSettings(state: AppState, tab: Int = 0) {
        state.settingsInitialTab = tab
        state.settingsOpenNonce += 1
        if let win = settingsWindow {
            win.makeKeyAndOrderFront(nil)
            NSApp.activate(ignoringOtherApps: true)
            return
        }
        let host = NSHostingController(rootView: SettingsView(
            state: state,
            onTitleChange: { [weak self] newTitle in
                self?.settingsWindow?.title = newTitle
            },
            onClose: { [weak self] in
                self?.settingsWindow?.close()
            }
        ))
        let win = NSWindow(contentViewController: host)
        win.title = "连接设置 · GProControl"
        win.styleMask = [.titled, .closable]
        win.setContentSize(NSSize(width: 580, height: 640))
        win.center()
        win.isReleasedWhenClosed = false
        settingsWindow = win
        win.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }

    func showRemote(state: AppState) {
        if let panel = remotePanel {
            panel.title = "\(state.monitorName) · 遥控器"
            panel.makeKeyAndOrderFront(nil)
            NSApp.activate(ignoringOtherApps: true)
            return
        }
        let host = NSHostingController(rootView: RemotePanelView(state: state))
        let panel = NSPanel(contentViewController: host)
        panel.title = "\(state.monitorName) · 遥控器"
        panel.styleMask = [.titled, .closable, .utilityWindow]
        panel.isFloatingPanel = true
        panel.level = .floating
        panel.hidesOnDeactivate = false
        panel.setContentSize(NSSize(width: 264, height: 374))
        panel.center()
        panel.isReleasedWhenClosed = false
        remotePanel = panel

        installRemoteKeyMonitor(state: state)

        panel.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
    }

    private func installRemoteKeyMonitor(state: AppState) {
        if let existing = remoteKeyMonitor {
            NSEvent.removeMonitor(existing)
            remoteKeyMonitor = nil
        }
        remoteKeyMonitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { [weak self, weak state] event in
            guard let self, let panel = self.remotePanel, panel.isKeyWindow, let state, state.online else {
                return event
            }
            if event.modifierFlags.contains(.command) {
                return event
            }
            switch event.keyCode {
            case 126: // Up arrow
                state.sendRemoteKey("KEYCODE_DPAD_UP")
                return nil
            case 125: // Down arrow
                state.sendRemoteKey("KEYCODE_DPAD_DOWN")
                return nil
            case 123: // Left arrow
                state.sendRemoteKey("KEYCODE_DPAD_LEFT")
                return nil
            case 124: // Right arrow
                state.sendRemoteKey("KEYCODE_DPAD_RIGHT")
                return nil
            case 36, 76: // Return / Enter
                state.sendRemoteKey("KEYCODE_DPAD_CENTER")
                return nil
            case 53, 51: // Escape / Delete
                state.sendRemoteKey("KEYCODE_BACK")
                return nil
            default:
                return event
            }
        }
    }
}
