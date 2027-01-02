import AppKit
import Foundation
import Virtualization

/// The line to Android behind the buttons: shell commands in, their output back (guest/android/screen.c).
@MainActor
final class AndroidControl: ObservableObject {
    @Published private(set) var ready = false      // Android has finished starting
    @Published private(set) var rotation = 0
    @Published var status = ""
    @Published var zoom: CGFloat = 1               // how much larger than the window the screen is shown

    private var toGuest = Pipe(), fromGuest = Pipe()
    private var buffer = Data()
    private var waiting: [(Int32, String) -> Void] = []

    /// A fresh pair of pipes for a machine about to start.
    func attachment() -> VZFileHandleSerialPortAttachment {
        toGuest = Pipe(); fromGuest = Pipe(); buffer = Data(); waiting = []; ready = false; rotation = 0; status = ""; zoom = 1
        fromGuest.fileHandleForReading.readabilityHandler = { [weak self] h in
            let d = h.availableData
            if d.isEmpty { h.readabilityHandler = nil; return }
            Task { @MainActor in self?.receive(d) }
        }
        return VZFileHandleSerialPortAttachment(fileHandleForReading: toGuest.fileHandleForReading,
                                                fileHandleForWriting: fromGuest.fileHandleForWriting)
    }

    /// Runs a shell command (as root); `done` gets its exit status and output.
    func run(_ command: String, done: ((Int32, String) -> Void)? = nil) {
        waiting.append { done?($0, $1) }
        try? toGuest.fileHandleForWriting.write(contentsOf: Data((command.replacingOccurrences(of: "\n", with: "; ") + "\n").utf8))
    }

    private func receive(_ d: Data) {
        buffer.append(d)
        while let mark = buffer.firstIndex(of: 1), let end = buffer[mark...].firstIndex(of: 10) {
            let text = String(decoding: buffer[..<mark], as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines)
            let word = String(decoding: buffer[(mark + 1)..<end], as: UTF8.self)
            buffer = Data(buffer[(end + 1)...])
            if word == "ready" { started() } else if !waiting.isEmpty { waiting.removeFirst()(Int32(word) ?? 255, text) }
        }
    }

    private func started() {
        #if DEBUG
        if ProcessInfo.processInfo.environment["BOOTBOX_EARLY"] != nil { ready = true; return }   // to look at a start that fails
        #endif
        run("while [ \"$(getprop sys.boot_completed)\" != 1 ]; do sleep 0.3; done")
        // The home screen keeps its upright layout, squeezed, on a phone that lies on its side unless it is allowed to turn.
        // The terminal came later than the home screen: its icon goes into the first free place of the bottom row, once.
        run(Self.terminalIcon)
        run("p=/data/data/com.android.launcher3/shared_prefs/com.android.launcher3.prefs.xml; i=0; while [ ! -s $p ] && [ $i -lt 20 ]; do sleep 0.3; i=$((i+1)); done; [ -s $p ] && ! grep -q pref_allowRotation $p && { am force-stop com.android.launcher3; x=$(sed 's#</map>#<boolean name=\"pref_allowRotation\" value=\"true\" /></map>#' $p); echo \"$x\" > $p; input keyevent 3; }; true") { [weak self] _, _ in
            guard let self else { return }
            self.ready = true
            // The charge first: Android switches itself off when a battery appears that is empty.
            self.run("dumpsys battery set ac 1; dumpsys battery set level 100; dumpsys battery set status 2; dumpsys battery set present 1")
            // Awake while it is plugged in (the battery page can unplug it); the image's "never" shows up as "null" in the settings.
            self.run("settings put global stay_on_while_plugged_in 7; [ \"$(settings get system screen_off_timeout)\" -le 1800000 ] || settings put system screen_off_timeout 1800000")
            // App packages from the web or the Files app may be installed without a detour through the settings.
            self.run("for p in com.android.documentsui com.bootbox.web com.android.providers.downloads com.android.providers.downloads.ui; do appops set $p REQUEST_INSTALL_PACKAGES allow; done; [ \"$(settings get global bootbox_name)\" = 1 ] || { settings put global device_name Bootbox; settings put global bootbox_name 1; }")
        }
    }

    private static let terminalIcon = """
        [ "$(settings get global bootbox_terminal)" = 1 ] || { d=/data/data/com.android.launcher3/databases/launcher.db; i=0
        while [ $i -lt 20 ] && [ "$(sqlite3 $d 'select count(*) from favorites' 2>/dev/null || echo 0)" -lt 5 ]; do sleep 0.3; i=$((i+1)); done
        y=$(sqlite3 $d "select max(cellY) from favorites where container=-100 and screen=0 and itemType=0")
        x=0; while [ -n "$y" ] && [ $x -lt 4 ] && [ "$(sqlite3 $d "select count(*) from favorites where container=-100 and screen=0 and cellX=$x and cellY=$y")" != 0 ]; do x=$((x+1)); done
        [ -n "$y" ] && [ $x -lt 4 ] && am force-stop com.android.launcher3 && sqlite3 $d "insert into favorites (_id,title,intent,container,screen,cellX,cellY,spanX,spanY,itemType,profileId) select max(_id)+1,'Terminal','#Intent;action=android.intent.action.MAIN;category=android.intent.category.LAUNCHER;launchFlags=0x10200000;component=com.bootbox.terminal/.Terminal;end',-100,0,$x,$y,1,1,0,0 from favorites"
        settings put global bootbox_terminal 1; input keyevent 3; }; true
        """.split(separator: "\n").joined(separator: "; ")

    func key(_ code: Int, long: Bool = false) { run("input keyevent \(long ? "--longpress " : "")\(code)") }

    func setRotation(_ turn: Int) {
        rotation = turn
        run("cmd window fixed-to-user-rotation enabled; cmd window user-rotation lock \(turn)")
        run("@rotate \(turn)")
        run("sleep 0.3; service call SurfaceFlinger 1004 >/dev/null")   // one repaint in the new shape
    }

    /// Single quotes for the shell.
    static func quote(_ s: String) -> String { "'" + s.replacingOccurrences(of: "'", with: "'\\''") + "'" }

    static let packageTypes = ["apk", "apks", "xapk"]

    /// Copies an app package, or a set of split ones, into Android and installs it.
    func install(_ url: URL, shared: URL) {
        let name = "install-\(UUID().uuidString.prefix(8)).\(url.pathExtension.lowercased())", copy = shared.appendingPathComponent(name)
        status = "Installing \(url.lastPathComponent)…"
        let open = url.startAccessingSecurityScopedResource()
        defer { if open { url.stopAccessingSecurityScopedResource() } }
        do { try FileManager.default.copyItem(at: url, to: copy) } catch { status = error.localizedDescription; return }
        run("bootbox-install /data/media/0/Shared/\(name)") { [weak self] code, text in
            try? FileManager.default.removeItem(at: copy)
            self?.status = code == 0 ? "\(url.lastPathComponent) is installed." : "\(url.lastPathComponent) was not installed. \(Self.explain(text))"
        }
    }

    /// Android's reason for refusing a package, in words.
    static func explain(_ t: String) -> String {
        for (key, words) in [
            ("NO_MATCHING_ABIS", "It has no ARM64 version. Apple silicon runs 64-bit ARM code only, not 32-bit ARM or Intel."),
            ("OLDER_SDK", "It needs a newer Android than 12."),
            ("UPDATE_INCOMPATIBLE", "The same app with another signature is installed. Uninstall that one first."),
            ("VERSION_DOWNGRADE", "A newer version is installed. Uninstall that one first."),
            ("MISSING_SPLIT", "It is one part of an app that comes in several. Use its .apks or .xapk file."),
            ("NO_CERTIFICATES", "It is not signed."), ("NOT_APK", "It is not an app package."), ("PARSE_FAILED", "It is damaged or not an app package."),
            ("INSUFFICIENT_STORAGE", "Android's storage is full.")] where t.contains(key) { return words }
        return t
    }

    /// A picture of the screen, saved in the shared folder.
    func screenshot(shared: URL, done: @escaping (URL?) -> Void) {
        let f = DateFormatter(); f.dateFormat = "yyyy-MM-dd HH.mm.ss"
        let name = "Android \(f.string(from: Date())).png"
        run("screencap -p /data/local/tmp/s.png && cp /data/local/tmp/s.png \(Self.quote("/data/media/0/Shared/" + name))") { [weak self] code, text in
            self?.status = code == 0 ? "Saved in the shared folder: \(name)" : "No screenshot: \(text)"
            done(code == 0 ? shared.appendingPathComponent(name) : nil)
        }
    }
}

extension Machine {
    /// App packages dropped on Android's screen.
    @discardableResult func dropped(_ urls: [URL]) -> Bool {
        let packages = urls.filter { AndroidControl.packageTypes.contains($0.pathExtension.lowercased()) }
        packages.forEach { control.install($0, shared: shared) }
        if packages.isEmpty { control.status = "Only app packages (.apk, .apks, .xapk) can be dropped here; other files go in the shared folder." }
        return !packages.isEmpty
    }
}

#if DEBUG
extension Machine {
    /// BOOTBOX_SCRIPT: one action a line, run in order once Android is up - the same functions as the buttons.
    func runScript() {
        if let t = ProcessInfo.processInfo.environment["BOOTBOX_QUIT"].flatMap(Double.init) {
            Timer.scheduledTimer(withTimeInterval: t, repeats: false) { _ in
                FileHandle.standardError.write(Data("QUIT \(Date())\n".utf8)); atexit { fputs("EXIT \(Date())\n", stderr) }; NSApp.terminate(nil)
            }
        }
        guard let path = ProcessInfo.processInfo.environment["BOOTBOX_SCRIPT"], let text = try? String(contentsOfFile: path, encoding: .utf8) else { return }
        func say(_ s: String) { FileHandle.standardError.write(Data((s + "\n").utf8)) }
        Task { @MainActor in
            while !control.ready { try? await Task.sleep(for: .seconds(0.2)) }
            say("READY")
            var lines = text.split(separator: "\n").map(String.init), next = 0
            while true {
                if next == lines.count {   // BOOTBOX_FOLLOW: what is added to the file later is run too
                    guard ProcessInfo.processInfo.environment["BOOTBOX_FOLLOW"] != nil else { break }
                    try? await Task.sleep(for: .seconds(0.2))
                    lines = ((try? String(contentsOfFile: path, encoding: .utf8)) ?? "").split(separator: "\n").map(String.init)
                    if lines.count < next { next = lines.count }
                    continue
                }
                let line = lines[next]; next += 1
                let p = line.split(separator: " ", maxSplits: 1).map(String.init), a = p.count > 1 ? p[1] : ""
                switch p[0] {
                case "sleep": try? await Task.sleep(for: .seconds(Double(a) ?? 1))
                case "rotate": rotate(Int(a) ?? 1)
                case "more": NotificationCenter.default.post(name: .init("bootbox-more"), object: a.isEmpty ? nil : a); try? await Task.sleep(for: .seconds(0.8)); NotificationCenter.default.post(name: .init("bootbox-more"), object: a.isEmpty ? nil : a)
                case "size":
                    let n = a.split(separator: " ").compactMap { Double($0) }
                    if let w = NSApp.windows.first(where: { $0.contentView != nil && $0.isVisible }) { w.setContentSize(NSSize(width: n[0], height: n[1])); NotificationCenter.default.post(name: NSWindow.didEndLiveResizeNotification, object: w) }
                case "full": NSApp.windows.first { $0.isVisible }?.toggleFullScreen(nil); try? await Task.sleep(for: .seconds(2))
                case "zoom": control.zoom = Double(a) ?? 1
                case "key": control.key(Int(a) ?? 3)
                case "shot": control.screenshot(shared: shared) { say("SHOT \($0?.lastPathComponent ?? "none")") }
                case "install": control.install(URL(fileURLWithPath: a), shared: shared)
                case "click", "drag", "scroll", "type", "drop": await act(p[0], a)
                case "status": say("STATUS " + control.status)
                default:
                    await withCheckedContinuation { c in control.run(String(line)) { say("[\($0)] \(line.prefix(60)) => \($1)"); c.resume() } }
                }
            }
            say("SCRIPT-DONE")
        }
    }

    /// Input as the Mac would send it: positions are points of the window from its top left corner.
    private func act(_ what: String, _ a: String) async {
        guard let w = NSApp.windows.first(where: { $0.contentView != nil && $0.isVisible }), let content = w.contentView else { return }
        let n = a.split(separator: " ").compactMap { Double($0) }
        func at(_ x: Double, _ y: Double) -> NSPoint { NSPoint(x: x, y: w.frame.height - y) }
        func mouse(_ t: NSEvent.EventType, _ p: NSPoint) {
            if let e = NSEvent.mouseEvent(with: t, location: p, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: w.windowNumber, context: nil, eventNumber: 0, clickCount: 1, pressure: 1) {
                // a window in the background swallows the first click: give it to the view itself
                guard !w.isKeyWindow, let v = content.hitTest(p) as? VZVirtualMachineView else { w.sendEvent(e); return }
                switch t { case .leftMouseDown: v.mouseDown(with: e); case .leftMouseUp: v.mouseUp(with: e); case .leftMouseDragged: v.mouseDragged(with: e); default: v.mouseMoved(with: e) }
            }
        }
        func pause(_ s: Double) async { try? await Task.sleep(for: .seconds(s)) }
        switch what {
        case "click": mouse(.mouseMoved, at(n[0], n[1])); await pause(0.05); mouse(.leftMouseDown, at(n[0], n[1])); await pause(0.08); mouse(.leftMouseUp, at(n[0], n[1]))
        case "drag":
            mouse(.leftMouseDown, at(n[0], n[1]))
            for i in 1...12 { await pause(0.015); let f = Double(i) / 12; mouse(.leftMouseDragged, at(n[0] + (n[2] - n[0]) * f, n[1] + (n[3] - n[1]) * f)) }
            mouse(.leftMouseUp, at(n[2], n[3]))
        case "scroll":
            mouse(.mouseMoved, at(n[0], n[1]))
            for _ in 0..<max(1, Int(abs(n[2]))) {
                if let c = CGEvent(scrollWheelEvent2Source: nil, units: .line, wheelCount: 1, wheel1: n[2] < 0 ? -1 : 1, wheel2: 0, wheel3: 0), let e = NSEvent(cgEvent: c) { content.hitTest(at(n[0], n[1]))?.scrollWheel(with: e) }
                await pause(0.03)
            }
        case "type":
            let codes: [Character: UInt16] = ["a": 0, "s": 1, "d": 2, "f": 3, "h": 4, "g": 5, "z": 6, "x": 7, "c": 8, "v": 9, "b": 11, "q": 12, "w": 13, "e": 14, "r": 15, "y": 16, "t": 17, "1": 18, "2": 19, "3": 20, "4": 21, "6": 22, "5": 23, "=": 24, "9": 25, "7": 26, "8": 28, "0": 29, "o": 31, "u": 32, "i": 34, "p": 35, "l": 37, "j": 38, "k": 40, "/": 44, "n": 45, "m": 46, ".": 47, "_": 49, "\\": 36]
            for c in a { for t in [NSEvent.EventType.keyDown, .keyUp] {
                if let code = codes[c], let e = NSEvent.keyEvent(with: t, location: .zero, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: w.windowNumber, context: nil, characters: String(c), charactersIgnoringModifiers: String(c), isARepeat: false, keyCode: code) { w.sendEvent(e) }
                await pause(0.03)
            } }
        default:   // which view takes files dropped at the middle of Android's screen, and what it does with one
            let board = NSPasteboard(name: NSPasteboard.Name("bootbox-test")); board.clearContents(); board.writeObjects([NSURL(fileURLWithPath: a)])
            var v = content.hitTest(NSPoint(x: content.bounds.midX, y: content.bounds.midY)); while let x = v, !x.registeredDraggedTypes.contains(.fileURL) { v = x.superview }
            let info = TestDrag(board, w), taken = v.map { $0.draggingEntered(info) == .copy && $0.prepareForDragOperation(info) && $0.performDragOperation(info) } ?? false
            FileHandle.standardError.write(Data("DROP on \(v.map { "\(type(of: $0))" } ?? "nothing"): \(taken)\n".utf8))
        }
    }
}
/// A drag as the Finder would deliver it.
private final class TestDrag: NSObject, NSDraggingInfo {
    let draggingPasteboard: NSPasteboard, draggingDestinationWindow: NSWindow?
    init(_ b: NSPasteboard, _ w: NSWindow) { draggingPasteboard = b; draggingDestinationWindow = w }
    var draggingSourceOperationMask: NSDragOperation { .copy }
    var draggingLocation: NSPoint { .zero }
    var draggedImageLocation: NSPoint { .zero }
    var draggedImage: NSImage? { nil }
    var draggingSource: Any? { nil }
    var draggingSequenceNumber: Int { 1 }
    func slideDraggedImage(to screenPoint: NSPoint) {}
    var draggingFormation: NSDraggingFormation = .default
    var animatesToDestination = false
    var numberOfValidItemsForDrop = 1
    func enumerateDraggingItems(options: NSDraggingItemEnumerationOptions, for view: NSView?, classes: [AnyClass], searchOptions: [NSPasteboard.ReadingOptionKey: Any], using block: @escaping (NSDraggingItem, Int, UnsafeMutablePointer<ObjCBool>) -> Void) {}
    var springLoadingHighlight: NSSpringLoadingHighlight { .none }
    func resetSpringLoading() {}
}
#endif
