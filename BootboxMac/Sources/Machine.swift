import Foundation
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
        self == .linuxX86 ? "x86-64 programs, translated by Apple's Rosetta" : "runs on this Mac's own processor"
    }
    /// Disk images in the order the guest sees them; the first may be read-only.
    var disks: [(file: String, readOnly: Bool)] {
        self == .android ? [("rootfs.img", true), ("userdata.img", false)] : [("disk.img", false)]
    }
    func commandLine(display: CGSize) -> String {
        switch self {
        case .linuxARM, .linuxX86:
            return "root=/dev/vda rootfstype=ext4 modules=ext4,virtio_blk,virtio_pci rw console=tty0 console=hvc0 quiet"
        case .android:
            return "console=hvc0 loglevel=4 audit=0 random.trust_cpu=on rdinit=/init "
                + "bootbox.width=\(Int(display.width)) bootbox.height=\(Int(display.height)) bootbox.dpi=200"
        }
    }
}

/// The running system: its files on disk and the virtual machine.
@MainActor
final class Machine: NSObject, ObservableObject, VZVirtualMachineDelegate {
    enum State: Equatable { case missing, ready, starting, running, stopped, failed(String) }

    @Published private(set) var state: State = .missing
    @Published private(set) var vm: VZVirtualMachine?
    let control = AndroidControl()

    @Published var guest: Guest = .linuxARM { didSet { refresh() } }
    private let base: URL
    var folder: URL { base.appendingPathComponent(guest.rawValue, isDirectory: true) }
    var kernel: URL { folder.appendingPathComponent("Image") }
    var initrd: URL { folder.appendingPathComponent("initrd") }
    var shared: URL { base.appendingPathComponent("Shared") }

    static var cores: Int { max(1, min(ProcessInfo.processInfo.activeProcessorCount, VZVirtualMachineConfiguration.maximumAllowedCPUCount)) }
    /// Half of the Mac's memory, between 2 and 8 GB.
    static var memory: UInt64 { min(max(ProcessInfo.processInfo.physicalMemory / 2, 2 << 30), 8 << 30) }

    override init() {
        var base = FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("Bootbox", isDirectory: true)
        #if DEBUG
        if let p = ProcessInfo.processInfo.environment["BOOTBOX_DIR"] { base = URL(fileURLWithPath: p, isDirectory: true) }
        #endif
        self.base = base
        super.init()
        try? FileManager.default.createDirectory(at: shared, withIntermediateDirectories: true)
        refresh()
    }

    func refresh() {
        guard vm == nil else { return }
        state = installed(guest) ? .ready : .missing
    }

    func installed(_ g: Guest) -> Bool {
        (["Image", "initrd"] + g.disks.map(\.file)).allSatisfy {
            FileManager.default.fileExists(atPath: base.appendingPathComponent(g.rawValue).appendingPathComponent($0).path)
        }
    }

    func configuration(display size: CGSize) throws -> VZVirtualMachineConfiguration {
        // Whole multiples of 8: every guest's display driver takes them as they are.
        // Android has one of its own, that of a 9-inch tablet; the window scales it.
        let display = guest == .android ? CGSize(width: 1600, height: 1000)
            : CGSize(width: max(640, Int(size.width) / 8 * 8), height: max(480, Int(size.height) / 8 * 8))
        let c = VZVirtualMachineConfiguration()
        c.platform = VZGenericPlatformConfiguration()
        c.cpuCount = Self.cores
        c.memorySize = Self.memory

        let boot = VZLinuxBootLoader(kernelURL: kernel)
        boot.initialRamdiskURL = initrd
        boot.commandLine = guest.commandLine(display: display)
        c.bootLoader = boot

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
        if guest == .android {
            let port = VZVirtioConsoleDeviceSerialPortConfiguration()
            port.attachment = control.attachment()
            c.serialPorts.append(port)
        }
        try c.validate()
        return c
    }

    func start(display: CGSize) {
        guard vm == nil else { return }
        do {
            let m = VZVirtualMachine(configuration: try configuration(display: display))
            m.delegate = self
            vm = m
            state = .starting
            m.start { [weak self] r in
                guard let self else { return }
                switch r {
                case .success: self.state = .running
                case .failure(let e): self.vm = nil; self.state = .failed(e.localizedDescription)
                }
            }
        } catch { state = .failed(error.localizedDescription) }
    }

    /// Asks the system to shut down.
    func requestStop() {
        if guest == .android { control.run("reboot -p") } else { try? vm?.requestStop() }
    }
    /// Turns Android's display by quarter turns (1 = to the left).
    func rotate(_ quarter: Int) {
        guard guest == .android, let screen = vm?.graphicsDevices.first?.displays.first else { return }
        let turn = (control.rotation + quarter + 4) % 4
        let size = turn % 2 == 0 ? CGSize(width: 1600, height: 1000) : CGSize(width: 1000, height: 1600)
        do { try screen.reconfigure(sizeInPixels: size) } catch { control.status = error.localizedDescription }
        control.setRotation(turn)
    }
    /// Turns the machine off at once, as pulling the plug would.
    func powerOff() { vm?.stop { [weak self] _ in self?.vm = nil; self?.state = .stopped } }

    nonisolated func guestDidStop(_ virtualMachine: VZVirtualMachine) {
        Task { @MainActor in self.vm = nil; self.state = .stopped }
    }
    nonisolated func virtualMachine(_ virtualMachine: VZVirtualMachine, didStopWithError error: Error) {
        Task { @MainActor in self.vm = nil; self.state = .failed(error.localizedDescription) }
    }
}
