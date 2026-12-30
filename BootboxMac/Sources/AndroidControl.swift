import Foundation
import Virtualization

/// The line to Android behind the buttons: shell commands in, their output back (guest/android/screen.c).
@MainActor
final class AndroidControl: ObservableObject {
    @Published private(set) var ready = false      // Android has finished starting
    @Published private(set) var rotation = 0
    @Published var status = ""

    private var toGuest = Pipe(), fromGuest = Pipe()
    private var buffer = Data()
    private var waiting: [(Int32, String) -> Void] = []

    /// A fresh pair of pipes for a machine about to start.
    func attachment() -> VZFileHandleSerialPortAttachment {
        toGuest = Pipe(); fromGuest = Pipe(); buffer = Data(); waiting = []; ready = false; rotation = 0; status = ""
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
        run("while [ \"$(getprop sys.boot_completed)\" != 1 ]; do sleep 0.3; done") { [weak self] _, _ in
            guard let self else { return }
            self.ready = true
            // The charge first: Android switches itself off when a battery appears that is empty.
            self.run("setprop persist.sys.timezone \(TimeZone.current.identifier); dumpsys battery set ac 1; dumpsys battery set level 100; dumpsys battery set status 2; dumpsys battery set present 1")
        }
    }

    func key(_ code: Int, long: Bool = false) { run("input keyevent \(long ? "--longpress " : "")\(code)") }

    func setRotation(_ turn: Int) {
        rotation = turn
        run("cmd window fixed-to-user-rotation enabled; cmd window user-rotation lock \(turn)")
        run("@rotate \(turn)")
        run("sleep 0.3; service call SurfaceFlinger 1004 >/dev/null")   // one repaint in the new shape
    }

    /// Single quotes for the shell.
    static func quote(_ s: String) -> String { "'" + s.replacingOccurrences(of: "'", with: "'\\''") + "'" }

    /// Copies an app package into Android and installs it.
    func install(_ url: URL, shared: URL) {
        let name = "install-\(UUID().uuidString.prefix(8)).apk", copy = shared.appendingPathComponent(name)
        status = "Installing \(url.lastPathComponent)…"
        let open = url.startAccessingSecurityScopedResource()
        defer { if open { url.stopAccessingSecurityScopedResource() } }
        do { try FileManager.default.copyItem(at: url, to: copy) } catch { status = error.localizedDescription; return }
        run("cp /data/media/0/Shared/\(name) /data/local/tmp/\(name) && pm install -r -g /data/local/tmp/\(name); r=$?; rm -f /data/local/tmp/\(name); (exit $r)") { [weak self] code, text in
            try? FileManager.default.removeItem(at: copy)
            self?.status = code == 0 ? "\(url.lastPathComponent) is installed." : "Not installed: \(text)"
        }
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

#if DEBUG
extension Machine {
    /// BOOTBOX_SCRIPT: one action a line, run in order once Android is up - the same functions as the buttons.
    func runScript() {
        guard let path = ProcessInfo.processInfo.environment["BOOTBOX_SCRIPT"], let text = try? String(contentsOfFile: path, encoding: .utf8) else { return }
        func say(_ s: String) { FileHandle.standardError.write(Data((s + "\n").utf8)) }
        Task { @MainActor in
            while !control.ready { try? await Task.sleep(for: .seconds(0.2)) }
            say("READY")
            for line in text.split(separator: "\n") {
                let p = line.split(separator: " ", maxSplits: 1).map(String.init), a = p.count > 1 ? p[1] : ""
                switch p[0] {
                case "sleep": try? await Task.sleep(for: .seconds(Double(a) ?? 1))
                case "rotate": rotate(Int(a) ?? 1)
                case "key": control.key(Int(a) ?? 3)
                case "shot": control.screenshot(shared: shared) { say("SHOT \($0?.lastPathComponent ?? "none")") }
                case "install": control.install(URL(fileURLWithPath: a), shared: shared)
                case "status": say("STATUS " + control.status)
                default:
                    await withCheckedContinuation { c in control.run(String(line)) { say("[\($0)] \(line.prefix(60)) => \($1)"); c.resume() } }
                }
            }
            say("SCRIPT-DONE")
        }
    }
}
#endif
