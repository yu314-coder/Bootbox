import SwiftUI
import Virtualization

@main
struct BootboxMacApp: App {
    @NSApplicationDelegateAdaptor(Delegate.self) private var delegate
    @StateObject private var machine = Machine()
    @StateObject private var installer = Installer()
    var body: some Scene {
        Window("Bootbox", id: "main") {
            ContentView(machine: machine, installer: installer)
                .onAppear { delegate.machine = machine }
        }
        .defaultSize(width: 1180, height: 760)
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
    #if DEBUG
    func applicationWillFinishLaunching(_ n: Notification) { Aside.start() }
    #endif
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

#if DEBUG
/// A machine's view stops drawing when other windows cover it. With BOOTBOX_ASIDE=points the window stands at the screen's edge, that
/// much of it in sight above the others, so that pictures can be taken of it while the Mac is used.
enum Aside {
    static func start() {
        guard let n = ProcessInfo.processInfo.environment["BOOTBOX_ASIDE"].flatMap(Double.init) else { return }
        let inSight = CGFloat(n)
        for n in [NSWindow.didUpdateNotification, NSWindow.didMoveNotification, NSWindow.didResizeNotification] {
            NotificationCenter.default.addObserver(forName: n, object: nil, queue: .main) { n in
                MainActor.assumeIsolated {
                    guard let w = n.object as? NSWindow, w.styleMask.contains(.titled), !w.styleMask.contains(.fullScreen), w.sheetParent == nil, let s = NSScreen.main?.frame else { return }
                    w.level = .floating
                    if w.frame.minX != s.maxX - inSight { w.setFrameOrigin(NSPoint(x: s.maxX - inSight, y: w.frame.minY)) }
                }
            }
        }
    }
}
#endif

/// The machine's screen, which can take files dropped on it.
final class ScreenView: VZVirtualMachineView {
    /// Only a view that is in a window gets the machine's picture: SwiftUI also makes views that it throws away, and the
    /// display goes to the last one that asked.
    var machine: VZVirtualMachine? { didSet { if machine !== oldValue { connect() } } }
    private func connect() {
        let m = window == nil ? nil : machine
        if virtualMachine !== m { virtualMachine = m }
    }
    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow(); connect()
        if window != nil { DispatchQueue.main.async { [weak self] in self.map { _ = $0.window?.makeFirstResponder($0) } } }
    }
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
    var turn = 0
    func makeNSView(context: Context) -> ScreenView {
        let v = ScreenView()
        let g = GpuView(frame: v.bounds); g.autoresizingMask = [.width, .height]; v.addSubview(g)
        v.onDrop = onDrop
        v.capturesSystemKeys = false
        v.scrollsByTouch = !resizes
        v.automaticallyReconfiguresDisplay = resizes
        v.machine = vm
        return v
    }
    func updateNSView(_ v: ScreenView, context: Context) {
        v.machine = vm
        v.subviews.compactMap { $0 as? GpuView }.forEach { if $0.turn != Int32(turn) { $0.turn = Int32(turn) } }
    }
}

/// Gives the window Android's proportions, so that the screen fills it: when Android starts or turns, and again each time
/// the window was resized by hand. In full screen the screen sits in the middle.
struct WindowFit: NSViewRepresentable {
    let shape: CGSize
    let extra: CGFloat        // the buttons beside the screen
    final class Fitter: NSView {
        var shape = CGSize.zero, extra: CGFloat = 0
        private var mark: NSObjectProtocol?
        override func viewDidMoveToWindow() {
            mark.map(NotificationCenter.default.removeObserver); mark = nil
            guard let w = window else { return }
            mark = NotificationCenter.default.addObserver(forName: NSWindow.didEndLiveResizeNotification, object: w, queue: .main) { [weak self] _ in MainActor.assumeIsolated { self?.fit(first: false) } }
            DispatchQueue.main.async { self.fit(first: true) }
        }
        func fit(first: Bool) {
            guard let w = window, shape.width > 0, !w.styleMask.contains(.fullScreen), let room = w.screen?.visibleFrame else { return }
            let bar = w.frame.height - w.contentLayoutRect.height
            var width = w.contentLayoutRect.width - extra
            if first {   // a good size to begin with: a tablet's or phone's points, as far as the Mac's screen has room
                width = shape.width > shape.height ? 1280 : 420
            }
            let most = min(room.width - extra, (room.height - bar) * shape.width / shape.height)
            width = max(shape.width > shape.height ? 720 : 300, min(width, most)).rounded()
            let size = NSSize(width: width + extra, height: (width * shape.height / shape.width).rounded() + bar)
            var f = NSRect(x: w.frame.minX, y: w.frame.maxY - size.height, width: size.width, height: size.height)
            f.origin.x = min(max(f.minX, room.minX), room.maxX - f.width); f.origin.y = min(max(f.minY, room.minY), room.maxY - f.height)
            if f != w.frame { w.setFrame(f, display: true, animate: !first) }
        }
    }
    func makeNSView(context: Context) -> Fitter { let v = Fitter(); v.shape = shape; v.extra = extra; return v }
    func updateNSView(_ v: Fitter, context: Context) {
        guard v.shape != shape else { return }
        v.shape = shape; DispatchQueue.main.async { v.fit(first: true) }
    }
}

/// Android's screen with its buttons; app packages can be dropped on it.
struct AndroidScreen: View {
    @ObservedObject var machine: Machine
    @ObservedObject var control: AndroidControl
    let vm: VZVirtualMachine
    @State private var zoom = false
    @State private var message = ""
    static let bar: CGFloat = 52
    var body: some View {
        let shape = machine.androidShape
        HStack(spacing: 0) {
            GeometryReader { g in
                ScrollView(zoom ? [.horizontal, .vertical] : []) {
                    MachineView(vm: vm, onDrop: { machine.dropped($0) }, resizes: false, turn: control.rotation)
                        .frame(width: g.size.width * (zoom ? 2 : 1), height: g.size.height * (zoom ? 2 : 1))
                }
            }
            .background(.black)
            .overlay { if !control.ready { AndroidStarting(since: machine.started) } }
            .overlay(alignment: .bottom) {
                if !message.isEmpty {
                    Text(message).font(.callout).padding(.horizontal, 16).padding(.vertical, 10).background(.regularMaterial, in: Capsule())
                        .shadow(radius: 8, y: 2).padding(.bottom, 64).padding(.horizontal, 24).allowsHitTesting(false).transition(.opacity)
                }
            }
            AndroidToolbar(machine: machine, control: control, zoom: $zoom).frame(width: Self.bar)
        }
        .background(WindowFit(shape: shape, extra: Self.bar))
        .animation(.easeOut(duration: 0.2), value: message)
        .task(id: control.status) {   // shown for a few seconds
            message = control.status
            if !message.hasSuffix("…") { try? await Task.sleep(for: .seconds(6)); if !Task.isCancelled { message = "" } }
        }
    }
}

/// Covers the screen until Android's home screen is there.
struct AndroidStarting: View {
    let since: Date
    var body: some View {
        ZStack {
            Color(red: 0.06, green: 0.07, blue: 0.09)
            VStack(spacing: 18) {
                Text("🤖").font(.system(size: 64))
                Text("Starting Android").font(.title2.weight(.semibold))
                ProgressView().progressViewStyle(.linear).frame(width: 220)
                TimelineView(.periodic(from: since, by: 1)) { t in
                    Text(t.date.timeIntervalSince(since) < 20 ? " " : "The first start sets the apps up and takes longer.")
                        .font(.callout).foregroundStyle(.secondary)
                }
            }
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
        .frame(minWidth: machine.vm == nil ? 800 : 340, minHeight: machine.vm == nil ? 560 : 440)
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
            if machine.guest == .android {
                Picker("Device", selection: $machine.device) { ForEach(AndroidDevice.allCases) { Text($0.title).tag($0) } }.pickerStyle(.segmented).fixedSize()
            }
            if machine.gpu.available, machine.installed(machine.guest), !installer.hasUpdate(machine.guest, in: machine.base) {
                Picker("Graphics", selection: $machine.prefersCores) {
                    Text(machine.guest == .android ? "GPU, OpenGL ES 2.0" : "GPU, OpenGL 2.1").tag(false)
                    Text(machine.guest == .android ? "Processor cores, OpenGL ES 3.1" : "Processor cores, OpenGL 4.5").tag(true)
                }.pickerStyle(.segmented).fixedSize().help("The Mac's GPU is many times faster. A program that needs a newer OpenGL than it offers here runs with the processor cores.")
            }
            Text("\(Machine.cores) cores · \(Machine.memory >> 30) GB · \(graphics)").font(mono).foregroundStyle(.secondary)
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
            machine.refresh(); machine.gpu.start()
            #if DEBUG
            if let d = ProcessInfo.processInfo.environment["BOOTBOX_DEVICE"].flatMap(AndroidDevice.init) { machine.device = d }
            guard !Self.launched else { return }
            Self.launched = true
            if let p = ProcessInfo.processInfo.environment["BOOTBOX_USE"] { machine.use(folder: URL(fileURLWithPath: p, isDirectory: true)) }
            FileHandle.standardError.write(Data("FOLDER \(machine.base.path) \(machine.state) sandboxed \(NSHomeDirectory().contains("Containers"))\n".utf8))
            if CommandLine.arguments.contains("--boot"), machine.state == .ready { machine.start(display: size) }
            if CommandLine.arguments.contains("--install") { install(machine.guest) }
            if CommandLine.arguments.contains("--update") { installer.install(machine.guest, in: machine.base, update: true) { machine.refresh(); FileHandle.standardError.write(Data("UPDATED \(installer.errors[machine.guest] ?? "ok")\n".utf8)) } }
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

    /// What the system's programs draw with.
    private var graphics: String {
        if installer.hasUpdate(machine.guest, in: machine.base) { return "graphics on the processor cores until the update" }
        return !machine.gpu.available ? "graphics on \(machine.gpu.name)" : machine.prefersCores ? "graphics on the processor cores" : "graphics on the \(machine.gpu.name)"
    }

    private func install(_ g: Guest) { installer.install(g, in: machine.base) { machine.refresh() } }

    @ViewBuilder private func mainButton(size: CGSize) -> some View {
        let g = machine.guest
        HStack {
            if machine.installed(g) {
                if installer.hasUpdate(g, in: machine.base), let s = Catalog.shared[g] {
                    Button("Update (\(Installer.bytes(s.update.download)))") { installer.install(g, in: machine.base, update: true) { machine.refresh() } }
                        .disabled(installer.running[g] != nil || machine.state == .starting).buttonStyle(.bordered)
                        .help("Your files, apps and settings stay.\(g == .android ? " Changes to system files are put back." : "")")
                }
                Button("Boot ▶") { machine.start(display: size) }.disabled(machine.state == .starting || installer.running[g] != nil)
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
