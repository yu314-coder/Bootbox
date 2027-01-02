import AppKit
import Virtualization

/// A system the app can start. Its files are in a folder of the same name.
enum Guest: String, CaseIterable, Identifiable {
    case linuxARM = "linux-arm64", linuxX86 = "linux-x86_64", android = "android-arm64"
    var id: String { rawValue }

    var title: String {
        switch self {
        case .linuxARM: return "Linux (ARM64 Desktop)"
        case .linuxX86: return "Linux (x86-64 Desktop)"
        case .android: return "Android (ARM64)"
        }
    }
    var icon: String { self == .android ? "🤖" : "🖥️" }
    var detail: String {
        switch self {
        case .linuxARM: return "runs on this Mac's own processor"
        case .linuxX86: return "x86-64 programs, translated by Apple's Rosetta"
        case .android: return "Android 12, rooted, installs any ARM64 app; no Google Play"
        }
    }
    /// Disk images in the order the guest sees them; the first may be read-only.
    var disks: [(file: String, readOnly: Bool)] {
        self == .android ? [("rootfs.img", true), ("userdata.img", false), (Machine.changes, false)] : [("disk.img", false)]
    }
    func commandLine(display: CGSize, scale: Int, density: Int) -> String {
        switch self {
        case .linuxARM, .linuxX86:
            return "root=/dev/vda rootfstype=ext4 modules=ext4,virtio_blk,virtio_pci rw console=tty0 console=hvc0 quiet bootbox.scale=\(scale) bootbox.tz=\(TimeZone.current.identifier)"
        case .android:
            return "console=hvc0 loglevel=4 audit=0 random.trust_cpu=on rdinit=/init "
                + "bootbox.width=\(Int(display.width)) bootbox.height=\(Int(display.height)) bootbox.dpi=\(density) bootbox.tz=\(TimeZone.current.identifier)"
        }
    }
}

/// The device Android shows itself as. With the GPU it has the pixels of a real one; drawn on the processor cores it has fewer.
enum AndroidDevice: String, CaseIterable, Identifiable {
    case tablet, phone
    var id: String { rawValue }
    var title: String { self == .tablet ? "Tablet" : "Phone" }
    func pixels(gpu: Bool) -> CGSize {
        switch (self, gpu) {
        case (.tablet, true): return CGSize(width: 2560, height: 1600)
        case (.tablet, false): return CGSize(width: 1600, height: 1000)
        case (.phone, true): return CGSize(width: 1080, height: 2400)
        case (.phone, false): return CGSize(width: 720, height: 1600)
        }
    }
    func density(gpu: Bool) -> Int {
        switch (self, gpu) { case (.tablet, true): return 320; case (.tablet, false): return 200; case (.phone, true): return 420; case (.phone, false): return 280 }
    }
}

/// The running system: its files on disk and the virtual machine.
@MainActor
final class Machine: NSObject, ObservableObject, VZVirtualMachineDelegate {
    enum State: Equatable { case missing, ready, starting, running, stopped, failed(String) }

    @Published private(set) var state: State = .missing {
        didSet {
            #if DEBUG
            if state != oldValue { FileHandle.standardError.write(Data("STATE \(Date()) \(state)\n".utf8)) }
            #endif
        }
    }
    @Published private(set) var vm: VZVirtualMachine?
    let control = AndroidControl()
    let gpu = GpuLine()
    private(set) var started = Date()
    /// Android's screen as it was started, in pixels, and what it is now that it may have been turned.
    @Published private(set) var androidSize = CGSize(width: 2560, height: 1600)
    var androidShape: CGSize { control.rotation % 2 == 0 ? androidSize : CGSize(width: androidSize.height, height: androidSize.width) }
    /// The GPU route knows OpenGL 2.1 and OpenGL ES 2.0; what needs more can be drawn on the processor cores instead.
    @Published var prefersCores = UserDefaults.standard.bool(forKey: "graphics.cores") {
        didSet { UserDefaults.standard.set(prefersCores, forKey: "graphics.cores") }
    }
    @Published var device = AndroidDevice(rawValue: UserDefaults.standard.string(forKey: "android.device") ?? "") ?? .tablet {
        didSet { UserDefaults.standard.set(device.rawValue, forKey: "android.device") }
    }

    @Published var guest: Guest = .linuxARM { didSet { refresh() } }
    /// The folder that holds the systems and the shared folder.
    @Published private(set) var base: URL
    private static let standard = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
        .appendingPathComponent("Bootbox", isDirectory: true)
    private var opened: URL?   // a folder of the user's choice, open for as long as it is in use
    var usesOwnFolder: Bool { base != Self.standard }
    var folder: URL { base.appendingPathComponent(guest.rawValue, isDirectory: true) }
    var kernel: URL { folder.appendingPathComponent("Image") }
    var initrd: URL { folder.appendingPathComponent("initrd") }
    var shared: URL { base.appendingPathComponent("Shared") }

    /// Android's system is never written to; what root changes in it is kept in this file, made when it is missing.
    nonisolated static let changes = "changes.img"

    static var cores: Int { max(1, min(ProcessInfo.processInfo.activeProcessorCount, VZVirtualMachineConfiguration.maximumAllowedCPUCount)) }
    /// Half of the Mac's memory, between 4 and 8 GB.
    static var memory: UInt64 { min(max(ProcessInfo.processInfo.physicalMemory / 2, 4 << 30), 8 << 30) }

    /// What a system gets of the Mac: the user's choice, or else what suits most.
    func cores(_ g: Guest) -> Int { let n = UserDefaults.standard.integer(forKey: "cores.\(g.rawValue)"); return n > 0 ? min(n, Self.cores) : Self.cores }
    func memory(_ g: Guest) -> Int { let n = UserDefaults.standard.integer(forKey: "memory.\(g.rawValue)"); return n > 0 ? n : Int(Self.memory >> 20) }
    func set(cores n: Int, _ g: Guest) { objectWillChange.send(); UserDefaults.standard.set(n, forKey: "cores.\(g.rawValue)") }
    func set(memory n: Int, _ g: Guest) { objectWillChange.send(); UserDefaults.standard.set(n, forKey: "memory.\(g.rawValue)") }
    /// The files of a system that change while it is used: what a snapshot keeps.
    func snapshotFiles(_ g: Guest) -> [String] { g.disks.filter { !$0.readOnly }.map(\.file) }
    func folder(_ g: Guest) -> URL { base.appendingPathComponent(g.rawValue, isDirectory: true) }

    override init() {
        var base = Self.standard
        if let mark = UserDefaults.standard.data(forKey: "folder") {
            var stale = false
            if let u = try? URL(resolvingBookmarkData: mark, options: .withSecurityScope, relativeTo: nil, bookmarkDataIsStale: &stale), u.startAccessingSecurityScopedResource() {
                base = u; opened = u
                if stale, let m = try? u.bookmarkData(options: .withSecurityScope) { UserDefaults.standard.set(m, forKey: "folder") }
            }
        }
        #if DEBUG
        if let p = ProcessInfo.processInfo.environment["BOOTBOX_DIR"], !p.isEmpty { base = URL(fileURLWithPath: p, isDirectory: true) }
        #endif
        self.base = base
        super.init()
        try? FileManager.default.createDirectory(at: shared, withIntermediateDirectories: true)
        refresh()
    }

    /// Keeps the systems in another folder, for example on an external disk; nil goes back to the app's own.
    /// Systems that are already installed stay where they are and are found again with their folder.
    func use(folder u: URL?) {
        guard vm == nil else { return }
        do {
            if let u {
                let scoped = u.startAccessingSecurityScopedResource()
                do { UserDefaults.standard.set(try u.bookmarkData(options: .withSecurityScope), forKey: "folder") }
                catch { if scoped { u.stopAccessingSecurityScopedResource() }; throw error }
                opened?.stopAccessingSecurityScopedResource(); opened = scoped ? u : nil; base = u
            } else {
                UserDefaults.standard.removeObject(forKey: "folder")
                opened?.stopAccessingSecurityScopedResource(); opened = nil; base = Self.standard
            }
            try FileManager.default.createDirectory(at: shared, withIntermediateDirectories: true)
            refresh()
        } catch { state = .failed(error.localizedDescription) }
    }

    /// Removes a system and everything kept in it. The shared folder stays.
    func delete(_ g: Guest) {
        guard vm == nil else { return }
        do { try FileManager.default.removeItem(at: base.appendingPathComponent(g.rawValue)); refresh() } catch { state = .failed(error.localizedDescription) }
    }

    /// Puts Android's system files back as they were installed; apps and data stay.
    func undoSystemChanges() {
        guard vm == nil else { return }
        try? FileManager.default.removeItem(at: base.appendingPathComponent(Guest.android.rawValue).appendingPathComponent(Self.changes))
    }
    var hasSystemChanges: Bool {
        FileManager.default.fileExists(atPath: base.appendingPathComponent(Guest.android.rawValue).appendingPathComponent(Self.changes).path)
    }

    /// The space a system takes on the disk, without its snapshots.
    func space(_ g: Guest) -> Int64 {
        ((try? FileManager.default.contentsOfDirectory(at: folder(g), includingPropertiesForKeys: nil)) ?? []).filter { $0.lastPathComponent != "Snapshots" }.reduce(0) { $0 + Machines.used($1) }
    }

    func refresh() {
        guard vm == nil else { return }
        state = installed(guest) ? .ready : .missing
    }

    func installed(_ g: Guest) -> Bool {
        (["Image", "initrd"] + g.disks.map(\.file).filter { $0 != Self.changes }).allSatisfy {
            FileManager.default.fileExists(atPath: base.appendingPathComponent(g.rawValue).appendingPathComponent($0).path)
        }
    }

    /// Systems of the first version cannot draw on the GPU and know nothing of Retina screens until they are updated.
    var drawsOnGpu: Bool { gpu.available && !prefersCores && !Installer.beforeGpu(guest, in: base) }

    func configuration(display size: CGSize) throws -> VZVirtualMachineConfiguration {
        // Whole multiples of 8: every guest's display driver takes them as they are. Linux gets the window's real pixels
        // and is told how many of them make a point.
        let scale = Installer.beforeGpu(guest, in: base) ? 1 : max(1, NSScreen.main?.backingScaleFactor ?? 1)
        if guest == .android { androidSize = device.pixels(gpu: drawsOnGpu) }
        let display = guest == .android ? androidSize
            : CGSize(width: max(640, Int(size.width * scale) / 8 * 8), height: max(480, Int(size.height * scale) / 8 * 8))
        let c = VZVirtualMachineConfiguration()
        c.platform = VZGenericPlatformConfiguration()
        c.cpuCount = cores(guest)
        c.memorySize = UInt64(memory(guest)) << 20

        let boot = VZLinuxBootLoader(kernelURL: kernel)
        boot.initialRamdiskURL = initrd
        boot.commandLine = guest.commandLine(display: display, scale: Int(scale), density: device.density(gpu: drawsOnGpu))
        #if DEBUG
        if let n = ProcessInfo.processInfo.environment["BOOTBOX_CORES"].flatMap(Int.init) { c.cpuCount = n }
        if let a = ProcessInfo.processInfo.environment["BOOTBOX_APPEND"] { boot.commandLine += " " + a }
        #endif
        c.bootLoader = boot

        let changes = folder.appendingPathComponent(Self.changes)
        if guest == .android, !FileManager.default.fileExists(atPath: changes.path) {
            FileManager.default.createFile(atPath: changes.path, contents: nil)
            let h = try FileHandle(forWritingTo: changes); try h.truncate(atOffset: 3 << 30); try h.close()
        }
        c.storageDevices = try guest.disks.map {
            VZVirtioBlockDeviceConfiguration(attachment: try VZDiskImageStorageDeviceAttachment(
                url: folder.appendingPathComponent($0.file), readOnly: $0.readOnly, cachingMode: .cached, synchronizationMode: .fsync))
        }

        let net = VZVirtioNetworkDeviceConfiguration()
        net.attachment = VZNATNetworkDeviceAttachment()
        c.networkDevices = [net]

        let gpu = VZVirtioGraphicsDeviceConfiguration()
        gpu.scanouts = [VZVirtioGraphicsScanoutConfiguration(widthInPixels: Int(display.width), heightInPixels: Int(display.height))]
        c.graphicsDevices = [gpu]
        c.keyboards = [VZUSBKeyboardConfiguration()]
        c.pointingDevices = [VZUSBScreenCoordinatePointingDeviceConfiguration()]
        c.entropyDevices = [VZVirtioEntropyDeviceConfiguration()]
        c.memoryBalloonDevices = [VZVirtioTraditionalMemoryBalloonDeviceConfiguration()]

        let sound = VZVirtioSoundDeviceConfiguration(), out = VZVirtioSoundDeviceOutputStreamConfiguration()
        out.sink = VZHostAudioOutputStreamSink()
        sound.streams = [out]
        c.audioDevices = [sound]

        let share = VZVirtioFileSystemDeviceConfiguration(tag: "shared")
        share.share = VZSingleDirectoryShare(directory: VZSharedDirectory(url: shared, readOnly: false))
        c.directorySharingDevices = [share]
        // Apple's own translator, for x86-64 programs inside the ARM system.
        if VZLinuxRosettaDirectoryShare.availability == .installed {
            let rosetta = VZVirtioFileSystemDeviceConfiguration(tag: "rosetta")
            rosetta.share = try VZLinuxRosettaDirectoryShare()
            c.directorySharingDevices.append(rosetta)
        }

        // The guest's text console goes to console.log beside the disk.
        let log = folder.appendingPathComponent("console.log")
        let console = VZVirtioConsoleDeviceSerialPortConfiguration()
        console.attachment = try VZFileSerialPortAttachment(url: log, append: false)
        #if DEBUG
        if ProcessInfo.processInfo.environment["BOOTBOX_STDIO"] != nil {
            console.attachment = VZFileHandleSerialPortAttachment(fileHandleForReading: .standardInput, fileHandleForWriting: .standardOutput)
        }
        #endif
        c.serialPorts = [console]
        let port = VZVirtioConsoleDeviceSerialPortConfiguration()   // the app's own line into the system
        port.attachment = control.attachment()
        c.serialPorts.append(port)
        c.socketDevices = [VZVirtioSocketDeviceConfiguration()]
        try c.validate()
        return c
    }

    func start(display: CGSize) {
        guard vm == nil, state != .starting else { return }
        if guest == .linuxX86 {
            switch VZLinuxRosettaDirectoryShare.availability {
            case .installed: break
            case .notInstalled:
                state = .starting
                VZLinuxRosettaDirectoryShare.installRosetta { e in
                    Task { @MainActor in
                        if let e { self.state = .failed("This system needs Rosetta: \(e.localizedDescription)") } else { self.state = .ready; self.start(display: display) }
                    }
                }
                return
            default: state = .failed("Rosetta, which this system needs, is not available on this Mac."); return
            }
        }
        gpu.start()
        do {
            let m = VZVirtualMachine(configuration: try configuration(display: display))
            m.delegate = self
            vm = m; started = Date()
            state = .starting
            if drawsOnGpu { gpu.listen(on: m) }
            m.start { [weak self] r in
                guard let self else { return }
                switch r {
                case .success: self.state = .running
                case .failure(let e): self.vm = nil; self.state = .failed(e.localizedDescription)
                }
            }
        } catch {
            let e = error as NSError
            state = .failed(e.domain == VZErrorDomain && e.code == VZError.invalidDiskImage.rawValue || "\(e)".contains("storage device attachment")
                ? "The system's disk cannot be opened. It may still be in use by another Bootbox." : error.localizedDescription)
        }
    }

    /// Asks the system to shut down.
    func requestStop() {
        control.run(guest == .android ? "reboot -p" : "poweroff")
    }
    /// Turns Android's display by quarter turns (1 = to the left).
    func rotate(_ quarter: Int) {
        guard guest == .android, let screen = vm?.graphicsDevices.first?.displays.first else { return }
        let turn = (control.rotation + quarter + 4) % 4
        let size = turn % 2 == 0 ? androidSize : CGSize(width: androidSize.height, height: androidSize.width)
        do { try screen.reconfigure(sizeInPixels: size) } catch { control.status = error.localizedDescription }
        control.setRotation(turn)
    }
    /// Turns the machine off at once, as pulling the plug would.
    func powerOff() { vm?.stop { [weak self] _ in gpu_reset(); self?.vm = nil; self?.state = .stopped } }

    nonisolated func guestDidStop(_ virtualMachine: VZVirtualMachine) {
        gpu_reset()
        Task { @MainActor in self.vm = nil; self.state = .stopped }
    }
    nonisolated func virtualMachine(_ virtualMachine: VZVirtualMachine, didStopWithError error: Error) {
        gpu_reset()
        Task { @MainActor in self.vm = nil; self.state = .failed(error.localizedDescription) }
    }
}
