import SwiftUI
import Virtualization

@main
struct BootboxMacApp: App {
    @NSApplicationDelegateAdaptor(Delegate.self) private var delegate
    @StateObject private var machine = Machine()
    @StateObject private var installer = Installer()
    var body: some Scene {
        Window("Bootbox", id: "main") {
            ContentView(machine: machine, installer: installer).frame(minWidth: 800, minHeight: 560)
                .onAppear { delegate.machine = machine }
        }
        .commands {
            CommandMenu("System") {
                Button("Shut Down") { machine.requestStop() }.disabled(machine.vm == nil)
                Button("Power Off") { machine.powerOff() }.disabled(machine.vm == nil)
                Divider()
                Button("Show Shared Folder") { NSWorkspace.shared.open(machine.shared) }
            }
            CommandGroup(replacing: .help) {
                Link("Sources and Licences of the Systems", destination: Catalog.shared.source)
                Link("Privacy Policy", destination: URL(string: "https://yu314-coder.github.io/privacy.html")!)
            }
        }
    }
}

/// Quitting shuts a running system down first, so that nothing in it is lost.
@MainActor
final class Delegate: NSObject, NSApplicationDelegate {
    weak var machine: Machine?
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { true }
    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        guard let machine, machine.vm != nil else { return .terminateNow }
        machine.requestStop()
        Task {
            for _ in 0..<150 where machine.vm != nil { try? await Task.sleep(for: .seconds(0.1)) }
            sender.reply(toApplicationShouldTerminate: true)
        }
        return .terminateLater
    }
}

/// The machine's screen, which can take files dropped on it.
final class ScreenView: VZVirtualMachineView {
    var onDrop: (([URL]) -> Bool)? { didSet { if onDrop == nil { unregisterDraggedTypes() } else { registerForDraggedTypes([.fileURL]) } } }
    private func files(_ i: NSDraggingInfo) -> [URL] {
        i.draggingPasteboard.readObjects(forClasses: [NSURL.self], options: [.urlReadingFileURLsOnly: true]) as? [URL] ?? []
    }
    override func draggingEntered(_ i: NSDraggingInfo) -> NSDragOperation { onDrop != nil && !files(i).isEmpty ? .copy : [] }
    override func draggingUpdated(_ i: NSDraggingInfo) -> NSDragOperation { draggingEntered(i) }
    override func prepareForDragOperation(_ i: NSDraggingInfo) -> Bool { onDrop != nil }
    override func performDragOperation(_ i: NSDraggingInfo) -> Bool { onDrop?(files(i)) ?? false }

    // Android knows fingers, not wheels: scrolling becomes a finger that follows it and lifts at the end.
    var scrollsByTouch = false
    private var finger: NSPoint?, start = NSPoint.zero, pending = NSSize.zero, lift: Timer?

    override func scrollWheel(with e: NSEvent) {
        guard scrollsByTouch else { return super.scrollWheel(with: e) }
        guard e.momentumPhase.isEmpty else { return }             // Android has its own momentum
        let unit = e.hasPreciseScrollingDeltas ? 1.0 : 30.0
        pending.width += e.scrollingDeltaX * unit; pending.height -= e.scrollingDeltaY * unit
        if finger == nil, abs(pending.width) + abs(pending.height) >= 4 {
            start = window.map { $0.convertPoint(fromScreen: NSEvent.mouseLocation) } ?? .zero
            if e.window === window { start = e.locationInWindow }
            if !bounds.contains(convert(start, from: nil)) { start = convert(NSPoint(x: bounds.midX, y: bounds.midY), to: nil) }
            finger = start; touch(.leftMouseDown, start)
        }
        if var f = finger {
            f.x += pending.width; f.y += pending.height; pending = .zero
            if !bounds.insetBy(dx: 2, dy: 2).contains(convert(f, from: nil)) {   // at the edge: put the finger down again
                touch(.leftMouseUp, finger!); f = start; touch(.leftMouseDown, f)
            } else { touch(.leftMouseDragged, f) }
            finger = f
        }
        lift?.invalidate(); lift = nil
        if e.phase.contains(.ended) || e.phase.contains(.cancelled) { liftFinger() }
        else { lift = Timer.scheduledTimer(withTimeInterval: e.phase.isEmpty ? 0.12 : 1, repeats: false) { [weak self] _ in MainActor.assumeIsolated { self?.liftFinger() } } }
    }

    private func liftFinger() {
        pending = .zero
        guard var f = finger else { return }
        if abs(f.x - start.x) + abs(f.y - start.y) < 20 { f.y += f.y < start.y ? -20 : 20; touch(.leftMouseDragged, f) }   // never a tap
        touch(.leftMouseUp, f); finger = nil
    }

    private func touch(_ t: NSEvent.EventType, _ p: NSPoint) {
        guard let w = window, let e = NSEvent.mouseEvent(with: t, location: p, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: w.windowNumber, context: nil, eventNumber: 0, clickCount: 1, pressure: t == .leftMouseUp ? 0 : 1) else { return }
        switch t { case .leftMouseDown: mouseDown(with: e); case .leftMouseUp: mouseUp(with: e); default: mouseDragged(with: e) }
    }
}

struct MachineView: NSViewRepresentable {
    let vm: VZVirtualMachine
    var onDrop: (([URL]) -> Bool)?
    let resizes: Bool   // Android keeps the size it started with; the picture is scaled
    func makeNSView(context: Context) -> ScreenView {
        let v = ScreenView()
        v.onDrop = onDrop
        v.capturesSystemKeys = false
        v.scrollsByTouch = !resizes
        v.automaticallyReconfiguresDisplay = resizes
        v.virtualMachine = vm
        DispatchQueue.main.async { v.window?.makeFirstResponder(v) }
        return v
    }
    func updateNSView(_ v: ScreenView, context: Context) { if v.virtualMachine !== vm { v.virtualMachine = vm } }
}

/// Android's screen with its buttons; app packages can be dropped on it.
struct AndroidScreen: View {
    @ObservedObject var machine: Machine
    @ObservedObject var control: AndroidControl
    let vm: VZVirtualMachine
    @State private var zoom = false
    @State private var message = ""
    var body: some View {
        HStack(spacing: 0) {
            Group {
                if zoom {
                    ScrollView([.horizontal, .vertical]) {
                        MachineView(vm: vm, onDrop: { machine.dropped($0) }, resizes: false)
                            .frame(width: control.rotation % 2 == 0 ? 1600 : 1000, height: control.rotation % 2 == 0 ? 1000 : 1600)
                    }
                } else { MachineView(vm: vm, onDrop: { machine.dropped($0) }, resizes: false) }
            }
            .overlay {
                if !control.ready {
                    VStack(spacing: 12) { ProgressView(); Text("Android is starting. The first start takes a little longer.").foregroundStyle(.secondary) }
                        .padding(24).background(.regularMaterial, in: RoundedRectangle(cornerRadius: 12))
                }
            }
            .overlay(alignment: .bottom) {
                if !message.isEmpty { Text(message).padding(10).background(.regularMaterial, in: RoundedRectangle(cornerRadius: 8)).padding(60).allowsHitTesting(false) }
            }
            AndroidToolbar(machine: machine, control: control, zoom: $zoom)
        }
        .task(id: control.status) {   // shown for a few seconds
            message = control.status
            if !message.hasSuffix("…") { try? await Task.sleep(for: .seconds(6)); if !Task.isCancelled { message = "" } }
        }
    }
}

struct ContentView: View {
    @ObservedObject var machine: Machine
    @ObservedObject var installer: Installer
    @State private var deleting: Guest?
    @State private var undoing = false
    @State private var choosing = false
    #if DEBUG
    private static var launched = false
    #endif
    private let mono = Font.system(.callout, design: .monospaced)

    var body: some View {
        GeometryReader { g in
            if let vm = machine.vm {
                if machine.guest == .android { AndroidScreen(machine: machine, control: machine.control, vm: vm) } else { MachineView(vm: vm, resizes: true) }
            } else { ScrollView { menu(size: g.size).frame(minHeight: g.size.height) } }
        }
        .background(Color(red: 0.02, green: 0.04, blue: 0.09))
        .preferredColorScheme(.dark)
        .fileImporter(isPresented: $choosing, allowedContentTypes: [.folder]) { if case .success(let u) = $0 { machine.use(folder: u) } }
        .confirmationDialog("Delete \(deleting?.title ?? "")?", isPresented: Binding(get: { deleting != nil }, set: { if !$0 { deleting = nil } }), presenting: deleting) { g in
            Button("Delete", role: .destructive) { machine.delete(g) }
        } message: { _ in Text("Everything kept in it is lost, except the files in the shared folder. It can be installed again, as new.") }
        .confirmationDialog("Put Android's system files back as they were installed?", isPresented: $undoing) {
            Button("Undo Changes", role: .destructive) { machine.undoSystemChanges() }
        } message: { Text("This undoes what was changed in /system and /vendor with root. Apps and their data stay.") }
    }

    private func menu(size: CGSize) -> some View {
        VStack(spacing: 14) {
            Text("Bootbox UEFI  Boot Manager").font(.system(.title3, design: .monospaced).bold())
            ForEach(Guest.allCases) { row($0) }
            Text("\(Machine.cores) cores · \(Machine.memory >> 30) GB").font(mono).foregroundStyle(.secondary)
            mainButton(size: size)
            Text(message).font(.callout).foregroundStyle(.secondary).multilineTextAlignment(.center).frame(maxWidth: 560)
            HStack(spacing: 8) {
                Text(machine.usesOwnFolder ? "Systems in \(machine.base.path)" : "Systems in the app's own folder").lineLimit(1).truncationMode(.middle)
                Button("Choose Folder…") { choosing = true }
                if machine.usesOwnFolder { Button("Use the App's Own") { machine.use(folder: nil) } }
            }
            .font(.callout).foregroundStyle(.secondary).controlSize(.small).frame(maxWidth: 560).disabled(installer.busy)
        }
        .padding(20).frame(maxWidth: .infinity, maxHeight: .infinity)
        .onAppear {
            #if DEBUG
            if let g = ProcessInfo.processInfo.environment["BOOTBOX_GUEST"].flatMap(Guest.init) { machine.guest = g }
            #endif
            machine.refresh()
            #if DEBUG
            guard !Self.launched else { return }
            Self.launched = true
            if let p = ProcessInfo.processInfo.environment["BOOTBOX_USE"] { machine.use(folder: URL(fileURLWithPath: p, isDirectory: true)) }
            FileHandle.standardError.write(Data("FOLDER \(machine.base.path) \(machine.state) sandboxed \(NSHomeDirectory().contains("Containers"))\n".utf8))
            if CommandLine.arguments.contains("--boot"), machine.state == .ready { machine.start(display: size) }
            if CommandLine.arguments.contains("--install") { install(machine.guest) }
            machine.runScript()
            #endif
        }
    }

    private func row(_ g: Guest) -> some View {
        HStack(spacing: 14) {
            Button { machine.guest = g } label: {
                HStack(spacing: 14) {
                    Text(g.icon).font(.largeTitle)
                    VStack(alignment: .leading, spacing: 4) {
                        Text(g.title).font(.system(.headline, design: .monospaced))
                        if let p = installer.running[g] {
                            ProgressView(value: p.fraction)
                            Text(p.text).font(mono).foregroundStyle(.secondary)
                        } else {
                            Text(g.detail).font(mono).foregroundStyle(.secondary)
                            Text(installer.errors[g] ?? place(g)).font(mono).foregroundStyle(installer.errors[g] == nil ? Color.secondary : .orange)
                                .fixedSize(horizontal: false, vertical: true)
                        }
                    }
                    Spacer(minLength: 0)
                }
                .contentShape(Rectangle())
            }
            .buttonStyle(.plain)
            if installer.running[g] != nil {
                Button("Stop") { installer.stop(g) }
            } else if machine.installed(g) {
                Menu {
                    if g == .android {
                        Button("Undo Changes to System Files…") { undoing = true }.disabled(!machine.hasSystemChanges)
                    }
                    Button("Delete…", role: .destructive) { deleting = g }
                } label: { Image(systemName: "ellipsis.circle") }
                    .menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize().accessibilityLabel("Options for \(g.title)")
            } else if installer.hasPartial(g, in: machine.base) {
                Button { installer.discard(g, in: machine.base) } label: { Image(systemName: "xmark.circle") }.buttonStyle(.borderless)
                    .help("Remove the part already downloaded").accessibilityLabel("Remove the partial download of \(g.title)")
            }
        }
        .padding(14).frame(width: 600)
        .overlay(RoundedRectangle(cornerRadius: 8).stroke(machine.guest == g ? .blue : .gray.opacity(0.3)))
    }

    private func place(_ g: Guest) -> String {
        if machine.installed(g) { return "installed, \(Installer.bytes(machine.space(g)))" }
        guard let s = Catalog.shared[g] else { return "not available" }
        return "not installed: \(Installer.bytes(s.download)) to download, \(Installer.bytes(s.onDisk)) on disk"
    }

    private func install(_ g: Guest) { installer.install(g, in: machine.base) { machine.refresh() } }

    @ViewBuilder private func mainButton(size: CGSize) -> some View {
        let g = machine.guest
        Group {
            if machine.installed(g) {
                Button("Boot ▶") { machine.start(display: size) }.disabled(machine.state == .starting)
            } else {
                Button(installer.hasPartial(g, in: machine.base) ? "Continue Installing" : "Install") { install(g) }.disabled(installer.running[g] != nil)
            }
        }
        .buttonStyle(.borderedProminent).controlSize(.large).keyboardShortcut(.defaultAction)
    }

    private var message: String {
        switch machine.state {
        case .failed(let e): return e
        case .stopped: return "The system was shut down."
        case .starting: return "Starting…"
        default: return ""
        }
    }
}
