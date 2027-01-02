import AppKit
import Virtualization

/// A machine the user made: what it has, as kept in machine.json in the machine's folder.
struct OwnMachine: Codable, Identifiable, Equatable {
    struct Disk: Codable, Identifiable, Equatable { var id = UUID(); var name: String; var size: Int64; var file: String { id.uuidString + ".img" } }
    /// An installer image, which stays where the user keeps it.
    struct Disc: Codable, Equatable { var name: String; var mark: Data }
    var id = UUID()
    var name: String
    var created = Date()
    var cores: Int
    var memory: Int                 // MB
    var disks: [Disk] = []
    var disc: Disc?
    var network = true, sound = true, shared = true, clipboard = true, rosetta = true
    var retina = false
    var identity = VZGenericMachineIdentifier().dataRepresentation
    var mac = VZMACAddress.randomLocallyAdministered().string
}

/// A copy of a system's disks at one moment. APFS keeps the common parts only once.
struct Snapshot: Codable, Identifiable, Equatable { var id = UUID(); var name: String; var date = Date() }

/// The machines the user made, and the files of them and of the app's own systems.
@MainActor
final class Machines: ObservableObject {
    @Published private(set) var all: [OwnMachine] = []
    @Published var error: String?
    /// Work on large files, in words, while it lasts.
    @Published private(set) var busy: String?
    private(set) var base = URL(fileURLWithPath: "/")
    private var runners: [UUID: Runner] = [:]
    private let fm = FileManager.default

    private var root: URL { base.appendingPathComponent("Machines", isDirectory: true) }
    func folder(_ id: UUID) -> URL { root.appendingPathComponent(id.uuidString, isDirectory: true) }
    func file(_ d: OwnMachine.Disk, of m: OwnMachine) -> URL { folder(m.id).appendingPathComponent(d.file) }
    subscript(_ id: UUID) -> OwnMachine? { all.first { $0.id == id } }

    func load(from base: URL) {
        self.base = base
        let dirs = (try? fm.contentsOfDirectory(at: root, includingPropertiesForKeys: nil)) ?? []
        all = dirs.compactMap { try? JSONDecoder().decode(OwnMachine.self, from: Data(contentsOf: $0.appendingPathComponent("machine.json"))) }.sorted { $0.created < $1.created }
    }

    func runner(_ id: UUID) -> Runner {
        if let r = runners[id] { return r }
        let r = Runner(id: id, machines: self); runners[id] = r; return r
    }
    var running: [Runner] { runners.values.filter { $0.vm != nil } }
    func isOff(_ id: UUID) -> Bool { runners[id]?.vm == nil }

    private func attempt(_ work: () throws -> Void) { do { try work() } catch { self.error = error.localizedDescription } }
    private func write(_ m: OwnMachine) throws {
        try JSONEncoder().encode(m).write(to: folder(m.id).appendingPathComponent("machine.json"), options: .atomic)
    }
    /// Changes a machine's settings; they count from its next start.
    func change(_ id: UUID, _ edit: (inout OwnMachine) -> Void) {
        guard let i = all.firstIndex(where: { $0.id == id }) else { return }
        var m = all[i]; edit(&m)
        guard m != all[i] else { return }
        attempt { try write(m); all[i] = m }
    }

    static func disc(_ u: URL) throws -> OwnMachine.Disc {
        let open = u.startAccessingSecurityScopedResource(); defer { if open { u.stopAccessingSecurityScopedResource() } }
        return .init(name: u.lastPathComponent, mark: try u.bookmarkData(options: [.withSecurityScope, .securityScopeAllowOnlyReadAccess]))
    }

    /// Runs long file work aside, so that the windows go on answering.
    private func aside(_ what: String, _ work: @escaping @Sendable () throws -> Void, then: @escaping () throws -> Void) {
        guard busy == nil else { return }
        busy = what
        Task {
            do { try await Task.detached(priority: .userInitiated, operation: work).value; try then() } catch { self.error = error.localizedDescription }
            busy = nil
        }
    }

    nonisolated private static func makeDisk(_ u: URL, _ size: Int64) throws {
        guard FileManager.default.createFile(atPath: u.path, contents: nil) else { throw InstallError("The disk could not be made in this folder.") }
        let h = try FileHandle(forWritingTo: u); try h.truncate(atOffset: UInt64(size)); try h.close()
    }
    private func checkVolume() throws {
        let v = try base.resourceValues(forKeys: [.volumeSupportsSparseFilesKey])
        guard v.volumeSupportsSparseFiles == true else { throw InstallError("Machines need a disk formatted as APFS. Choose another folder.") }
    }

    /// Makes a machine. Its first disk is empty, or a copy of a disk image.
    func create(name: String, cores: Int, memory: Int, disk: Int64, disc: URL?, image: URL?, done: @escaping (UUID) -> Void) {
        attempt {
            try checkVolume()
            var m = OwnMachine(name: name, cores: cores, memory: memory)
            if let disc { m.disc = try Self.disc(disc) }
            let dir = folder(m.id); try fm.createDirectory(at: dir, withIntermediateDirectories: true)
            if let image {
                let d = OwnMachine.Disk(name: "Disk 1", size: 0); m.disks = [d]
                let made = m
                guard busy == nil else { try fm.removeItem(at: dir); return }
                copyIn(image, to: dir.appendingPathComponent(d.file), atLeast: disk, failed: { try? FileManager.default.removeItem(at: dir) }) { size in
                    var m = made; m.disks[0].size = size
                    try self.write(m); self.all.append(m); done(m.id)
                }
            } else {
                if disk > 0 { let d = OwnMachine.Disk(name: "Disk 1", size: disk); try Self.makeDisk(dir.appendingPathComponent(d.file), disk); m.disks = [d] }
                try write(m); all.append(m); done(m.id)
            }
        }
    }
    private func copyIn(_ from: URL, to: URL, atLeast: Int64, failed: @escaping @Sendable () -> Void = {}, then: @escaping (Int64) throws -> Void) {
        let box = Box()
        aside("Copying \(from.lastPathComponent)…") {
            let open = from.startAccessingSecurityScopedResource(); defer { if open { from.stopAccessingSecurityScopedResource() } }
            do {
                try FileManager.default.copyItem(at: from, to: to)
                try FileManager.default.setAttributes([.posixPermissions: 0o644], ofItemAtPath: to.path)
                let h = try FileHandle(forWritingTo: to); defer { try? h.close() }
                let n = Int64(try h.seekToEnd()), whole = (max(n, atLeast) + 511) / 512 * 512
                try h.truncate(atOffset: UInt64(whole)); box.size = whole
            } catch { try? FileManager.default.removeItem(at: to); failed(); throw error }
        } then: { try then(box.size) }
    }
    private final class Box: @unchecked Sendable { var size: Int64 = 0 }

    func addDisk(_ id: UUID, size: Int64) {
        guard let m = self[id] else { return }
        attempt {
            let d = OwnMachine.Disk(name: nextDiskName(m), size: size)
            try Self.makeDisk(file(d, of: m), size); change(id) { $0.disks.append(d) }
        }
    }
    func importDisk(_ id: UUID, from u: URL) {
        guard let m = self[id] else { return }
        attempt {
            let open = u.startAccessingSecurityScopedResource(); defer { if open { u.stopAccessingSecurityScopedResource() } }
            _ = try DiscImage.read(u)       // refuses formats that are not plain images
            var d = OwnMachine.Disk(name: u.deletingPathExtension().lastPathComponent, size: 0)
            copyIn(u, to: file(d, of: m), atLeast: 0) { d.size = $0; self.change(id) { $0.disks.append(d) } }
        }
    }
    private func nextDiskName(_ m: OwnMachine) -> String {
        var n = m.disks.count + 1; while m.disks.contains(where: { $0.name == "Disk \(n)" }) { n += 1 }
        return "Disk \(n)"
    }
    /// A disk only ever grows: cutting it would cut what is at its end.
    func enlarge(_ d: OwnMachine.Disk, of id: UUID, to size: Int64) {
        guard let m = self[id], isOff(id), size > d.size else { return }
        attempt {
            let h = try FileHandle(forWritingTo: file(d, of: m)); try h.truncate(atOffset: UInt64(size)); try h.close()
            change(id) { m in if let i = m.disks.firstIndex(where: { $0.id == d.id }) { m.disks[i].size = size } }
        }
    }
    func remove(_ d: OwnMachine.Disk, of id: UUID) {
        guard let m = self[id], isOff(id) else { return }
        attempt { try fm.removeItem(at: file(d, of: m)); change(id) { $0.disks.removeAll { $0.id == d.id } } }
    }
    func export(_ d: OwnMachine.Disk, of id: UUID, to u: URL) {
        guard let m = self[id], isOff(id) else { return }
        let from = file(d, of: m)
        aside("Copying \(d.name)…") { try? FileManager.default.removeItem(at: u); try FileManager.default.copyItem(at: from, to: u) } then: {}
    }

    func delete(_ id: UUID) {
        guard isOff(id) else { return }
        attempt { try fm.removeItem(at: folder(id)); all.removeAll { $0.id == id }; runners[id] = nil }
    }
    func duplicate(_ id: UUID) {
        guard var m = self[id], isOff(id) else { return }
        let from = folder(id)
        m.id = UUID(); m.name += " copy"; m.created = Date()
        // a machine of its own on the network, too
        m.identity = VZGenericMachineIdentifier().dataRepresentation; m.mac = VZMACAddress.randomLocallyAdministered().string
        let made = m, to = folder(m.id), files = m.disks.map(\.file) + [Runner.nvram]
        aside("Copying \(self[id]!.name)…") {
            let fm = FileManager.default
            try fm.createDirectory(at: to, withIntermediateDirectories: true)
            for f in files where fm.fileExists(atPath: from.appendingPathComponent(f).path) { try fm.copyItem(at: from.appendingPathComponent(f), to: to.appendingPathComponent(f)) }
        } then: { try self.write(made); self.all.append(made) }
    }

    // MARK: snapshots, of own machines and of the app's systems alike: a folder and the files in it that belong to them

    nonisolated private static func snapshotRoot(_ folder: URL) -> URL { folder.appendingPathComponent("Snapshots", isDirectory: true) }
    func snapshots(_ folder: URL) -> [Snapshot] {
        ((try? fm.contentsOfDirectory(at: Self.snapshotRoot(folder), includingPropertiesForKeys: nil)) ?? [])
            .compactMap { try? JSONDecoder().decode(Snapshot.self, from: Data(contentsOf: $0.appendingPathComponent("snapshot.json"))) }.sorted { $0.date < $1.date }
    }
    func take(_ name: String, of folder: URL, files: [String]) {
        let s = Snapshot(name: name), dir = Self.snapshotRoot(folder).appendingPathComponent(s.id.uuidString)
        aside("Taking the snapshot…") {
            let fm = FileManager.default
            do {
                try fm.createDirectory(at: dir, withIntermediateDirectories: true)
                for f in files where fm.fileExists(atPath: folder.appendingPathComponent(f).path) { try fm.copyItem(at: folder.appendingPathComponent(f), to: dir.appendingPathComponent(f)) }
                try JSONEncoder().encode(s).write(to: dir.appendingPathComponent("snapshot.json"))   // last: without it there is no snapshot
            } catch { try? fm.removeItem(at: dir); throw error }
        } then: {}
    }
    /// Puts the files back as they were. All copies are made before the first file is replaced.
    func restore(_ s: Snapshot, in folder: URL, files: [String], own id: UUID? = nil) {
        if let id, !isOff(id) { return }
        let dir = Self.snapshotRoot(folder).appendingPathComponent(s.id.uuidString), before = id.flatMap { self[$0] }
        aside("Going back to “\(s.name)”…") {
            let fm = FileManager.default
            let kept = try fm.contentsOfDirectory(atPath: dir.path).filter { $0 != "snapshot.json" }
            for f in kept { let t = folder.appendingPathComponent(f + ".new"); try? fm.removeItem(at: t); try fm.copyItem(at: dir.appendingPathComponent(f), to: t) }
            for f in kept { _ = try fm.replaceItemAt(folder.appendingPathComponent(f), withItemAt: folder.appendingPathComponent(f + ".new")) }
            for f in files where !kept.contains(f) { try? fm.removeItem(at: folder.appendingPathComponent(f)) }   // did not exist then
        } then: {
            guard let id, let i = self.all.firstIndex(where: { $0.id == id }) else { return }
            var m = try JSONDecoder().decode(OwnMachine.self, from: Data(contentsOf: folder.appendingPathComponent("machine.json")))
            if let b = before { m.name = b.name; m.disc = b.disc }
            try self.write(m); self.all[i] = m
        }
    }
    func delete(_ s: Snapshot, in folder: URL) {
        attempt { try fm.removeItem(at: Self.snapshotRoot(folder).appendingPathComponent(s.id.uuidString)); objectWillChange.send() }
    }
    func snapshotFiles(_ m: OwnMachine) -> [String] { ["machine.json", Runner.nvram] + m.disks.map(\.file) }

    /// The room a folder or a file really takes.
    nonisolated static func used(_ u: URL) -> Int64 {
        let keys: Set<URLResourceKey> = [.totalFileAllocatedSizeKey, .isRegularFileKey]
        func size(_ u: URL) -> Int64 { let v = try? URL(fileURLWithPath: u.path).resourceValues(forKeys: keys); return v?.isRegularFile == true ? Int64(v?.totalFileAllocatedSize ?? 0) : 0 }
        var sum = size(u)
        if let e = FileManager.default.enumerator(at: u, includingPropertiesForKeys: Array(keys)) { for case let f as URL in e { sum += size(f) } }
        return sum
    }
}

/// One machine of the user's, running in a window of its own.
@MainActor
final class Runner: NSObject, ObservableObject, VZVirtualMachineDelegate {
    enum State: Equatable { case off, starting, running, paused, stopped, failed(String) }
    nonisolated static let nvram = "nvram.bin"
    let id: UUID
    private unowned let machines: Machines
    @Published private(set) var vm: VZVirtualMachine?
    @Published private(set) var state = State.off { didSet { machines.objectWillChange.send() } }
    /// What happened to the last request, for a line in the window.
    @Published var note = ""
    let console = TextLine()
    private var openDisc: URL?, discDevice: NSObject?

    init(id: UUID, machines: Machines) { self.id = id; self.machines = machines }

    private func resolve(_ d: OwnMachine.Disc) throws -> URL {
        var stale = false
        guard let u = try? URL(resolvingBookmarkData: d.mark, options: .withSecurityScope, relativeTo: nil, bookmarkDataIsStale: &stale), FileManager.default.fileExists(atPath: u.path) else {
            throw InstallError("The image \(d.name) is not where it was. Choose it again, or eject it.")
        }
        closeDisc()
        if u.startAccessingSecurityScopedResource() { openDisc = u }
        return u
    }
    private func closeDisc() { openDisc?.stopAccessingSecurityScopedResource(); openDisc = nil }

    /// `fromDisc`: the firmware starts what it remembers from the last installation, so a start from the disc gets an empty
    /// memory, used once, and the disc as the first drive: the firmware tries USB only after all others.
    private func configuration(_ m: OwnMachine, shared: URL, fromDisc: Bool) throws -> VZVirtualMachineConfiguration {
        let c = VZVirtualMachineConfiguration(), dir = machines.folder(id)
        let p = VZGenericPlatformConfiguration()
        if let i = VZGenericMachineIdentifier(dataRepresentation: m.identity) { p.machineIdentifier = i }
        c.platform = p
        c.cpuCount = min(m.cores, Machine.cores)
        c.memorySize = min(UInt64(m.memory) << 20, VZVirtualMachineConfiguration.maximumAllowedMemorySize)

        let boot = VZEFIBootLoader(), store = dir.appendingPathComponent(fromDisc ? "nvram-disc.bin" : Self.nvram)
        boot.variableStore = !fromDisc && FileManager.default.fileExists(atPath: store.path) ? VZEFIVariableStore(url: store)
            : try VZEFIVariableStore(creatingVariableStoreAt: store, options: .allowOverwrite)
        c.bootLoader = boot

        let disks: [VZStorageDeviceConfiguration] = try m.disks.map {
            VZVirtioBlockDeviceConfiguration(attachment: try VZDiskImageStorageDeviceAttachment(url: dir.appendingPathComponent($0.file), readOnly: false, cachingMode: .cached, synchronizationMode: .fsync))
        }
        let image = try m.disc.map { try VZDiskImageStorageDeviceAttachment(url: try resolve($0), readOnly: true) }
        let disc = image.map { VZUSBMassStorageDeviceConfiguration(attachment: $0) }
        c.storageDevices = fromDisc && image != nil ? [VZVirtioBlockDeviceConfiguration(attachment: image!)] + disks : disks
        if #available(macOS 15, *) {   // at a USB port of its own, where it can be changed while the machine runs
            let usb = VZXHCIControllerConfiguration(); if let disc, !fromDisc { usb.usbDevices = [disc] }
            c.usbControllers = [usb]
        } else if let disc, !fromDisc { c.storageDevices = disks + [disc] }

        if m.network {
            let net = VZVirtioNetworkDeviceConfiguration(); net.attachment = VZNATNetworkDeviceAttachment()
            if let a = VZMACAddress(string: m.mac) { net.macAddress = a }
            c.networkDevices = [net]
        }
        let screen = VZVirtioGraphicsDeviceConfiguration()
        screen.scanouts = [VZVirtioGraphicsScanoutConfiguration(widthInPixels: 1280, heightInPixels: 800)]
        c.graphicsDevices = [screen]
        c.keyboards = [VZUSBKeyboardConfiguration()]
        c.pointingDevices = [VZUSBScreenCoordinatePointingDeviceConfiguration()]
        c.entropyDevices = [VZVirtioEntropyDeviceConfiguration()]
        c.memoryBalloonDevices = [VZVirtioTraditionalMemoryBalloonDeviceConfiguration()]
        if m.sound {
            let s = VZVirtioSoundDeviceConfiguration(), out = VZVirtioSoundDeviceOutputStreamConfiguration()
            out.sink = VZHostAudioOutputStreamSink(); s.streams = [out]; c.audioDevices = [s]
        }
        if m.shared {
            let s = VZVirtioFileSystemDeviceConfiguration(tag: "shared")
            s.share = VZSingleDirectoryShare(directory: VZSharedDirectory(url: shared, readOnly: false)); c.directorySharingDevices.append(s)
        }
        if m.rosetta, VZLinuxRosettaDirectoryShare.availability == .installed {
            let s = VZVirtioFileSystemDeviceConfiguration(tag: "rosetta"); s.share = try VZLinuxRosettaDirectoryShare(); c.directorySharingDevices.append(s)
        }
        if m.clipboard {   // needs spice-vdagent in the system, which most desktop systems bring
            let agent = VZSpiceAgentPortAttachment(); agent.sharesClipboard = true
            let port = VZVirtioConsolePortConfiguration(); port.name = VZSpiceAgentPortAttachment.spiceAgentPortName; port.attachment = agent
            let d = VZVirtioConsoleDeviceConfiguration(); d.ports[0] = port; c.consoleDevices = [d]
        }
        let text = VZVirtioConsoleDeviceSerialPortConfiguration(); text.attachment = console.attachment(); c.serialPorts = [text]
        try c.validate()
        return c
    }

    func start(shared: URL, fromDisc: Bool = false) {
        guard vm == nil, state != .starting, let m = machines[id] else { return }
        note = ""
        do {
            let v = VZVirtualMachine(configuration: try configuration(m, shared: shared, fromDisc: fromDisc))
            v.delegate = self; vm = v; state = .starting
            v.start { [weak self] r in
                guard let self else { return }
                if case .failure(let e) = r { self.ended(.failed(e.localizedDescription)); return }
                if #available(macOS 15, *) { self.discDevice = self.vm?.usbControllers.first?.usbDevices.first as? NSObject }
                self.state = .running
            }
        } catch {
            closeDisc()
            state = .failed("\(error)".contains("storage device attachment") ? "A disk of this machine cannot be opened. It may be in use by another Bootbox." : error.localizedDescription)
        }
    }
    private func ended(_ s: State) { vm = nil; discDevice = nil; closeDisc(); state = s }

    /// Presses the machine's power button; the system decides what it does with it.
    func requestStop() {
        guard let vm else { return }
        if state == .paused { resume() }
        do { try vm.requestStop(); note = "Asked the system to shut down." } catch { note = error.localizedDescription; return }
        Task {
            try? await Task.sleep(for: .seconds(12))
            if self.vm === vm, state == .running { note = "The system does not answer the power button. Shut it down from inside, or power it off." }
        }
    }
    func powerOff() { vm?.stop { [weak self] e in if let e { self?.note = e.localizedDescription } else { self?.ended(.stopped) } } }
    func pause() { vm?.pause { [weak self] r in if case .success = r { self?.state = .paused } } }
    func resume() { vm?.resume { [weak self] r in if case .success = r { self?.state = .running } } }

    /// Puts a disc in while the machine runs, or takes it out (nil); a machine that is off finds it at its next start.
    func setDisc(_ u: URL?) {
        do {
            let d = try u.map(Machines.disc)
            if let vm {
                guard #available(macOS 15, *), let usb = vm.usbControllers.first else { machines.change(id) { $0.disc = d }; note = "Counts from the next start."; return }
                let insert = { [weak self] in
                    guard let self, let d else { return }
                    do {
                        let dev = VZUSBMassStorageDevice(configuration: VZUSBMassStorageDeviceConfiguration(attachment: try VZDiskImageStorageDeviceAttachment(url: try self.resolve(d), readOnly: true)))
                        usb.attach(device: dev) { e in if let e { self.note = e.localizedDescription } else { self.discDevice = dev; self.note = "\(d.name) is in the machine, as a USB drive." } }
                    } catch { self.note = error.localizedDescription }
                }
                if d == nil, discDevice == nil { note = "The disc it was started from stays until the machine is off." }
                else if let old = discDevice as? VZUSBMassStorageDevice { usb.detach(device: old) { [weak self] _ in self?.discDevice = nil; self?.closeDisc(); if d == nil { self?.note = "The disc is out." }; insert() } }
                else { insert() }
            }
            machines.change(id) { $0.disc = d }
        } catch { machines.error = error.localizedDescription }
    }

    nonisolated func guestDidStop(_ v: VZVirtualMachine) { Task { @MainActor in self.ended(.stopped) } }
    nonisolated func virtualMachine(_ v: VZVirtualMachine, didStopWithError e: Error) { Task { @MainActor in self.ended(.failed(e.localizedDescription)) } }
}
