import SwiftUI
import Virtualization
import WebKit

/// What a terminal window talks to.
@MainActor
protocol TerminalLine: AnyObject {
    /// `take` gets everything the system writes from now on, after what it wrote before.
    func open(_ take: @escaping (Data) -> Void)
    func send(_ d: Data)
    func size(columns: Int, rows: Int)
    func close()
}

/// A machine's text console. It keeps the last part of what was written, for a window that opens later.
@MainActor
final class TextLine: TerminalLine {
    private var toGuest = Pipe(), fromGuest = Pipe(), kept = Data()
    private var take: ((Data) -> Void)?
    func attachment() -> VZFileHandleSerialPortAttachment {
        toGuest = Pipe(); fromGuest = Pipe(); kept = Data()
        fromGuest.fileHandleForReading.readabilityHandler = { [weak self] h in
            let d = h.availableData
            if d.isEmpty { h.readabilityHandler = nil; return }
            Task { @MainActor in
                guard let self else { return }
                self.kept.append(d); if self.kept.count > 400_000 { self.kept = Data(self.kept.suffix(200_000)) }
                self.take?(d)
            }
        }
        return VZFileHandleSerialPortAttachment(fileHandleForReading: toGuest.fileHandleForReading, fileHandleForWriting: fromGuest.fileHandleForWriting)
    }
    var text: String { String(decoding: kept, as: UTF8.self) }
    func open(_ take: @escaping (Data) -> Void) { self.take = take; if !kept.isEmpty { take(kept) } }
    func send(_ d: Data) { try? toGuest.fileHandleForWriting.write(contentsOf: d) }
    func size(columns: Int, rows: Int) {}      // a serial line has no size: `stty cols … rows …` tells the system
    func close() { take = nil }
}

/// A root shell in Android (guest/android/su.c, "--line"): a connection of its own for each window.
@MainActor
final class ShellLine: TerminalLine {
    static let port: UInt32 = 7003
    private weak var machine: Machine?
    private var connection: VZVirtioSocketConnection?, handle: FileHandle?
    private var take: ((Data) -> Void)?, last = (80, 24)
    init(_ m: Machine) { machine = m }

    func open(_ take: @escaping (Data) -> Void) { self.take = take; connect(tries: 20) }
    private func say(_ s: String) { take?(Data((s.replacingOccurrences(of: "\n", with: "\r\n") + "\r\n").utf8)) }
    private func connect(tries: Int) {
        guard take != nil, let machine else { return }
        guard machine.guest == .android, let d = machine.vm?.socketDevices.first as? VZVirtioSocketDevice else { say("Android is not running."); return }
        d.connect(toPort: Self.port) { [weak self] r in
            guard let self, self.take != nil else { return }
            switch r {
            case .success(let c):
                let h = FileHandle(fileDescriptor: c.fileDescriptor, closeOnDealloc: false)
                self.connection = c; self.handle = h
                h.readabilityHandler = { [weak self] h in
                    let d = h.availableData
                    if d.isEmpty { h.readabilityHandler = nil }
                    Task { @MainActor in
                        guard let self, self.handle === h else { return }
                        if d.isEmpty { self.end(); self.say("\n[The shell has ended. Press Return for a new one.]") } else { self.take?(d) }
                    }
                }
                self.size(columns: self.last.0, rows: self.last.1)
            case .failure:
                if tries > 1 { DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) { self.connect(tries: tries - 1) } }
                else { self.say(Installer.outdated(.android, in: machine.base) ? "The terminal comes with the update of Android: shut it down and press Update on the start page." : "Android's shell does not answer.") }
            }
        }
    }
    private func frame(_ kind: UInt8, _ d: Data) {
        guard let h = handle else { return }
        for i in stride(from: 0, to: d.count, by: 4096) {
            let part = d.dropFirst(i).prefix(4096)
            do { try h.write(contentsOf: Data([kind, UInt8(part.count & 255), UInt8(part.count >> 8)]) + part) } catch { return }
        }
    }
    func send(_ d: Data) {
        if handle == nil { if d.first == 13, connection == nil { connect(tries: 3) }; return }
        frame(0, d)
    }
    func size(columns: Int, rows: Int) {
        last = (columns, rows)
        frame(1, Data([UInt8(columns & 255), UInt8(columns >> 8), UInt8(rows & 255), UInt8(rows >> 8)]))
    }
    private func end() { handle?.readabilityHandler = nil; handle = nil; connection?.close(); connection = nil }
    func close() { take = nil; end() }
}

/// The terminal page (terminal/terminal.html) on a line.
struct TerminalView: NSViewRepresentable {
    let line: TerminalLine
    let fontSize: Double
    func makeCoordinator() -> Link { Link(line) }
    func makeNSView(context: Context) -> WKWebView {
        let c = WKWebViewConfiguration(); c.userContentController.add(context.coordinator, name: "line")
        let v = WKWebView(frame: .zero, configuration: c); v.underPageBackgroundColor = .black; v.setValue(false, forKey: "drawsBackground")
        context.coordinator.view = v; context.coordinator.font = fontSize
        let page = Bundle.main.url(forResource: "terminal", withExtension: "html")!
        var u = URLComponents(url: page, resolvingAgainstBaseURL: false)!; u.queryItems = [.init(name: "size", value: "\(Int(fontSize))")]
        v.loadFileURL(u.url!, allowingReadAccessTo: page.deletingLastPathComponent())
        return v
    }
    func updateNSView(_ v: WKWebView, context: Context) {
        if context.coordinator.font != fontSize { context.coordinator.font = fontSize; v.evaluateJavaScript("font(\(Int(fontSize)))") }
    }
    static func dismantleNSView(_ v: WKWebView, coordinator: Link) {
        coordinator.line.close(); v.configuration.userContentController.removeAllScriptMessageHandlers()
    }

    @MainActor
    final class Link: NSObject, WKScriptMessageHandler {
        let line: TerminalLine
        weak var view: WKWebView?
        var font = 13.0
        private var waiting = Data(), scheduled = false
        init(_ l: TerminalLine) { line = l }
        func userContentController(_ c: WKUserContentController, didReceive m: WKScriptMessage) {
            guard let a = m.body as? [Any], let k = a.first as? String else { return }
            switch k {
            case "ready": line.open { [weak self] in self?.show($0) }; view.map { _ = $0.window?.makeFirstResponder($0) }
            case "send": if let s = a.last as? String { line.send(Data(s.utf8)) }
            case "size": if a.count == 3, let c = a[1] as? Int, let r = a[2] as? Int { line.size(columns: c, rows: r) }
            default: break
            }
        }
        /// Text that arrives in many pieces goes to the page in few.
        private func show(_ d: Data) {
            waiting.append(d)
            guard !scheduled else { return }
            scheduled = true
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.008) { [weak self] in
                guard let self else { return }
                self.scheduled = false
                self.view?.evaluateJavaScript("out('\(self.waiting.base64EncodedString())')"); self.waiting = Data()
            }
        }
    }
}

/// A window with a terminal: a shell in Android, or the text console of a machine of the user's.
struct TerminalWindow: View {
    enum Target: Codable, Hashable { case android(UUID), machine(UUID) }
    let target: Target
    let machine: Machine
    let machines: Machines
    @AppStorage("terminal.size") private var size = 13.0
    @State private var line: TerminalLine?
    @Environment(\.dismiss) private var dismiss
    private var alive: Bool {
        switch target { case .android: return machine.vm != nil && machine.guest == .android; case .machine(let id): return machines.runner(id).vm != nil }
    }
    var body: some View {
        Group { if let line { TerminalView(line: line, fontSize: size) } else { Color.clear } }
            .frame(minWidth: 420, minHeight: 240).background(Color(red: 0.043, green: 0.059, blue: 0.086))
            .navigationTitle(title)
            .toolbar {
                Button { size = max(9, size - 1) } label: { Image(systemName: "textformat.size.smaller") }.help("Smaller text").accessibilityLabel("Smaller text")
                Button { size = min(28, size + 1) } label: { Image(systemName: "textformat.size.larger") }.help("Larger text").accessibilityLabel("Larger text")
            }
            .preferredColorScheme(.dark)
            .onAppear {
                guard line == nil else { return }
                guard alive else { dismiss(); return }     // a window macOS opened again from the last time
                switch target { case .android: line = ShellLine(machine); case .machine(let id): line = machines.runner(id).console }
            }
    }
    private var title: String {
        switch target { case .android: return "Terminal – Android"; case .machine(let id): return "Text Console – \(machines[id]?.name ?? "")" }
    }
}
