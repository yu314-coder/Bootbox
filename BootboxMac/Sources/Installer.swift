import CryptoKit
import Foundation
import zlib

/// What the app downloads for each system (Resources/systems.json).
struct Catalog: Decodable {
    struct File: Decodable {
        let name, asset, sha256: String
        let size: Int64                 // of the download
        let gzip: Bool
        let since: Int?                 // the version that brought this file, when it is not the system's first
        let base: URL?                  // where it is, when not with the others
    }
    struct System: Decodable {
        let version: Int
        let onDisk: Int64               // room the unpacked files take
        let files: [File]
        let disk: String                // the file of the disk the system writes to,
        let capacity: Int64             // and the size it is given; it takes only as much room as is used
        var download: Int64 { files.reduce(0) { $0 + $1.size } }
        /// What a system of an earlier version needs: the files that changed since. The disk with everything kept in it stays.
        func update(from v: Int) -> System { System(version: version, onDisk: onDisk, files: files.filter { $0.name != disk && ($0.since ?? 2) > v }, disk: disk, capacity: capacity) }
    }
    let base: URL
    let source: URL                     // the page with sources and licences
    let systems: [String: System]

    static let shared: Catalog = {
        let u = Bundle.main.url(forResource: "systems", withExtension: "json")!
        return try! JSONDecoder().decode(Catalog.self, from: Data(contentsOf: u))
    }()
    subscript(_ g: Guest) -> System? { systems[g.rawValue] }
}

struct InstallError: LocalizedError {
    let errorDescription: String?
    init(_ s: String) { errorDescription = s }
}

/// Downloads systems, checks them and unpacks them; a stopped download goes on where it was.
@MainActor
final class Installer: ObservableObject {
    struct Progress: Equatable { var text = "", fraction = 0.0 }
    @Published private(set) var running: [Guest: Progress] = [:]
    @Published private(set) var errors: [Guest: String] = [:]
    private var tasks: [Guest: Task<Void, Never>] = [:]
    var busy: Bool { !running.isEmpty }

    /// Where the parts are collected before the system is complete.
    nonisolated static func partial(_ g: Guest, in base: URL) -> URL { base.appendingPathComponent(g.rawValue + ".download", isDirectory: true) }

    func hasPartial(_ g: Guest, in base: URL) -> Bool { FileManager.default.fileExists(atPath: Self.partial(g, in: base).path) }

    /// A newer version than the installed one is in the catalog.
    func hasUpdate(_ g: Guest, in base: URL) -> Bool { Self.outdated(g, in: base) }
    static func outdated(_ g: Guest, in base: URL) -> Bool {
        guard let s = Catalog.shared[g], let v = installedVersion(g, in: base) else { return false }
        return v < s.version
    }
    static func installedVersion(_ g: Guest, in base: URL) -> Int? {
        (try? String(contentsOf: base.appendingPathComponent(g.rawValue).appendingPathComponent("version"), encoding: .utf8)).map { Int($0.trimmingCharacters(in: .whitespacesAndNewlines)) ?? 0 }
    }
    /// Systems before version 2 cannot draw on the GPU and know nothing of Retina screens.
    static func beforeGpu(_ g: Guest, in base: URL) -> Bool { (installedVersion(g, in: base) ?? 2) < 2 }

    func install(_ g: Guest, in base: URL, update: Bool = false, done: @escaping () -> Void) {
        guard running[g] == nil, let all = Catalog.shared[g] else { return }
        let system = update ? all.update(from: Self.installedVersion(g, in: base) ?? 0) : all
        errors[g] = nil
        running[g] = Progress(text: "Starting…")
        tasks[g] = Task {
            let awake = ProcessInfo.processInfo.beginActivity(options: [.userInitiated, .idleSystemSleepDisabled], reason: "Installing a system")
            do {
                try await Self.work(g, system, base, update) { p in Task { @MainActor in if self.running[g] != nil { self.running[g] = p } } }
            } catch {
                if !(error is CancellationError), (error as? URLError)?.code != .cancelled { errors[g] = error.localizedDescription }
            }
            ProcessInfo.processInfo.endActivity(awake)
            running[g] = nil; tasks[g] = nil
            done()
        }
    }

    func stop(_ g: Guest) { tasks[g]?.cancel() }

    /// Removes what a stopped download left.
    func discard(_ g: Guest, in base: URL) {
        guard running[g] == nil else { return }
        try? FileManager.default.removeItem(at: Self.partial(g, in: base)); errors[g] = nil; objectWillChange.send()
    }

    nonisolated private static func work(_ g: Guest, _ s: Catalog.System, _ base: URL, _ update: Bool, _ report: @escaping @Sendable (Progress) -> Void) async throws {
        let fm = FileManager.default, dir = partial(g, in: base)
        try fm.createDirectory(at: dir, withIntermediateDirectories: true)

        // Room for the rest of the download and for the unpacked files.
        let v = try base.resourceValues(forKeys: [.volumeSupportsSparseFilesKey, .volumeAvailableCapacityForImportantUsageKey, .volumeAvailableCapacityKey])
        let have = max(v.volumeAvailableCapacityForImportantUsage ?? 0, Int64(v.volumeAvailableCapacity ?? 0))
        let here = s.files.reduce(Int64(0)) { $0 + size(dir.appendingPathComponent($1.asset)) }
        guard v.volumeSupportsSparseFiles == true else { throw InstallError("The systems need a disk formatted as APFS. Choose another folder.") }
        let need = max(0, s.download - here) + (update ? 2 * s.download : s.onDisk + 2_000_000_000)
        guard have >= need else {
            throw InstallError("Not enough free space: \(bytes(need)) are needed and \(bytes(have)) are free. Free some space, or choose another folder for the systems.")
        }

        var before: Int64 = 0
        for f in s.files {
            let part = dir.appendingPathComponent(f.asset), start = before
            try await download(f, to: part) { n in
                report(Progress(text: "Downloading, \(bytes(start + n)) of \(bytes(s.download))", fraction: 0.85 * Double(start + n) / Double(s.download)))
            }
            before += f.size
        }
        before = 0
        for f in s.files {
            let start = before
            try unpack(f, from: dir.appendingPathComponent(f.asset), to: dir.appendingPathComponent(f.name + ".new"), room: f.name == s.disk ? s.capacity : 0) { n in
                report(Progress(text: "Checking and unpacking", fraction: 0.85 + 0.15 * Double(start + n) / Double(s.download)))
            }
            before += f.size
        }
        if update {
            let folder = base.appendingPathComponent(g.rawValue, isDirectory: true)
            for f in s.files { _ = try fm.replaceItemAt(folder.appendingPathComponent(f.name), withItemAt: dir.appendingPathComponent(f.name + ".new")) }
            // What was changed in the old version's system files does not fit the new ones.
            if g == .android, s.files.contains(where: { $0.name == "rootfs.img" }) { try? fm.removeItem(at: folder.appendingPathComponent(Machine.changes)) }
            try Data("\(s.version)\n".utf8).write(to: folder.appendingPathComponent("version"))
            try? fm.removeItem(at: dir)
            return
        }
        let disk = dir.appendingPathComponent(s.disk + ".new")
        if !fm.fileExists(atPath: disk.path) { fm.createFile(atPath: disk.path, contents: nil) }
        let h = try FileHandle(forWritingTo: disk); try h.truncate(atOffset: UInt64(s.capacity)); try h.close()

        // Everything is there and correct: only now does the system appear.
        for f in s.files { try? fm.removeItem(at: dir.appendingPathComponent(f.asset)) }
        for n in Set(s.files.map(\.name) + [s.disk]) { try fm.moveItem(at: dir.appendingPathComponent(n + ".new"), to: dir.appendingPathComponent(n)) }
        try Data("\(s.version)\n".utf8).write(to: dir.appendingPathComponent("version"))
        let folder = base.appendingPathComponent(g.rawValue, isDirectory: true)
        if fm.fileExists(atPath: folder.path) { try fm.removeItem(at: folder) }
        try fm.moveItem(at: dir, to: folder)
    }

    nonisolated private static func size(_ u: URL) -> Int64 {
        ((try? FileManager.default.attributesOfItem(atPath: u.path)[.size]) as? NSNumber)?.int64Value ?? 0
    }
    nonisolated static func bytes(_ n: Int64) -> String { ByteCountFormatter.string(fromByteCount: n, countStyle: .file) }

    /// Fetches what is missing of a file; a broken connection is tried again from there.
    nonisolated private static func download(_ f: Catalog.File, to part: URL, _ report: @escaping @Sendable (Int64) -> Void) async throws {
        var source = f.base ?? Catalog.shared.base
        #if DEBUG
        if let s = ProcessInfo.processInfo.environment["BOOTBOX_SOURCE"] { source = URL(string: s)! }
        #endif
        var failures = 0
        while true {
            let have = size(part)
            if have == f.size { return }
            if have > f.size { try FileManager.default.removeItem(at: part); continue }
            do {
                try await Fetch().run(source.appendingPathComponent(f.asset), to: part, from: have, limit: f.size, report)
            } catch let e as URLError where e.code != .cancelled {
                if size(part) > have { failures = 0 }
                failures += 1
                if failures > 5 { throw e }
                try await Task.sleep(for: .seconds(Double(failures) * 2))
            }
            try Task.checkCancellation()
        }
    }

    /// Checks a download against its SHA-256 while unpacking it. Empty stretches are left out of the file.
    nonisolated private static func unpack(_ f: Catalog.File, from: URL, to: URL, room: Int64, _ report: (Int64) -> Void) throws {
        try? FileManager.default.removeItem(at: to)
        FileManager.default.createFile(atPath: to.path, contents: nil)
        let input = try FileHandle(forReadingFrom: from), output = try FileHandle(forWritingTo: to)
        defer { try? input.close(); try? output.close() }
        let fd = output.fileDescriptor, block = 1 << 16
        // The full size first: APFS leaves holes out only inside a file, not where it grows.
        if room > 0, ftruncate(fd, room) != 0 { throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO) }
        var hash = SHA256(), done: Int64 = 0, position: off_t = 0
        let zero = [UInt8](repeating: 0, count: block)

        func put(_ p: UnsafePointer<UInt8>, _ n: Int) throws {
            if memcmp(p, zero, n) != 0 {
                var o = 0
                while o < n {
                    let w = pwrite(fd, p + o, n - o, position + off_t(o))
                    if w <= 0 { throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO) }
                    o += w
                }
            }
            position += off_t(n)
        }

        // At fixed addresses: zlib keeps them between calls.
        let z = UnsafeMutablePointer<z_stream>.allocate(capacity: 1); z.initialize(to: z_stream())
        let out = UnsafeMutablePointer<UInt8>.allocate(capacity: block)
        var ended = !f.gzip
        defer { if f.gzip { inflateEnd(z) }; z.deallocate(); out.deallocate() }
        if f.gzip, inflateInit2_(z, 15 + 16, ZLIB_VERSION, Int32(MemoryLayout<z_stream>.size)) != Z_OK { throw InstallError("The system could not be unpacked.") }
        while let d = try autoreleasepool(invoking: { try input.read(upToCount: 1 << 20) }), !d.isEmpty {
            try Task.checkCancellation()
            hash.update(data: d)
            try d.withUnsafeBytes { raw in
                let p = raw.bindMemory(to: UInt8.self).baseAddress!
                if !f.gzip {
                    var o = 0
                    while o < d.count { let n = min(block, d.count - o); try put(p + o, n); o += n }
                    return
                }
                z.pointee.next_in = UnsafeMutablePointer(mutating: p); z.pointee.avail_in = UInt32(d.count)
                while !ended {
                    // Fill a whole block before writing, so that empty ones are seen as such.
                    if z.pointee.avail_out == 0 { z.pointee.next_out = out; z.pointee.avail_out = UInt32(block) }
                    let r = inflate(z, Z_NO_FLUSH)
                    guard r == Z_OK || r == Z_STREAM_END || r == Z_BUF_ERROR else { try? FileManager.default.removeItem(at: from); throw InstallError("The download is damaged and was removed. Install the system again.") }
                    ended = r == Z_STREAM_END
                    if z.pointee.avail_out == 0 || ended { try put(out, block - Int(z.pointee.avail_out)); z.pointee.avail_out = 0 }
                    else if z.pointee.avail_in == 0 { break }
                }
            }
            done += Int64(d.count); report(done)
        }
        guard hash.finalize().map({ String(format: "%02x", $0) }).joined() == f.sha256, ended else {
            try? FileManager.default.removeItem(at: from); try? FileManager.default.removeItem(at: to)
            throw InstallError("The download is damaged and was removed. Install the system again.")
        }
        guard ftruncate(fd, max(position, room)) == 0, fsync(fd) == 0 else { throw POSIXError(POSIXErrorCode(rawValue: errno) ?? .EIO) }
    }
}

/// One request that appends to a file.
private final class Fetch: NSObject, URLSessionDataDelegate, @unchecked Sendable {
    private var file: FileHandle?, have: Int64 = 0, limit: Int64 = 0, last = Date.distantPast
    private var part = URL(fileURLWithPath: "/"), report: @Sendable (Int64) -> Void = { _ in }
    private var done: CheckedContinuation<Void, Error>?, failure: Error?

    func run(_ url: URL, to part: URL, from: Int64, limit: Int64, _ report: @escaping @Sendable (Int64) -> Void) async throws {
        self.part = part; have = from; self.limit = limit; self.report = report
        var r = URLRequest(url: url, cachePolicy: .reloadIgnoringLocalAndRemoteCacheData, timeoutInterval: 30)
        if from > 0 { r.setValue("bytes=\(from)-", forHTTPHeaderField: "Range") }
        let session = URLSession(configuration: .ephemeral, delegate: self, delegateQueue: nil), task = session.dataTask(with: r)
        defer { session.finishTasksAndInvalidate() }
        try await withTaskCancellationHandler {
            try await withCheckedThrowingContinuation { c in done = c; task.resume() }
        } onCancel: { task.cancel() }
    }

    func urlSession(_ s: URLSession, dataTask: URLSessionDataTask, didReceive r: URLResponse) async -> URLSession.ResponseDisposition {
        let code = (r as? HTTPURLResponse)?.statusCode ?? 0
        guard code == 200 || code == 206 else { failure = InstallError("The server answered \(code). Try again later."); return .cancel }
        do {
            if code == 200 || !FileManager.default.fileExists(atPath: part.path) { have = 0; FileManager.default.createFile(atPath: part.path, contents: nil) }
            file = try FileHandle(forWritingTo: part); try file?.seek(toOffset: UInt64(have))
        } catch { failure = error; return .cancel }
        return .allow
    }
    func urlSession(_ s: URLSession, dataTask: URLSessionDataTask, didReceive d: Data) {
        do { try file?.write(contentsOf: d) } catch { failure = error; dataTask.cancel(); return }
        have += Int64(d.count)
        if have > limit { failure = InstallError("The download has the wrong size."); dataTask.cancel(); return }
        if Date().timeIntervalSince(last) > 0.2 { last = Date(); report(have) }
    }
    func urlSession(_ s: URLSession, task: URLSessionTask, didCompleteWithError e: Error?) {
        try? file?.close()
        if let e = failure ?? e { done?.resume(throwing: e) } else { report(have); done?.resume() }
        done = nil
    }
}
