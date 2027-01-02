import SwiftUI
import Virtualization

@main
struct BootboxMacApp: App {
    @NSApplicationDelegateAdaptor(Delegate.self) private var delegate
    @StateObject private var machine = Machine()
    @StateObject private var installer = Installer()
    @StateObject private var machines = Machines()
    private var android: Bool { machine.vm != nil && machine.guest == .android }
    var body: some Scene {
        Window("Bootbox", id: "main") {
            ContentView(machine: machine, installer: installer, machines: machines)
                .onAppear { delegate.machine = machine; delegate.machines = machines }
        }
        .defaultSize(width: 1180, height: 760)
        .commands {
            CommandMenu("System") {
                Button("Shut Down") { machine.requestStop() }.disabled(machine.vm == nil)
                Button("Power Off") { machine.powerOff() }.disabled(machine.vm == nil)
                Divider()
                Button("Show Shared Folder") { NSWorkspace.shared.open(machine.shared) }
            }
            CommandGroup(before: .toolbar) {
                Button("Zoom In") { machine.control.zoom = min(machine.control.zoom * 1.5, AndroidZoom.most) }.keyboardShortcut("+").disabled(!android)
                Button("Zoom Out") { machine.control.zoom = max(machine.control.zoom / 1.5, 1) }.keyboardShortcut("-").disabled(!android)
                Button("Fit to Window") { machine.control.zoom = 1 }.keyboardShortcut("0").disabled(!android)
                Divider()
            }
            CommandGroup(replacing: .help) {
                Link("Sources and Licences of the Systems", destination: Catalog.shared.source)
                Link("Privacy Policy", destination: URL(string: "https://yu314-coder.github.io/privacy.html")!)
            }
        }
        WindowGroup("Machine", id: "machine", for: UUID.self) { $id in
            if let id { OwnWindow(runner: machines.runner(id), machines: machines, shared: machine.shared) }
        }
        .defaultSize(width: 1180, height: 760).commandsRemoved()
        WindowGroup("Terminal", id: "terminal", for: TerminalWindow.Target.self) { $t in
            if let t { TerminalWindow(target: t, machine: machine, machines: machines) }
        }
        .defaultSize(width: 760, height: 460).commandsRemoved()
    }
}

/// Quitting shuts the running systems down first, so that nothing in them is lost.
@MainActor
final class Delegate: NSObject, NSApplicationDelegate {
    weak var machine: Machine?
    weak var machines: Machines?
    #if DEBUG
    func applicationWillFinishLaunching(_ n: Notification) { Aside.start() }
    #endif
    /// A machine whose window was closed goes on running; the app then stays, too.
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { machines?.running.isEmpty ?? true }
    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows v: Bool) -> Bool { true }

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        let own = machines?.running ?? []
        guard machine?.vm != nil || !own.isEmpty else { return .terminateNow }
        if !own.isEmpty, !ask(own.count == 1 ? "“\(name(own[0]))” is running." : "\(own.count) machines are running.", "They are asked to shut down before Bootbox quits.", "Shut Down and Quit") { return .terminateCancel }
        if machine?.vm != nil { machine?.requestStop() }
        own.forEach { $0.requestStop() }
        Task {
            for _ in 0..<(own.isEmpty ? 150 : 300) where machine?.vm != nil || own.contains(where: { $0.vm != nil }) { try? await Task.sleep(for: .seconds(0.1)) }
            let left = own.filter { $0.vm != nil }
            if let first = left.first, !ask("“\(name(first))” has not shut down.", "Not every system answers the power button, an installer for example. Powering it off is like pulling the plug: what is not saved is lost.", "Power Off and Quit") {
                sender.reply(toApplicationShouldTerminate: false); return
            }
            sender.reply(toApplicationShouldTerminate: true)
        }
        return .terminateLater
    }
    private func name(_ r: Runner) -> String { machines?[r.id]?.name ?? "" }
    private func ask(_ title: String, _ text: String, _ yes: String) -> Bool {
        let a = NSAlert(); a.messageText = title; a.informativeText = text; a.addButton(withTitle: yes); a.addButton(withTitle: "Cancel")
        return a.runModal() == .alertFirstButtonReturn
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
    /// Gives the system the size of the window in points, for systems that do not know Retina screens: everything in them
    /// would be half as large with the real pixels.
    var followsPoints = false
    private var sizing: Timer?
    override func setFrameSize(_ s: NSSize) {
        super.setFrameSize(s)
        guard followsPoints else { return }
        sizing?.invalidate()
        sizing = Timer.scheduledTimer(withTimeInterval: 0.3, repeats: false) { [weak self] _ in MainActor.assumeIsolated { self?.followSize() } }
    }
    func followSize() {
        guard let d = machine?.graphicsDevices.first?.displays.first, bounds.width > 100 else { return }
        let s = CGSize(width: max(640, Int(bounds.width) / 8 * 8), height: max(480, Int(bounds.height) / 8 * 8))
        if d.sizeInPixels != s { try? d.reconfigure(sizeInPixels: s) }
    }
    var onDrop: (([URL]) -> Bool)? { didSet { if onDrop == nil { unregisterDraggedTypes() } else { registerForDraggedTypes([.fileURL]) } } }
    private func files(_ i: NSDraggingInfo) -> [URL] {
        i.draggingPasteboard.readObjects(forClasses: [NSURL.self], options: [.urlReadingFileURLsOnly: true]) as? [URL] ?? []
    }
    override func draggingEntered(_ i: NSDraggingInfo) -> NSDragOperation { onDrop != nil && !files(i).isEmpty ? .copy : [] }
    override func draggingUpdated(_ i: NSDraggingInfo) -> NSDragOperation { draggingEntered(i) }
    override func prepareForDragOperation(_ i: NSDraggingInfo) -> Bool { onDrop != nil }
    override func performDragOperation(_ i: NSDraggingInfo) -> Bool { onDrop?(files(i)) ?? false }

    var scrollsByTouch = false
    lazy var finger = ScrollFinger(self) { [weak self] in self?.touch($0, $1) }
    var onMagnify: ((NSEvent) -> Void)?
    override func scrollWheel(with e: NSEvent) { if scrollsByTouch { finger.scroll(e) } else { super.scrollWheel(with: e) } }
    override func magnify(with e: NSEvent) { if let onMagnify { onMagnify(e) } else { super.magnify(with: e) } }

    private func touch(_ t: NSEvent.EventType, _ p: NSPoint) {
        guard let w = window, let e = NSEvent.mouseEvent(with: t, location: p, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: w.windowNumber, context: nil, eventNumber: 0, clickCount: 1, pressure: t == .leftMouseUp ? 0 : 1) else { return }
        switch t { case .leftMouseDown: mouseDown(with: e); case .leftMouseUp: mouseUp(with: e); default: mouseDragged(with: e) }
    }
}

/// The screen of a Linux system: as large as the window.
struct MachineView: NSViewRepresentable {
    let vm: VZVirtualMachine
    func makeNSView(context: Context) -> ScreenView {
        let v = ScreenView()
        let g = GpuView(frame: v.bounds); g.autoresizingMask = [.width, .height]; v.addSubview(g)
        v.capturesSystemKeys = false
        v.automaticallyReconfiguresDisplay = true
        v.machine = vm
        return v
    }
    func updateNSView(_ v: ScreenView, context: Context) { v.machine = vm }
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
    @State private var message = ""
    static let bar: CGFloat = 52
    var body: some View {
        let shape = machine.androidShape
        HStack(spacing: 0) {
            AndroidMachineView(vm: vm, onDrop: { machine.dropped($0) }, shape: shape, turn: control.rotation, zoom: $control.zoom)
            .background(.black)
            .overlay { if !control.ready { AndroidStarting(since: machine.started) } }
            .overlay(alignment: .bottom) {
                if !message.isEmpty {
                    Text(message).font(.callout).padding(.horizontal, 16).padding(.vertical, 10).background(.regularMaterial, in: Capsule())
                        .shadow(radius: 8, y: 2).padding(.bottom, 64).padding(.horizontal, 24).allowsHitTesting(false).transition(.opacity)
                }
            }
            AndroidToolbar(machine: machine, control: control).frame(width: Self.bar)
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
