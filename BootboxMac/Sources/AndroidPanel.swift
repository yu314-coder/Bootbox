import SwiftUI
import UniformTypeIdentifiers

/// The buttons beside Android's screen.
struct AndroidToolbar: View {
    @ObservedObject var machine: Machine
    @ObservedObject var control: AndroidControl
    @State private var more = false
    @Environment(\.openWindow) private var openWindow

    var body: some View {
        ScrollView(.vertical) {
            VStack(spacing: 4) {
                button("power", "Power (hold ⌥ for the power menu)") { control.key(26, long: NSEvent.modifierFlags.contains(.option)) }
                button("speaker.plus.fill", "Volume up") { control.key(24) }
                button("speaker.minus.fill", "Volume down") { control.key(25) }
                line
                button("rotate.left.fill", "Rotate left") { machine.rotate(1) }
                button("rotate.right.fill", "Rotate right") { machine.rotate(-1) }
                button("camera.fill", "Screenshot, saved in the shared folder") {
                    control.screenshot(shared: machine.shared) { if let u = $0 { NSWorkspace.shared.activateFileViewerSelecting([u]) } }
                }
                button(control.zoom > 1 ? "minus.magnifyingglass" : "plus.magnifyingglass", control.zoom > 1 ? "Fit to window" : "Zoom in (or pinch on the trackpad)", on: control.zoom > 1) { control.zoom = control.zoom > 1 ? 1 : 2 }
                line
                button("arrowtriangle.backward.fill", "Back") { control.key(4) }
                button("circle.fill", "Home") { control.key(3) }
                button("square.fill", "Recent apps") { control.key(187) }
                line
                button("terminal.fill", "Terminal: a root shell, to install apps with “app install” and for everything else") { openWindow(id: "terminal", value: TerminalWindow.Target.android(UUID())) }
                button("ellipsis", "Extended controls") { more = true }
            }
            .padding(.vertical, 10).frame(maxWidth: .infinity)
        }
        .scrollIndicators(.never)
        .background(Color(red: 0.11, green: 0.12, blue: 0.14))
        .disabled(!control.ready)
        .sheet(isPresented: $more) { ExtendedControls(machine: machine, control: control) }
        #if DEBUG
        .onReceive(NotificationCenter.default.publisher(for: .init("bootbox-more"))) { more = $0.object != nil }
        #endif
    }

    private var line: some View { Rectangle().fill(.white.opacity(0.12)).frame(width: 26, height: 1).padding(.vertical, 5) }
    private func button(_ icon: String, _ help: String, on: Bool = false, _ action: @escaping () -> Void) -> some View {
        Button(action: action) { Image(systemName: icon).font(.system(size: 15, weight: .medium)) }
            .buttonStyle(BarButton(on: on)).help(help).accessibilityLabel(help)
    }
}

/// A round button that answers to the pointer.
private struct BarButton: ButtonStyle {
    let on: Bool
    @State private var over = false
    @Environment(\.isEnabled) private var enabled
    func makeBody(configuration c: Configuration) -> some View {
        c.label.frame(width: 38, height: 38)
            .foregroundStyle(.white.opacity(enabled ? (over || on ? 1 : 0.78) : 0.25))
            .background(Circle().fill(.white.opacity(c.isPressed ? 0.28 : on ? 0.2 : over && enabled ? 0.12 : 0)))
            .contentShape(Circle()).onHover { over = $0 }
    }
}

/// Location, battery, network, apps, a directional pad, screen recording and settings.
struct ExtendedControls: View {
    @ObservedObject var machine: Machine
    @ObservedObject var control: AndroidControl
    @Environment(\.dismiss) private var dismiss
    @Environment(\.openWindow) private var openWindow
    @State private var page = Page.apps
    @AppStorage("android.lat") private var latitude = "25.0330"
    @AppStorage("android.lon") private var longitude = "121.5654"
    @State private var battery = 100.0
    @State private var charging = true
    @State private var wifi = true
    @State private var airplane = false
    @State private var dark = false
    @State private var touches = false
    @State private var animations = true
    @State private var fontScale = 1.0
    @State private var recording = false
    @State private var picking = false
    @State private var packages: [String] = []

    enum Page: String, CaseIterable {
        case apps = "Apps", location = "Location", battery = "Battery", network = "Network", pad = "Directional pad"
        case record = "Record", settings = "Settings", shell = "Terminal"
        var icon: String {
            switch self {
            case .apps: return "square.grid.2x2"; case .location: return "location"; case .battery: return "battery.75"
            case .network: return "wifi"; case .pad: return "dpad"; case .record: return "record.circle"
            case .settings: return "gearshape"; case .shell: return "terminal"
            }
        }
    }

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 0) {
                List(Page.allCases, id: \.self, selection: Binding(get: { page }, set: { page = $0 ?? page })) {
                    Label($0.rawValue, systemImage: $0.icon).padding(.vertical, 3)
                }
                .listStyle(.sidebar).frame(width: 190)
                Divider()
                VStack(alignment: .leading, spacing: 0) {
                    Text(page.rawValue).font(.title2.weight(.semibold)).padding([.horizontal, .top], 20).padding(.bottom, 4)
                    content
                }
                .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
            }
            Divider()
            HStack {
                Text(control.status).font(.callout).foregroundStyle(.secondary).lineLimit(2).textSelection(.enabled)
                Spacer()
                Button("Done") { dismiss() }.keyboardShortcut(.defaultAction)
            }
            .padding(.horizontal, 20).padding(.vertical, 12)
        }
        .frame(width: 760, height: 520)
        .fileImporter(isPresented: $picking, allowedContentTypes: AndroidControl.packageTypes.map { UTType(filenameExtension: $0) ?? .data }) {
            if case .success(let u) = $0 { control.install(u, shared: machine.shared) }
        }
        .onAppear(perform: load)
        #if DEBUG
        .onReceive(NotificationCenter.default.publisher(for: .init("bootbox-more"))) { if let p = ($0.object as? String).flatMap(Page.init) { page = p } }
        #endif
    }

    @ViewBuilder private var content: some View {
        switch page {
        case .apps:
            HStack {
                Button("Install an App Package…") { picking = true }
                Text(".apk, .apks or .xapk; or drop it on the screen").font(.callout).foregroundStyle(.secondary)
                Spacer()
                Button { loadApps() } label: { Image(systemName: "arrow.clockwise") }.help("Read the list again")
            }
            .padding(.horizontal, 20).padding(.vertical, 8)
            if packages.isEmpty {
                ContentUnavailableView("No Apps Installed Yet", systemImage: "square.grid.2x2", description: Text("Apps you install appear here. Those that came with Android are in its own app list."))
            } else {
                List(packages, id: \.self) { p in
                    HStack {
                        Text(p).textSelection(.enabled)
                        Spacer()
                        Button("Open") { control.run("monkey -p \(p) -c android.intent.category.LAUNCHER 1"); dismiss() }
                        Button("Uninstall", role: .destructive) {
                            control.run("pm uninstall \(p)") { code, t in control.status = code == 0 ? "\(p) was removed." : t; loadApps() }
                        }
                    }
                    .padding(.vertical, 3)
                }
            }
        case .location:
            Form {
                TextField("Latitude", text: $latitude)
                TextField("Longitude", text: $longitude)
                HStack { Spacer(); Button("Set Location") { setLocation() }.disabled(Double(latitude) == nil || Double(longitude) == nil) }
            }
            .formStyle(.grouped)
        case .battery:
            Form {
                LabeledContent("Charge level") {
                    HStack { Slider(value: $battery, in: 1...100) { if !$0 { battery = battery.rounded(); setBattery() } }; Text("\(Int(battery)) %").monospacedDigit().frame(width: 48, alignment: .trailing) }
                }
                Toggle("Charging", isOn: $charging).onChange(of: charging) { setBattery() }
            }
            .formStyle(.grouped)
        case .network:
            Form {
                Toggle("Network connected", isOn: $wifi).onChange(of: wifi) { control.run("ip link set eth0 \(wifi ? "up" : "down")") }
                Toggle("Airplane mode", isOn: $airplane).onChange(of: airplane) { control.run("cmd connectivity airplane-mode \(airplane ? "enable" : "disable")") }
            }
            .formStyle(.grouped)
        case .pad:
            VStack(spacing: 22) {
                Grid(horizontalSpacing: 8, verticalSpacing: 8) {
                    GridRow { Color.clear.frame(width: 1, height: 1); pad("chevron.up", 19); Color.clear.frame(width: 1, height: 1) }
                    GridRow { pad("chevron.left", 21); pad("circle.fill", 23); pad("chevron.right", 22) }
                    GridRow { Color.clear.frame(width: 1, height: 1); pad("chevron.down", 20); Color.clear.frame(width: 1, height: 1) }
                }
                HStack(spacing: 8) { pad("backward.end.fill", 88); pad("playpause.fill", 85); pad("forward.end.fill", 87) }
            }
            .frame(maxWidth: .infinity, maxHeight: .infinity)
        case .record:
            Form {
                LabeledContent(recording ? "Recording…" : "Record the screen") { Button(recording ? "Stop" : "Start Recording") { recording ? stopRecording() : startRecording() } }
                Text("The video is saved in the shared folder. Android ends a recording after three minutes.").font(.callout).foregroundStyle(.secondary)
            }
            .formStyle(.grouped)
        case .settings:
            Form {
                Toggle("Dark theme", isOn: $dark).onChange(of: dark) { control.run("cmd uimode night \(dark ? "yes" : "no")") }
                LabeledContent("Text size") {
                    HStack { Slider(value: $fontScale, in: 0.85...1.5) { if !$0 { fontScale = (fontScale * 20).rounded() / 20; control.run("settings put system font_scale \(fontScale)") } }; Text("\(Int((fontScale * 100).rounded())) %").monospacedDigit().frame(width: 48, alignment: .trailing) }
                }
                Toggle("Show touches", isOn: $touches).onChange(of: touches) { control.run("settings put system show_touches \(touches ? 1 : 0)") }
                Toggle("Animations", isOn: $animations).onChange(of: animations) {
                    let v = animations ? 1 : 0
                    control.run("for k in window_animation_scale transition_animation_scale animator_duration_scale; do settings put global $k \(v); done")
                }
                LabeledContent("Graphics", value: machine.drawsOnGpu ? machine.gpu.name : machine.gpu.available ? (machine.prefersCores ? "Processor cores" : "Processor cores until Android is updated") : "Processor cores. This Mac offers no OpenGL 4.1.")
                LabeledContent("Screen", value: "\(Int(machine.androidSize.width)) × \(Int(machine.androidSize.height))")
                HStack { Spacer(); Button("Open Android's Settings") { control.run("am start -a android.settings.SETTINGS"); dismiss() } }
            }
            .formStyle(.grouped)
        case .shell:
            VStack(alignment: .leading, spacing: 10) {
                Button("Open a Terminal") { openWindow(id: "terminal", value: TerminalWindow.Target.android(UUID())); dismiss() }.controlSize(.large)
                Text("A root shell in a window of its own, as often as you like. The app **Terminal** in Android is the same.").fixedSize(horizontal: false, vertical: true)
                Divider().padding(.vertical, 4)
                Grid(alignment: .leading, horizontalSpacing: 18, verticalSpacing: 7) {
                    ForEach([("app install", "choose from the packages in Shared and Download"), ("app install FILE", "install an .apk, .apks or .xapk file"), ("app install ADDRESS", "download an app package and install it"), ("app list", "the apps you installed"), ("app open NAME", "start an app"), ("app remove NAME", "uninstall an app")], id: \.0) { c, t in
                        GridRow { Text(c).font(.system(.body, design: .monospaced)).textSelection(.enabled); Text(t).foregroundStyle(.secondary) }
                    }
                }
                Text("The Mac's shared folder is /sdcard/Shared there. In Android's own apps, root is there with su.").font(.callout).foregroundStyle(.secondary).padding(.top, 4)
            }
            .padding(20)
        }
    }

    private func pad(_ icon: String, _ code: Int) -> some View {
        Button { control.key(code) } label: { Image(systemName: icon).font(.title3).frame(width: 52, height: 40) }.buttonStyle(.bordered)
    }
    private func setBattery() {
        control.run("dumpsys battery set level \(Int(battery)); dumpsys battery set ac \(charging ? 1 : 0); dumpsys battery set status \(charging ? 2 : 3)")
    }
    private func setLocation() {
        guard let a = Double(latitude), let o = Double(longitude) else { return }
        let set = "for p in gps network; do cmd location providers add-test-provider $p 2>/dev/null; cmd location providers set-test-provider-enabled $p true; cmd location providers set-test-provider-location $p --location \(a),\(o) --accuracy 5; done"
        control.run("settings put secure location_mode 3; appops set com.android.shell android:mock_location allow; su 2000 sh -c \(AndroidControl.quote(set))") {
            control.status = $0 == 0 ? "Location set to \(a), \(o)." : $1
        }
    }
    private func startRecording() {
        recording = true
        control.run("rm -f /data/local/tmp/r.mp4; nohup screenrecord /data/local/tmp/r.mp4 >/dev/null 2>&1 &")
        control.status = "Recording…"
    }
    private func stopRecording() {
        recording = false
        let f = DateFormatter(); f.dateFormat = "yyyy-MM-dd HH.mm.ss"; let name = "Android \(f.string(from: Date())).mp4"
        control.run("pkill -INT screenrecord; sleep 1.5; cp /data/local/tmp/r.mp4 \(AndroidControl.quote("/data/media/0/Shared/" + name))") {
            control.status = $0 == 0 ? "Saved in the shared folder: \(name)" : "No video: \($1)"
        }
    }
    private func loadApps() {
        control.run("pm list packages -3") { _, t in
            packages = t.split(separator: "\n").map { $0.replacingOccurrences(of: "package:", with: "").trimmingCharacters(in: .whitespaces) }.sorted()
        }
    }
    private func load() {
        loadApps()
        control.run("cmd uimode night; settings get system show_touches; settings get system font_scale; settings get global window_animation_scale; dumpsys battery | grep -E ' level| AC'") { _, t in
            let l = t.split(separator: "\n").map(String.init)
            dark = t.contains("Night mode: yes")
            if l.count > 3 { touches = l[1].hasPrefix("1"); fontScale = Double(l[2]) ?? 1; animations = !l[3].hasPrefix("0") }
            if let v = l.first(where: { $0.contains(" level") })?.split(separator: " ").last.flatMap({ Double($0) }) { battery = v }
            charging = t.contains("AC powered: true")
        }
    }
}
