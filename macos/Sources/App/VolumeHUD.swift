import AppKit
import SwiftUI

final class VolumeHUD {
    private var panel: NSPanel?
    private var hostingView: NSHostingView<HudCardView>?
    private var lastSize: NSSize = .zero
    private var hideWork: DispatchWorkItem?

    func show(title: String, subtitle: String, progress: Double? = nil, muted: Bool = false, icon: String? = nil) {
        let content = HudCardView(title: title, subtitle: subtitle, progress: progress, muted: muted, icon: icon)

        if panel == nil {
            let host = NSHostingView(rootView: content)
            let p = NSPanel(
                contentRect: NSRect(x: 0, y: 0, width: 240, height: 64),
                styleMask: [.nonactivatingPanel, .borderless],
                backing: .buffered,
                defer: false
            )
            p.isOpaque = false
            p.backgroundColor = .clear
            p.level = .statusBar
            p.ignoresMouseEvents = true
            p.hasShadow = true
            p.collectionBehavior = [.canJoinAllSpaces, .transient, .ignoresCycle]
            p.contentView = host
            hostingView = host
            panel = p
        } else {
            hostingView?.rootView = content
        }

        let size: NSSize
        if progress != nil {
            size = NSSize(width: 240, height: 76)
        } else if let host = hostingView {
            host.frame = NSRect(x: 0, y: 0, width: 380, height: 120)
            host.layoutSubtreeIfNeeded()
            let fit = host.fittingSize
            let w = min(max(ceil(fit.width), 240), 380)
            let h = max(ceil(fit.height), 56)
            size = NSSize(width: w, height: h)
        } else {
            size = NSSize(width: 300, height: 64)
        }

        if size != lastSize {
            hostingView?.frame = NSRect(origin: .zero, size: size)
            panel?.setContentSize(size)
            lastSize = size
        }

        guard let panel else { return }

        if let screen = NSScreen.main ?? NSScreen.screens.first {
            let vf = screen.visibleFrame
            let x = vf.midX - size.width / 2
            let y = vf.minY + 96
            panel.setFrameOrigin(NSPoint(x: x, y: y))
        }
        panel.orderFrontRegardless()

        hideWork?.cancel()
        let work = DispatchWorkItem { [weak self] in
            self?.panel?.orderOut(nil)
        }
        hideWork = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.4, execute: work)
    }
}

private struct HudCardView: View {
    let title: String
    let subtitle: String
    let progress: Double?
    let muted: Bool
    let icon: String?

    private var symbolName: String {
        if let icon, !icon.isEmpty { return icon }
        if muted { return "speaker.slash.fill" }
        return progress != nil ? "speaker.wave.2.fill" : "display"
    }

    var body: some View {
        Group {
            if let progress {
                VStack(alignment: .leading, spacing: 6) {
                    HStack(spacing: 8) {
                        Image(systemName: symbolName)
                            .font(.system(size: 14, weight: .semibold))
                        Text(title)
                            .font(.system(size: 13, weight: .semibold))
                            .lineLimit(1)
                        Spacer()
                        if !subtitle.isEmpty {
                            Text(subtitle)
                                .font(.system(size: 12, weight: .medium))
                                .foregroundStyle(.secondary)
                        }
                    }
                    ProgressView(value: max(0, min(1, progress)))
                        .progressViewStyle(.linear)
                }
                .frame(width: 212)
            } else {
                HStack(alignment: .center, spacing: 10) {
                    Image(systemName: symbolName)
                        .font(.system(size: 16, weight: .semibold))
                        .frame(width: 20)
                    VStack(alignment: .leading, spacing: 2) {
                        Text(title)
                            .font(.system(size: 13, weight: .semibold))
                            .fixedSize(horizontal: false, vertical: true)
                        if !subtitle.isEmpty {
                            Text(subtitle)
                                .font(.system(size: 11.5, weight: .regular))
                                .foregroundStyle(.secondary)
                                .fixedSize(horizontal: false, vertical: true)
                        }
                    }
                }
                .frame(minWidth: 212, maxWidth: 352, alignment: .leading)
            }
        }
        .padding(.horizontal, 14)
        .padding(.vertical, 12)
        .background(.ultraThinMaterial, in: RoundedRectangle(cornerRadius: 14, style: .continuous))
        .overlay(
            RoundedRectangle(cornerRadius: 14, style: .continuous)
                .strokeBorder(Color.white.opacity(0.16), lineWidth: 1)
        )
    }
}
