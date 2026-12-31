import SwiftUI
import UniformTypeIdentifiers

/// The buttons beside Android's screen.
struct AndroidToolbar: View {
    @ObservedObject var machine: Machine
    @ObservedObject var control: AndroidControl
    @Binding var zoom: Bool
    @State private var more = false

    var body: some View {
        VStack(spacing: 4) {
            button("power", "Power (hold ⌥ for the power menu)") { control.key(26, long: NSEvent.modifierFlags.contains(.option)) }
            button("speaker.wave.3", "Volume up") { control.key(24) }
            button("speaker.wave.1", "Volume down") { control.key(25) }
            Divider().frame(width: 24)
            button("rotate.left", "Rotate left") { machine.rotate(1) }
            button("rotate.right", "Rotate right") { machine.rotate(-1) }
            button("camera", "Screenshot, saved in the shared folder") {
                control.screenshot(shared: machine.shared) { if let u = $0 { NSWorkspace.shared.activateFileViewerSelecting([u]) } }
            }
            button(zoom ? "minus.magnifyingglass" : "plus.magnifyingglass", zoom ? "Fit to window" : "Actual size") { zoom.toggle() }
            Divider().frame(width: 24)
            button("arrowtriangle.backward", "Back") { control.key(4) }
            button("circle", "Home") { control.key(3) }
            button("square", "Overview") { control.key(187) }
            Divider().frame(width: 24)
            button("ellipsis", "Extended controls") { more = true }
            Spacer()
        }
        .padding(.vertical, 8).frame(width: 44)
        .background(.regularMaterial)
        .disabled(!control.ready)
        .sheet(isPresented: $more) { ExtendedControls(machine: machine, control: control) }
    }

    private func button(_ icon: String, _ help: String, _ action: @escaping () -> Void) -> some View {
        Button(action: action) { Image(systemName: icon).font(.system(size: 15)).frame(width: 34, height: 30).contentShape(Rectangle()) }
            .buttonStyle(.borderless).help(help).accessibilityLabel(help)
    }
}

/// Location, battery, network, apps, a directional pad, screen recording and settings.
struct ExtendedControls: View {
    @ObservedObject var machine: Machine
    @ObservedObject var control: AndroidControl
    @Environment(\.dismiss) private var dismiss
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
    @State private var command = ""
    @State private var output = ""

    enum Page: String, CaseIterable {
        case apps = "Apps", location = "Location", battery = "Battery", network = "Network", pad = "Directional pad"
        case record = "Record", settings = "Settings", shell = "Shell"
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
                    Label($0.rawValue, systemImage: $0.icon)
                }
                .frame(width: 170)
                Divider()
                VStack(alignment: .leading, spacing: 14) { content }
                    .padding(20).frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
            }
            Divider()
            HStack {
                Text(control.status).font(.callout).foregroundStyle(.secondary).lineLimit(2).textSelection(.enabled)
                Spacer()
                Button("Done") { dismiss() }.keyboardShortcut(.defaultAction)
            }
            .padding(12)
        }
        .frame(width: 680, height: 460)
        .fileImporter(isPresented: $picking, allowedContentTypes: AndroidControl.packageTypes.map { UTType(filenameExtension: $0) ?? .data }) {
            if case .success(let u) = $0 { control.install(u, shared: machine.shared) }
        }
        .onAppear(perform: load)
    }

    @ViewBuilder private var content: some View {
        switch page {
        case .apps:
            HStack {
                Button("Install an App Package…") { picking = true }
                Text(".apk, .apks or .xapk, or drop it on Android's screen").foregroundStyle(.secondary)
                Spacer()
                Button("Refresh") { loadApps() }
            }
            List(packages, id: \.self) { p in
                HStack {
                    Text(p).textSelection(.enabled)
                    Spacer()
                    Button("Open") { control.run("monkey -p \(p) -c android.intent.category.LAUNCHER 1"); dismiss() }
                    Button("Uninstall", role: .destructive) {
                        control.run("pm uninstall \(p)") { code, t in control.status = code == 0 ? "\(p) was removed." : t; loadApps() }
                    }
                }
            }
        case .location:
            LabeledContent("Latitude") { TextField("", text: $latitude).frame(width: 160) }
            LabeledContent("Longitude") { TextField("", text: $longitude).frame(width: 160) }
            Button("Set Location") { setLocation() }.disabled(Double(latitude) == nil || Double(longitude) == nil)
        case .battery:
            LabeledContent("Charge level") { Slider(value: $battery, in: 1...100, step: 1) { if !$0 { setBattery() } }.frame(width: 260); Text("\(Int(battery)) %") }
            Toggle("Charging", isOn: $charging).onChange(of: charging) { setBattery() }
        case .network:
            Toggle("Airplane mode", isOn: $airplane).onChange(of: airplane) { control.run("cmd connectivity airplane-mode \(airplane ? "enable" : "disable")") }
            Toggle("Network connected", isOn: $wifi).onChange(of: wifi) { control.run("ip link set eth0 \(wifi ? "up" : "down")") }
        case .pad:
            Grid(horizontalSpacing: 6, verticalSpacing: 6) {
                GridRow { Color.clear.frame(width: 1, height: 1); pad("chevron.up", 19); Color.clear.frame(width: 1, height: 1) }
                GridRow { pad("chevron.left", 21); pad("circle.fill", 23); pad("chevron.right", 22) }
                GridRow { Color.clear.frame(width: 1, height: 1); pad("chevron.down", 20); Color.clear.frame(width: 1, height: 1) }
            }
            HStack { pad("backward.end.fill", 88); pad("playpause.fill", 85); pad("forward.end.fill", 87) }
        case .record:
            Text("Records Android's screen to a video in the shared folder, up to three minutes.")
            Button(recording ? "Stop" : "Start Recording") { recording ? stopRecording() : startRecording() }
        case .settings:
            Toggle("Dark theme", isOn: $dark).onChange(of: dark) { control.run("cmd uimode night \(dark ? "yes" : "no")") }
            Toggle("Show touches", isOn: $touches).onChange(of: touches) { control.run("settings put system show_touches \(touches ? 1 : 0)") }
            Toggle("Animations", isOn: $animations).onChange(of: animations) {
                let v = animations ? 1 : 0
                control.run("for k in window_animation_scale transition_animation_scale animator_duration_scale; do settings put global $k \(v); done")
            }
            LabeledContent("Text size") {
                Slider(value: $fontScale, in: 0.85...1.5, step: 0.05) { if !$0 { control.run("settings put system font_scale \(fontScale)") } }.frame(width: 220)
                Text("\(Int(fontScale * 100)) %")
            }
            Button("Open Android's Settings") { control.run("am start -a android.settings.SETTINGS"); dismiss() }
        case .shell:
            HStack {
                TextField("Command", text: $command).onSubmit(runCommand).font(.system(.body, design: .monospaced))
                Button("Run", action: runCommand).disabled(command.isEmpty)
            }
            Text("Commands run as root. Apps in Android get root with su.").font(.callout).foregroundStyle(.secondary)
            ScrollView { Text(output).font(.system(.callout, design: .monospaced)).textSelection(.enabled).frame(maxWidth: .infinity, alignment: .leading) }
        }
    }

    private func pad(_ icon: String, _ code: Int) -> some View {
        Button { control.key(code) } label: { Image(systemName: icon).frame(width: 34, height: 28) }
    }
    private func runCommand() { control.run(command) { _, t in output = t } }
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
