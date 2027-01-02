import AppKit
import SwiftUI

enum GProTheme {
    static let cardCornerRadius: CGFloat = 10
    static let controlCornerRadius: CGFloat = 7
    static let pillCornerRadius: CGFloat = 6

    /// Authentic macOS System Settings / Control Center grouped surface.
    static var groupedSurface: Color {
        Color(nsColor: .controlBackgroundColor).opacity(0.75)
    }

    static var hairlineBorder: Color {
        Color(nsColor: .separatorColor).opacity(0.65)
    }

    static var subtleFill: Color {
        Color.primary.opacity(0.055)
    }

    static var subtleHoverFill: Color {
        Color.primary.opacity(0.10)
    }
}

/// Authentic macOS System Settings grouped container (10pt continuous radius, hairline border).
struct GProGroupBox<Content: View>: View {
    let padding: CGFloat
    let content: Content

    init(padding: CGFloat = 12, @ViewBuilder content: () -> Content) {
        self.padding = padding
        self.content = content()
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            content
        }
        .padding(padding)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(
            RoundedRectangle(cornerRadius: GProTheme.cardCornerRadius, style: .continuous)
                .fill(GProTheme.groupedSurface)
        )
        .overlay(
            RoundedRectangle(cornerRadius: GProTheme.cardCornerRadius, style: .continuous)
                .strokeBorder(GProTheme.hairlineBorder, lineWidth: 0.5)
        )
    }
}

struct GProSectionHeader<Trailing: View>: View {
    let title: String
    let trailing: Trailing

    init(_ title: String, @ViewBuilder trailing: () -> Trailing) {
        self.title = title
        self.trailing = trailing()
    }

    var body: some View {
        HStack(spacing: 6) {
            Text(title)
                .font(.system(size: 12.5, weight: .semibold))
                .foregroundStyle(.secondary)
            Spacer(minLength: 4)
            trailing
        }
    }
}

extension GProSectionHeader where Trailing == EmptyView {
    init(_ title: String) {
        self.title = title
        self.trailing = EmptyView()
    }
}

struct GProStatusPill: View {
    let text: String
    let highlighted: Bool

    var body: some View {
        Text(text)
            .font(.system(size: 11, weight: .semibold, design: .rounded))
            .tracking(0.3)
            .foregroundStyle(highlighted ? Color.orange : Color.secondary)
            .padding(.horizontal, 7.5)
            .padding(.vertical, 2.5)
            .background(
                Capsule(style: .continuous)
                    .fill(highlighted ? Color.orange.opacity(0.16) : Color.primary.opacity(0.07))
            )
            .overlay(
                Capsule(style: .continuous)
                    .strokeBorder(highlighted ? Color.orange.opacity(0.4) : GProTheme.hairlineBorder, lineWidth: 0.5)
            )
    }
}

/// Native AppKit NSPopUpButton wrapped for SwiftUI so it stretches 100% full-width cleanly
/// (unlike SwiftUI Picker(.menu) which centers at intrinsic width on macOS).
struct GProNativePopUp<SelectionValue: Hashable>: NSViewRepresentable {
    @Binding var selection: SelectionValue
    let options: [(SelectionValue, String)]
    var disabled: Bool = false

    func makeCoordinator() -> Coordinator {
        Coordinator(self)
    }

    func makeNSView(context: Context) -> NSPopUpButton {
        let btn = NSPopUpButton(frame: .zero, pullsDown: false)
        btn.controlSize = .regular
        btn.font = .systemFont(ofSize: 13)
        btn.focusRingType = .none
        btn.target = context.coordinator
        btn.action = #selector(Coordinator.selectionChanged(_:))
        btn.setContentHuggingPriority(.defaultLow, for: .horizontal)
        btn.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        rebuildMenu(btn)
        return btn
    }

    func updateNSView(_ nsView: NSPopUpButton, context: Context) {
        context.coordinator.parent = self
        nsView.isEnabled = !disabled
        let existingTitles = nsView.itemTitles
        let newTitles = options.map(\.1)
        if existingTitles != newTitles {
            rebuildMenu(nsView)
        }
        if let idx = options.firstIndex(where: { $0.0 == selection }) {
            if nsView.indexOfSelectedItem != idx {
                nsView.selectItem(at: idx)
            }
        }
    }

    private func rebuildMenu(_ btn: NSPopUpButton) {
        btn.removeAllItems()
        for (_, title) in options {
            btn.addItem(withTitle: title)
        }
        if let idx = options.firstIndex(where: { $0.0 == selection }) {
            btn.selectItem(at: idx)
        }
    }

    final class Coordinator: NSObject {
        var parent: GProNativePopUp

        init(_ parent: GProNativePopUp) {
            self.parent = parent
        }

        @objc func selectionChanged(_ sender: NSPopUpButton) {
            let idx = sender.indexOfSelectedItem
            guard idx >= 0 && idx < parent.options.count else { return }
            let newValue = parent.options[idx].0
            if parent.selection != newValue {
                parent.selection = newValue
            }
        }
    }
}

/// Labelled full-width native macOS Pop-up Button column for strict 50/50 2-column grids.
struct GProPickerColumn: View {
    let title: String
    @Binding var selection: Int
    let options: [(Int, String)]
    let disabled: Bool

    init(title: String, selection: Binding<Int>, options: [(Int, String)], disabled: Bool = false) {
        self.title = title
        self._selection = selection
        self.options = options
        self.disabled = disabled
    }

    var body: some View {
        VStack(alignment: .leading, spacing: 4) {
            Text(title)
                .font(.system(size: 12.5, weight: .medium))
                .foregroundStyle(.secondary)
                .lineLimit(1)
            GProNativePopUp(selection: $selection, options: options, disabled: disabled)
                .frame(maxWidth: .infinity)
                .frame(height: 24)
        }
        .frame(maxWidth: .infinity, alignment: .leading)
        .opacity(disabled ? 0.5 : 1.0)
    }
}

/// Apple HIG macOS Control Center / System Settings switch tile:
/// Leading label + trailing mini switch, exact 24pt height matching regular NSPopUpButton bezel.
struct GProSwitchRowTile: View {
    let title: String
    @Binding var isOn: Bool
    let disabled: Bool

    init(title: String, isOn: Binding<Bool>, disabled: Bool = false) {
        self.title = title
        self._isOn = isOn
        self.disabled = disabled
    }

    var body: some View {
        HStack(spacing: 8) {
            Text(title)
                .font(.system(size: 13, weight: .medium))
                .foregroundStyle(.primary)
                .lineLimit(1)
                .minimumScaleFactor(0.88)
            Spacer(minLength: 4)
            Toggle("", isOn: $isOn)
                .labelsHidden()
                .toggleStyle(.switch)
                .controlSize(.mini)
                .disabled(disabled)
        }
        .padding(.horizontal, 10)
        .frame(maxWidth: .infinity)
        .frame(height: 24)
        .background(
            RoundedRectangle(cornerRadius: 6, style: .continuous)
                .fill(GProTheme.subtleFill)
        )
        .overlay(
            RoundedRectangle(cornerRadius: 6, style: .continuous)
                .strokeBorder(GProTheme.hairlineBorder.opacity(0.65), lineWidth: 0.5)
        )
        .opacity(disabled ? 0.5 : 1.0)
    }
}

/// Container NSView that suppresses horizontal intrinsicContentSize so SwiftUI stretches
/// the pinned NSSegmentedControl 100% edge-to-edge.
final class FullWidthSegmentedContainer: NSView {
    let control: NSSegmentedControl

    override var intrinsicContentSize: NSSize {
        NSSize(width: NSView.noIntrinsicMetric, height: 24)
    }

    init(control: NSSegmentedControl) {
        self.control = control
        super.init(frame: .zero)
        control.translatesAutoresizingMaskIntoConstraints = false
        control.setContentHuggingPriority(.defaultLow, for: .horizontal)
        control.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
        addSubview(control)
        NSLayoutConstraint.activate([
            control.leadingAnchor.constraint(equalTo: leadingAnchor),
            control.trailingAnchor.constraint(equalTo: trailingAnchor),
            control.centerYAnchor.constraint(equalTo: centerYAnchor),
        ])
    }

    @available(*, unavailable)
    required init?(coder: NSCoder) {
        fatalError("init(coder:) has not been implemented")
    }
}

/// Native AppKit NSSegmentedControl wrapped for SwiftUI with .fillEqually inside a full-width
/// Auto Layout container so every segmented control stretches 100% edge-to-edge.
struct GProNativeSegmented<SelectionValue: Hashable>: NSViewRepresentable {
    @Binding var selection: SelectionValue
    let options: [(SelectionValue, String)]
    var disabled: Bool = false

    func makeCoordinator() -> Coordinator {
        Coordinator(self)
    }

    func makeNSView(context: Context) -> FullWidthSegmentedContainer {
        let ctrl = NSSegmentedControl(
            labels: options.map(\.1),
            trackingMode: .selectOne,
            target: context.coordinator,
            action: #selector(Coordinator.selectionChanged(_:))
        )
        ctrl.segmentDistribution = .fillEqually
        ctrl.controlSize = .regular
        ctrl.font = .systemFont(ofSize: 13)
        ctrl.focusRingType = .none
        for i in 0..<ctrl.segmentCount {
            ctrl.setWidth(0, forSegment: i)
        }
        syncSelection(ctrl)
        return FullWidthSegmentedContainer(control: ctrl)
    }

    func updateNSView(_ container: FullWidthSegmentedContainer, context: Context) {
        context.coordinator.parent = self
        let ctrl = container.control
        ctrl.isEnabled = !disabled
        let newLabels = options.map(\.1)
        var needsRebuild = ctrl.segmentCount != newLabels.count
        if !needsRebuild {
            for (i, label) in newLabels.enumerated() {
                if ctrl.label(forSegment: i) != label {
                    needsRebuild = true
                    break
                }
            }
        }
        if needsRebuild {
            ctrl.segmentCount = newLabels.count
            for (i, label) in newLabels.enumerated() {
                ctrl.setLabel(label, forSegment: i)
                ctrl.setWidth(0, forSegment: i)
            }
            ctrl.segmentDistribution = .fillEqually
        }
        syncSelection(ctrl)
    }

    private func syncSelection(_ ctrl: NSSegmentedControl) {
        if let idx = options.firstIndex(where: { $0.0 == selection }) {
            if ctrl.selectedSegment != idx {
                ctrl.selectedSegment = idx
            }
        } else if ctrl.selectedSegment != -1 {
            ctrl.selectedSegment = -1
        }
    }

    final class Coordinator: NSObject {
        var parent: GProNativeSegmented

        init(_ parent: GProNativeSegmented) {
            self.parent = parent
        }

        @objc func selectionChanged(_ sender: NSSegmentedControl) {
            let idx = sender.selectedSegment
            guard idx >= 0 && idx < parent.options.count else { return }
            let newValue = parent.options[idx].0
            if parent.selection != newValue {
                parent.selection = newValue
            }
        }
    }
}

/// Native macOS full-width equal-segment control for mutually exclusive inline options.
struct GProSegmentedControl: View {
    @Binding var selection: Int
    let options: [(Int, String)]
    let disabled: Bool

    init(selection: Binding<Int>, options: [(Int, String)], disabled: Bool = false) {
        self._selection = selection
        self.options = options
        self.disabled = disabled
    }

    var body: some View {
        GProNativeSegmented(selection: $selection, options: options, disabled: disabled)
            .frame(maxWidth: .infinity)
            .frame(height: 24)
            .opacity(disabled ? 0.5 : 1.0)
    }
}

/// Single-line horizontal slider (`[Title] [Slider] [Value]`) matching Apple compact inspector rows.
struct GProInlineSliderRow: View {
    let title: String
    @Binding var value: Double
    let range: ClosedRange<Double>
    let display: String
    let labelWidth: CGFloat
    let disabled: Bool

    init(
        title: String,
        value: Binding<Double>,
        range: ClosedRange<Double>,
        display: String,
        labelWidth: CGFloat = 66,
        disabled: Bool = false
    ) {
        self.title = title
        self._value = value
        self.range = range
        self.display = display
        self.labelWidth = labelWidth
        self.disabled = disabled
    }

    var body: some View {
        HStack(spacing: 10) {
            Text(title)
                .font(.system(size: 13))
                .foregroundStyle(.secondary)
                .frame(width: labelWidth, alignment: .leading)
                .lineLimit(1)
            Slider(value: $value, in: range)
                .controlSize(.small)
                .disabled(disabled)
            Text(display)
                .font(.system(size: 12.5).monospacedDigit())
                .foregroundStyle(.secondary)
                .frame(width: 38, alignment: .trailing)
        }
        .opacity(disabled ? 0.5 : 1.0)
    }
}

/// Single-line slider with a direct numeric TextField (`[Title] [Slider] [Input]`)
/// for high-precision ranges like RGB color gains (524–1524).
struct GProEditableSliderRow: View {
    let title: String
    @Binding var value: Int
    let range: ClosedRange<Int>
    let labelWidth: CGFloat
    let disabled: Bool

    @State private var text: String = ""
    @FocusState private var isFocused: Bool

    init(
        title: String,
        value: Binding<Int>,
        range: ClosedRange<Int>,
        labelWidth: CGFloat = 66,
        disabled: Bool = false
    ) {
        self.title = title
        self._value = value
        self.range = range
        self.labelWidth = labelWidth
        self.disabled = disabled
    }

    var body: some View {
        HStack(spacing: 10) {
            Text(title)
                .font(.system(size: 13))
                .foregroundStyle(.secondary)
                .frame(width: labelWidth, alignment: .leading)
                .lineLimit(1)
            Slider(
                value: Binding(
                    get: { Double(value) },
                    set: {
                        let clamped = min(max(Int($0.rounded()), range.lowerBound), range.upperBound)
                        value = clamped
                        text = "\(clamped)"
                    }
                ),
                in: Double(range.lowerBound)...Double(range.upperBound)
            )
            .controlSize(.small)
            .disabled(disabled)
            TextField("", text: $text)
                .textFieldStyle(.roundedBorder)
                .multilineTextAlignment(.trailing)
                .font(.system(size: 12.5).monospacedDigit())
                .frame(width: 58)
                .disabled(disabled)
                .focused($isFocused)
                .onSubmit { commitText() }
                .onChange(of: isFocused) { focused in
                    if !focused { commitText() }
                }
        }
        .opacity(disabled ? 0.5 : 1.0)
        .onAppear { text = "\(value)" }
        .onChange(of: value) { newVal in
            if !isFocused { text = "\(newVal)" }
        }
    }

    private func commitText() {
        let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)
        if let parsed = Int(trimmed) {
            let clamped = min(max(parsed, range.lowerBound), range.upperBound)
            if value != clamped {
                value = clamped
            }
            text = "\(clamped)"
        } else {
            text = "\(value)"
        }
    }
}

/// Authentic macOS Settings preference-pane top tab bar (SF Symbol above label, subtle active rounded pill).
struct GProSettingsPaneItem: Identifiable {
    let id: Int
    let title: String
    let icon: String
}

struct GProSettingsPaneBar: View {
    let items: [GProSettingsPaneItem]
    @Binding var selection: Int

    var body: some View {
        HStack(spacing: 6) {
            ForEach(items) { item in
                GProSettingsPaneButton(item: item, selected: selection == item.id) {
                    selection = item.id
                }
            }
        }
        .padding(.horizontal, 12)
        .padding(.vertical, 8)
        .frame(maxWidth: .infinity)
        .background(Color(nsColor: .windowBackgroundColor))
        .overlay(alignment: .bottom) {
            Divider().opacity(0.8)
        }
    }
}

private struct GProSettingsPaneButton: View {
    let item: GProSettingsPaneItem
    let selected: Bool
    let action: () -> Void
    @State private var isHovered = false

    var body: some View {
        Button(action: action) {
            VStack(spacing: 4) {
                Image(systemName: item.icon)
                    .font(.system(size: 18, weight: .regular))
                    .foregroundStyle(selected ? Color.accentColor : Color.secondary)
                    .frame(height: 20)
                Text(item.title)
                    .font(.system(size: 11.5, weight: selected ? .semibold : .regular))
                    .foregroundStyle(selected ? Color.accentColor : Color.secondary)
                    .lineLimit(1)
            }
            .frame(minWidth: 82)
            .padding(.horizontal, 10)
            .padding(.vertical, 6)
            .background(
                RoundedRectangle(cornerRadius: 8, style: .continuous)
                    .fill(
                        selected
                            ? Color.accentColor.opacity(0.12)
                            : (isHovered ? Color.primary.opacity(0.05) : Color.clear)
                    )
            )
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .onHover { isHovered = $0 }
    }
}

enum GProPresetIcons {
    /// Maps Windows Segoe Fluent icon hex codes or preset IDs to native macOS SF Symbols.
    static func sfSymbol(for preset: PresetGroup) -> String {
        switch preset.id {
        case "office": return "desktopcomputer"
        case "fps": return "gamecontroller.fill"
        case "cinema": return "film.fill"
        case "night": return "moon.stars.fill"
        default: break
        }
        if let code = preset.icon?.uppercased() {
            switch code {
            case "E7F4", "E977": return "display"
            case "E7FC": return "gamecontroller.fill"
            case "E714", "E8B2": return "film.fill"
            case "E708": return "moon.stars.fill"
            case "E706": return "sun.max.fill"
            case "E790": return "paintpalette.fill"
            default: break
            }
        }
        return "slider.horizontal.3"
    }
}
