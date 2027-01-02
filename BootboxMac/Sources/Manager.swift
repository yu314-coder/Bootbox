import SwiftUI
import UniformTypeIdentifiers
import Virtualization

/// Panels to choose files with.
@MainActor
enum Choose {
    static let images = ["iso", "img", "raw"].compactMap { UTType(filenameExtension: $0) } + [.diskImage]
    static func image(_ title: String, _ done: (URL) -> Void) {
        let p = NSOpenPanel(); p.message = title; p.allowedContentTypes = images; p.allowsOtherFileTypes = true
        if p.runModal() == .OK, let u = p.url { done(u) }
    }
    static func folder(_ done: (URL) -> Void) {
        let p = NSOpenPanel(); p.canChooseDirectories = true; p.canChooseFiles = false; p.canCreateDirectories = true; p.prompt = "Use This Folder"
        if p.runModal() == .OK, let u = p.url { done(u) }
    }
    static func save(_ name: String, _ done: (URL) -> Void) {
        let p = NSSavePanel(); p.nameFieldStringValue = name; p.canCreateDirectories = true
        if p.runModal() == .OK, let u = p.url { done(u) }
    }
}

/// The start page: the systems and machines on the left, what the chosen one has on the right.
struct ContentView: View {
    enum Item: Hashable { case system(Guest), own(UUID), storage }
    @ObservedObject var machine: Machine
    @ObservedObject var installer: Installer
    @ObservedObject var machines: Machines
    @Environment(\.openWindow) private var openWindow
    @State private var item = Item.system(.linuxARM)
    @State private var making: Making?
    struct Making: Identifiable { let id = UUID(); var image: URL? }
    #if DEBUG
    private static var launched = false
    #endif

    var body: some View {
        GeometryReader { g in
            if let vm = machine.vm {
                if machine.guest == .android { AndroidScreen(machine: machine, control: machine.control, vm: vm) } else { MachineView(vm: vm) }
            } else {
                HStack(spacing: 0) {
                    sidebar.frame(width: 290).background(.white.opacity(0.035))
                    Divider()
                    detail(g.size).frame(maxWidth: .infinity, maxHeight: .infinity)
                }
                .onAppear { appeared(g.size) }
            }
        }
        .frame(minWidth: machine.vm == nil ? 860 : 340, minHeight: machine.vm == nil ? 560 : 440)
        .background(Color(red: 0.02, green: 0.04, blue: 0.09))
        .preferredColorScheme(.dark)
        .sheet(item: $making) { m in NewMachine(machines: machines, given: m.image) { item = .own($0) } }
        .alert("That did not work", isPresented: Binding(get: { machines.error != nil }, set: { if !$0 { machines.error = nil } })) { Button("OK") {} } message: { Text(machines.error ?? "") }
        .dropDestination(for: URL.self) { u, _ in
            guard machine.vm == nil, let f = u.first(where: { ["iso", "img", "raw"].contains($0.pathExtension.lowercased()) }) else { return false }
            making = Making(image: f); return true
        }
        .onChange(of: machine.base) { machines.load(from: machine.base) }
    }

    private func appeared(_ size: CGSize) {
        #if DEBUG
        if let g = ProcessInfo.processInfo.environment["BOOTBOX_GUEST"].flatMap(Guest.init) { machine.guest = g }
        #endif
        machine.refresh(); machine.gpu.start()
        if machines.base != machine.base { machines.load(from: machine.base) }
        #if DEBUG
        if let d = ProcessInfo.processInfo.environment["BOOTBOX_DEVICE"].flatMap(AndroidDevice.init) { machine.device = d }
        guard !Self.launched else { return }
        Self.launched = true
        item = .system(machine.guest)
        if let p = ProcessInfo.processInfo.environment["BOOTBOX_USE"] { machine.use(folder: URL(fileURLWithPath: p, isDirectory: true)) }
        FileHandle.standardError.write(Data("FOLDER \(machine.base.path) \(machine.state) sandboxed \(NSHomeDirectory().contains("Containers"))\n".utf8))
        if CommandLine.arguments.contains("--boot"), machine.state == .ready { machine.start(display: size) }
        if CommandLine.arguments.contains("--install") { installer.install(machine.guest, in: machine.base) { machine.refresh() } }
        if CommandLine.arguments.contains("--update") { installer.install(machine.guest, in: machine.base, update: true) { machine.refresh(); FileHandle.standardError.write(Data("UPDATED \(installer.errors[machine.guest] ?? "ok")\n".utf8)) } }
        machine.runScript()
        #if RIG
        TestScript.run(machine, machines, show: { item = $0 }, make: { making = $1 ? Making(image: $0) : nil }, open: { openWindow(id: "machine", value: $0) }, terminal: { openWindow(id: "terminal", value: $0) })
        #endif
        #endif
    }

    // MARK: the list

    private var sidebar: some View {
        VStack(alignment: .leading, spacing: 0) {
            Text("Bootbox Boot Manager").font(.system(.headline, design: .monospaced)).padding(.horizontal, 16).padding(.vertical, 16)
            ScrollView {
                VStack(alignment: .leading, spacing: 3) {
                    heading("Ready-made systems")
                    ForEach(Guest.allCases) { g in
                        row(.system(g), g.icon, g.title, installer.running[g].map { "Installing, \(Int($0.fraction * 100)) %" } ?? (machine.installed(g) ? (installer.hasUpdate(g, in: machine.base) ? "Update available" : "Installed") : "Not installed"))
                    }
                    heading("My machines").padding(.top, 14)
                    ForEach(machines.all) { m in row(.own(m.id), "💿", m.name, Self.words(machines.runner(m.id).state)) }
                    if machines.all.isEmpty {
                        Text("Make one from an installer image (.iso): press New Machine, or drop the image here.").font(.callout).foregroundStyle(.secondary).padding(.horizontal, 10).padding(.vertical, 6).fixedSize(horizontal: false, vertical: true)
                    }
                }
                .padding(.horizontal, 8)
            }
            if let b = machines.busy { HStack(spacing: 8) { ProgressView().controlSize(.small); Text(b).font(.callout).lineLimit(1) }.padding(.horizontal, 16).padding(.vertical, 8) }
            Divider()
            HStack {
                Button { making = Making() } label: { Label("New Machine…", systemImage: "plus") }.disabled(machines.busy != nil)
                Spacer()
                Button { item = .storage } label: { Label("Storage", systemImage: "internaldrive") }
            }
            .padding(12)
        }
    }
    static func words(_ s: Runner.State) -> String {
        switch s { case .off, .stopped: return "Off"; case .starting: return "Starting…"; case .running: return "Running"; case .paused: return "Paused"; case .failed: return "Did not start" }
    }
    private func heading(_ t: String) -> some View { Text(t).font(.caption.weight(.semibold)).foregroundStyle(.secondary).padding(.horizontal, 10).padding(.vertical, 4) }
    private func row(_ i: Item, _ icon: String, _ title: String, _ below: String) -> some View {
        Button { item = i; if case .system(let g) = i { machine.guest = g } } label: {
            HStack(spacing: 10) {
                Text(icon).font(.title2)
                VStack(alignment: .leading, spacing: 1) { Text(title).lineLimit(1); Text(below).font(.caption).foregroundStyle(below == "Running" ? Color.green : .secondary) }
                Spacer(minLength: 0)
            }
            .padding(.horizontal, 10).padding(.vertical, 7).contentShape(Rectangle())
            .background(RoundedRectangle(cornerRadius: 7).fill(item == i ? Color.accentColor.opacity(0.35) : .clear))
        }
        .buttonStyle(.plain)
        .simultaneousGesture(TapGesture(count: 2).onEnded { if case .own(let id) = i { start(id) } })
    }
    private func start(_ id: UUID) {
        let r = machines.runner(id)
        if r.vm == nil { r.start(shared: machine.shared) }
        if r.vm != nil { openWindow(id: "machine", value: id) }
    }

    @ViewBuilder private func detail(_ size: CGSize) -> some View {
        switch item {
        case .system(let g): SystemPage(machine: machine, installer: installer, machines: machines, g: g, size: size)
        case .own(let id):
            if let m = machines[id] { OwnPage(machines: machines, runner: machines.runner(id), m: m, shared: machine.shared, start: { start(id) }) { item = .system(machine.guest) }.id(id) }
            else { Color.clear.onAppear { item = .system(machine.guest) } }
        case .storage: StoragePage(machine: machine, installer: installer, machines: machines)
        }
    }
}

/// Title, state and the large button of a page.
private struct Header<Buttons: View>: View {
    let icon: String, title: String, below: String
    @ViewBuilder let buttons: Buttons
    var body: some View {
        HStack(spacing: 16) {
            Text(icon).font(.system(size: 42))
            VStack(alignment: .leading, spacing: 3) {
                Text(title).font(.system(.title2, design: .monospaced).bold()).lineLimit(2)
                Text(below).font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 12)
            buttons
        }
        .padding(.horizontal, 24).padding(.top, 22).padding(.bottom, 8)
    }
}

enum Sizes {
    static let gigabyte: Int64 = 1_000_000_000      // as the Finder counts
    static let memory = [1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128].filter { UInt64($0) << 30 <= min(ProcessInfo.processInfo.physicalMemory, VZVirtualMachineConfiguration.maximumAllowedMemorySize) }
}

private struct CoresAndMemory: View {
    @Binding var cores: Int
    @Binding var memory: Int   // MB
    var body: some View {
        LabeledContent("Processor cores") { Stepper("\(cores) of \(Machine.cores)", value: $cores, in: 1...Machine.cores).monospacedDigit() }
        Picker("Memory", selection: $memory) {
            if !Sizes.memory.contains(where: { $0 << 10 == memory }) { Text("\(memory) MB").tag(memory) }
            ForEach(Sizes.memory, id: \.self) { Text("\($0) GB").tag($0 << 10) }
        }
        if UInt64(memory) << 20 > ProcessInfo.processInfo.physicalMemory * 3 / 4 {
            Text("This leaves little of the Mac's \(ProcessInfo.processInfo.physicalMemory >> 30) GB for everything else.").font(.callout).foregroundStyle(.orange)
        }
    }
}

/// Snapshots of a system or machine that is off.
private struct Snapshots: View {
    @ObservedObject var machines: Machines
    let folder: URL, files: [String], own: UUID?, off: Bool
    @State private var asking = false
    @State private var name = ""
    @State private var back: Snapshot?
    var body: some View {
        let all = machines.snapshots(folder)
        Section {
            ForEach(all) { s in
                HStack {
                    VStack(alignment: .leading, spacing: 1) { Text(s.name); Text(s.date.formatted(date: .abbreviated, time: .shortened)).font(.caption).foregroundStyle(.secondary) }
                    Spacer()
                    Button("Go Back to This…") { back = s }.disabled(!off || machines.busy != nil)
                    Button { machines.delete(s, in: folder) } label: { Image(systemName: "trash") }.buttonStyle(.borderless).help("Delete this snapshot").accessibilityLabel("Delete the snapshot \(s.name)").disabled(machines.busy != nil)
                }
            }
            HStack {
                Text(off ? "A snapshot keeps the disks as they are now and takes room only for what changes later." : "Snapshots are taken while it is off.").font(.callout).foregroundStyle(.secondary)
                Spacer()
                Button("Take Snapshot…") { name = Date().formatted(date: .abbreviated, time: .shortened); asking = true }.disabled(!off || machines.busy != nil)
            }
        } header: { Text("Snapshots") }
        .alert("New snapshot", isPresented: $asking) {
            TextField("Name", text: $name)
            Button("Take Snapshot") { machines.take(name.isEmpty ? "Snapshot" : name, of: folder, files: files) }
            Button("Cancel", role: .cancel) {}
        }
        .confirmationDialog("Go back to “\(back?.name ?? "")”?", isPresented: Binding(get: { back != nil }, set: { if !$0 { back = nil } }), presenting: back) { s in
            Button("Go Back", role: .destructive) { machines.restore(s, in: folder, files: files, own: own) }
        } message: { _ in Text("Everything changed since then is lost, unless you take a snapshot of it first.") }
    }
}

/// One of the app's own systems.
private struct SystemPage: View {
    @ObservedObject var machine: Machine
    @ObservedObject var installer: Installer
    @ObservedObject var machines: Machines
    let g: Guest
    let size: CGSize
    @State private var deleting = false
    @State private var undoing = false

    var body: some View {
        let installed = machine.installed(g), update = installer.hasUpdate(g, in: machine.base)
        VStack(spacing: 0) {
            Header(icon: g.icon, title: g.title, below: g.detail) { mainButton(installed, update) }
            if let t = message { Text(t).font(.callout).foregroundStyle(.orange).frame(maxWidth: .infinity, alignment: .leading).padding(.horizontal, 24).padding(.bottom, 4) }
            Form {
                if let p = installer.running[g] {
                    Section { ProgressView(value: p.fraction); HStack { Text(p.text).foregroundStyle(.secondary); Spacer(); Button("Stop") { installer.stop(g) } } }
                } else if !installed {
                    Section {
                        if let s = Catalog.shared[g] { LabeledContent("Download", value: Installer.bytes(s.download)); LabeledContent("On disk", value: Installer.bytes(s.onDisk)) }
                        if installer.hasPartial(g, in: machine.base) { HStack { Text("A part is already downloaded."); Spacer(); Button("Remove It") { installer.discard(g, in: machine.base) } } }
                    }
                }
                Section("System") {
                    CoresAndMemory(cores: Binding(get: { machine.cores(g) }, set: { machine.set(cores: $0, g) }), memory: Binding(get: { machine.memory(g) }, set: { machine.set(memory: $0, g) }))
                    if g == .android { Picker("Device", selection: $machine.device) { ForEach(AndroidDevice.allCases) { Text($0.title).tag($0) } } }
                    if machine.gpu.available {
                        Picker("Graphics", selection: $machine.prefersCores) {
                            Text("\(machine.gpu.name), \(g == .android ? "OpenGL ES 2.0" : "OpenGL 2.1")").tag(false)
                            Text("Processor cores, \(g == .android ? "OpenGL ES 3.1" : "OpenGL 4.5")").tag(true)
                        }.help("The Mac's GPU is many times faster. A program that needs a newer OpenGL than it offers here runs with the processor cores.")
                        if Installer.beforeGpu(g, in: machine.base) { Text("The processor cores draw until the system is updated.").font(.callout).foregroundStyle(.secondary) }
                    } else { LabeledContent("Graphics", value: machine.gpu.name) }
                }
                if installed {
                    Section("Storage") {
                        LabeledContent("Disk", value: "\(Installer.bytes(machine.space(g))) used, grows up to \(Installer.bytes(Catalog.shared[g]?.capacity ?? 0))")
                        LabeledContent("Shared folder") { Button("Show in Finder") { NSWorkspace.shared.open(machine.shared) } }
                        if g == .android { LabeledContent("System files") { Button("Undo Changes…") { undoing = true }.disabled(!machine.hasSystemChanges) } }
                        LabeledContent("") { Button("Delete System…", role: .destructive) { deleting = true }.disabled(installer.running[g] != nil) }
                    }
                    Snapshots(machines: machines, folder: machine.folder(g), files: machine.snapshotFiles(g), own: nil, off: installer.running[g] == nil)
                }
            }
            .formStyle(.grouped).scrollContentBackground(.hidden)
        }
        .confirmationDialog("Delete \(g.title)?", isPresented: $deleting) { Button("Delete", role: .destructive) { machine.delete(g) } } message: {
            Text("Everything kept in it is lost with its snapshots, except the files in the shared folder. It can be installed again, as new.")
        }
        .confirmationDialog("Put Android's system files back as they were installed?", isPresented: $undoing) { Button("Undo Changes", role: .destructive) { machine.undoSystemChanges() } } message: {
            Text("This undoes what was changed in /system and /vendor with root. Apps and their data stay.")
        }
    }

    @ViewBuilder private func mainButton(_ installed: Bool, _ update: Bool) -> some View {
        HStack {
            if installed {
                if update, let s = Catalog.shared[g] {
                    Button("Update (\(Installer.bytes(s.update(from: Installer.installedVersion(g, in: machine.base) ?? 0).download)))") { installer.install(g, in: machine.base, update: true) { machine.refresh() } }
                        .disabled(installer.running[g] != nil || machine.state == .starting || machines.busy != nil).buttonStyle(.bordered).help("Your files, apps and settings stay.")
                }
                Button("Boot ▶") { machine.guest = g; machine.start(display: size) }.disabled(machine.state == .starting || installer.running[g] != nil || machines.busy != nil)
            } else {
                Button(installer.hasPartial(g, in: machine.base) ? "Continue Installing" : "Install") { installer.install(g, in: machine.base) { machine.refresh() } }.disabled(installer.running[g] != nil)
            }
        }
        .buttonStyle(.borderedProminent).controlSize(.large).keyboardShortcut(.defaultAction).fixedSize()
    }
    private var message: String? {
        if let e = installer.errors[g] { return e }
        guard machine.guest == g, case .failed(let e) = machine.state else { return nil }
        return e
    }
}

/// A machine of the user's: state, settings, storage.
private struct OwnPage: View {
    /// Makes the folder with Rosetta visible in a Linux machine and has its kernel start x86-64 programs with it.
    private static let rosetta = #"""
        sudo mkdir -p /media/rosetta
        sudo mount -t virtiofs rosetta /media/rosetta
        echo ':rosetta:M::\x7fELF\x02\x01\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x02\x00\x3e\x00:\xff\xff\xff\xff\xff\xfe\xfe\x00\xff\xff\xff\xff\xff\xff\xff\xff\xfe\xff\xff\xff:/media/rosetta/rosetta:CF' | sudo tee /proc/sys/fs/binfmt_misc/register

        """#
    @ObservedObject var machines: Machines
    @ObservedObject var runner: Runner
    let m: OwnMachine
    let shared: URL
    let start: () -> Void
    let gone: () -> Void
    @State private var name = ""
    @State private var deleting = false
    @State private var removing: OwnMachine.Disk?
    @State private var sizing: OwnMachine.Disk?
    @State private var adding = false
    @State private var gigabytes = 64
    @Environment(\.openWindow) private var openWindow

    private func setting<T: Equatable>(_ k: WritableKeyPath<OwnMachine, T>) -> Binding<T> {
        Binding(get: { m[keyPath: k] }, set: { v in machines.change(m.id) { $0[keyPath: k] = v } })
    }
    var body: some View {
        let off = runner.vm == nil
        VStack(spacing: 0) {
            Header(icon: "💿", title: m.name, below: state) { buttons(off).fixedSize() }
            Form {
                Section {
                    TextField("Name", text: $name).onSubmit(rename).onChange(of: name) { rename() }
                }
                Section {
                    CoresAndMemory(cores: setting(\.cores), memory: setting(\.memory))
                } header: { Text("System") } footer: { if !off { Text("Changes count from the next start.").foregroundStyle(.secondary) } }
                Section("Storage") {
                    LabeledContent("Installer disc (.iso)") {
                        HStack {
                            Text(m.disc?.name ?? "empty").foregroundStyle(m.disc == nil ? .secondary : .primary).lineLimit(1).truncationMode(.middle)
                            Button("Choose…") { insert() }
                            if m.disc != nil { Button("Eject") { runner.setDisc(nil) } }
                        }
                    }
                    ForEach(m.disks) { d in
                        LabeledContent {
                            Menu { diskMenu(d, off) } label: { Image(systemName: "ellipsis.circle") }.menuStyle(.borderlessButton).menuIndicator(.hidden).fixedSize().disabled(!off || machines.busy != nil).accessibilityLabel("Options for \(d.name)")
                        } label: {
                            Text(d.name); Text("\(Installer.bytes(d.size)), \(Installer.bytes(Machines.used(machines.file(d, of: m)))) used")
                        }
                    }
                    HStack {
                        Button("Add a Disk…") { gigabytes = 64; adding = true }
                        Button("Add from an Image…") { Choose.image("Choose a disk image (.img, .raw). It is copied; the file itself stays as it is.") { machines.importDisk(m.id, from: $0) } }
                    }.disabled(!off || machines.busy != nil)
                }
                Section {
                    Toggle("Network", isOn: setting(\.network)).help("Through the Mac's connection, as behind a router")
                    Toggle("Sound", isOn: setting(\.sound))
                    Toggle(isOn: setting(\.shared)) { Text("Shared folder"); Text("In the machine: sudo mount -t virtiofs shared /mnt").textSelection(.enabled) }
                    Toggle(isOn: setting(\.clipboard)) { Text("Shared clipboard"); Text("With the package spice-vdagent in the machine") }
                    Toggle(isOn: setting(\.rosetta)) {
                        Text("Rosetta for x86-64 programs")
                        HStack { Text("In the machine, once after each start:"); Button("Copy the Commands") { NSPasteboard.general.clearContents(); NSPasteboard.general.setString(Self.rosetta, forType: .string) }.controlSize(.small) }
                    }.disabled(VZLinuxRosettaDirectoryShare.availability != .installed)
                    Toggle(isOn: setting(\.retina)) { Text("Full Retina resolution"); Text("Sharper, but small until the display is set to 200 % in the machine") }
                } header: { Text("Devices") } footer: { if !off { Text("Changes count from the next start.").foregroundStyle(.secondary) } }
                Snapshots(machines: machines, folder: machines.folder(m.id), files: machines.snapshotFiles(m), own: m.id, off: off)
            }
            .formStyle(.grouped).scrollContentBackground(.hidden)
        }
        .onAppear { name = m.name }
        .confirmationDialog("Delete “\(m.name)”?", isPresented: $deleting) { Button("Delete", role: .destructive) { machines.delete(m.id); gone() } } message: { Text("Its disks and snapshots are deleted with everything in them. The installer image stays where it is.") }
        .confirmationDialog("Remove “\(removing?.name ?? "")”?", isPresented: Binding(get: { removing != nil }, set: { if !$0 { removing = nil } }), presenting: removing) { d in
            Button("Remove", role: .destructive) { machines.remove(d, of: m.id) }
        } message: { _ in Text("Everything on this disk is lost. Snapshots that hold it stay.") }
        .sheet(isPresented: $adding) { SizeSheet(title: "New disk", note: "It takes room on the Mac only for what is written to it.", least: 1, gigabytes: $gigabytes, action: "Add") { machines.addDisk(m.id, size: Int64($0) * Sizes.gigabyte) } }
        .sheet(item: $sizing) { d in SizeSheet(title: "Enlarge \(d.name)", note: "The machine sees a larger disk; its own disk program then enlarges the partition on it. A disk cannot be made smaller.", least: Int(d.size / Sizes.gigabyte) + 1, gigabytes: $gigabytes, action: "Enlarge") { machines.enlarge(d, of: m.id, to: Int64($0) * Sizes.gigabyte) } }
    }

    @ViewBuilder private func buttons(_ off: Bool) -> some View {
        HStack {
            Menu {
                if off {
                    Button("Start from the Disc") { runner.start(shared: shared, fromDisc: true); if runner.vm != nil { openWindow(id: "machine", value: m.id) } }.disabled(m.disc == nil)
                    Divider()
                    Button("Duplicate") { machines.duplicate(m.id) }.disabled(machines.busy != nil)
                    Button("Show in Finder") { NSWorkspace.shared.activateFileViewerSelecting([machines.folder(m.id)]) }
                    Divider()
                    Button("Delete…", role: .destructive) { deleting = true }.disabled(machines.busy != nil)
                } else {
                    Button(runner.state == .paused ? "Resume" : "Pause") { runner.state == .paused ? runner.resume() : runner.pause() }
                    Button("Text Console") { openWindow(id: "terminal", value: TerminalWindow.Target.machine(m.id)) }
                    Divider()
                    Button("Power Off") { runner.powerOff() }
                }
            } label: { Image(systemName: "ellipsis.circle") }.menuIndicator(.hidden).controlSize(.large).fixedSize().accessibilityLabel("More")
            if !off { Button("Shut Down") { runner.requestStop() }.controlSize(.large) }
            Button(off ? "Start ▶" : "Show") { start() }.buttonStyle(.borderedProminent).controlSize(.large).keyboardShortcut(.defaultAction).disabled(machines.busy != nil && off)
        }
    }
    @ViewBuilder private func diskMenu(_ d: OwnMachine.Disk, _ off: Bool) -> some View {
        Button("Enlarge…") { gigabytes = max(1, Int(d.size / Sizes.gigabyte)) * 2; sizing = d }
        Button("Export a Copy…") { Choose.save("\(m.name) \(d.name).img") { machines.export(d, of: m.id, to: $0) } }
        Divider()
        Button("Remove…", role: .destructive) { removing = d }
    }
    private func rename() { let n = name.trimmingCharacters(in: .whitespacesAndNewlines); if !n.isEmpty { machines.change(m.id) { $0.name = n } } }
    private func insert() {
        Choose.image("Choose an installer image (.iso) for ARM64.") { u in
            do { if let r = try read(u).refusal { machines.error = r } else { runner.setDisc(u) } } catch { machines.error = error.localizedDescription }
        }
    }
    private func read(_ u: URL) throws -> DiscImage { let o = u.startAccessingSecurityScopedResource(); defer { if o { u.stopAccessingSecurityScopedResource() } }; return try DiscImage.read(u) }
    private var state: String {
        if case .failed(let e) = runner.state { return e }
        return runner.note.isEmpty || runner.vm == nil ? ContentView.words(runner.state) : "\(ContentView.words(runner.state)) – \(runner.note)"
    }
}

private struct SizeSheet: View {
    let title: String, note: String, least: Int
    @Binding var gigabytes: Int
    let action: String
    let done: (Int) -> Void
    @Environment(\.dismiss) private var dismiss
    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            Text(title).font(.headline)
            HStack { TextField("Size", value: $gigabytes, format: .number.grouping(.never)).frame(width: 80).multilineTextAlignment(.trailing); Text("GB"); Stepper("", value: $gigabytes, in: least...8192, step: 8).labelsHidden() }
            Text(note).font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true)
            HStack { Spacer(); Button("Cancel", role: .cancel) { dismiss() }; Button(action) { done(gigabytes); dismiss() }.keyboardShortcut(.defaultAction).disabled(gigabytes < least || gigabytes > 8192) }
        }
        .padding(20).frame(width: 360)
    }
}

/// Makes a machine from an installer image, from a disk image, or empty.
private struct NewMachine: View {
    @ObservedObject var machines: Machines
    let given: URL?
    let done: (UUID) -> Void
    enum From: Hashable { case installer, image, nothing }
    @Environment(\.dismiss) private var dismiss
    @State private var from = From.installer
    @State private var file: URL?
    @State private var found: DiscImage?
    @State private var problem: String?
    @State private var name = ""
    @State private var named = false
    @State private var cores = min(4, Machine.cores)
    @State private var memory = 4096
    @State private var disk = 64

    var body: some View {
        VStack(spacing: 0) {
            Form {
                Section("New machine") {
                    Picker("Start with", selection: $from) { Text("An installer image (.iso)").tag(From.installer); Text("An existing disk image (.img, .raw)").tag(From.image); Text("An empty disk").tag(From.nothing) }
                        .onChange(of: from) { file = nil; found = nil; problem = nil }
                    if from != .nothing {
                        LabeledContent(from == .installer ? "Installer image" : "Disk image") {
                            HStack { Text(file?.lastPathComponent ?? "none").foregroundStyle(file == nil ? .secondary : .primary).lineLimit(1).truncationMode(.middle); Button("Choose…") { Choose.image("Choose an image of a system for ARM64 (arm64, aarch64).", take) } }
                        }
                        if let problem { Text(problem).font(.callout).foregroundStyle(.orange).fixedSize(horizontal: false, vertical: true) }
                        else if let w = found?.warning { Text(w).font(.callout).foregroundStyle(.orange).fixedSize(horizontal: false, vertical: true) }
                        else if found != nil { Label("For ARM64 – this Mac can run it.", systemImage: "checkmark.circle.fill").font(.callout).foregroundStyle(.green) }
                        else { Text("Linux systems for ARM64, such as Ubuntu, Debian, Fedora or Alpine. Images for Intel PCs do not run here.").font(.callout).foregroundStyle(.secondary).fixedSize(horizontal: false, vertical: true) }
                    }
                    TextField("Name", text: $name).onChange(of: name) { named = true }
                }
                Section {
                    CoresAndMemory(cores: $cores, memory: $memory)
                    LabeledContent(from == .image ? "Disk at least" : "Disk") { HStack { TextField("", value: $disk, format: .number.grouping(.never)).labelsHidden().frame(width: 70).multilineTextAlignment(.trailing); Text("GB"); Stepper("", value: $disk, in: 1...8192, step: 8).labelsHidden() } }
                } footer: { Text("The disk takes room on the Mac only for what is written to it. All of this can be changed later.").foregroundStyle(.secondary) }
            }
            .formStyle(.grouped)
            HStack { Spacer(); Button("Cancel", role: .cancel) { dismiss() }; Button("Create") { create() }.keyboardShortcut(.defaultAction).disabled(!ready) }.padding(16)
        }
        .frame(width: 560, height: 500)
        .onAppear { if let given { if given.pathExtension.lowercased() != "iso" { from = .image; DispatchQueue.main.async { take(given) } } else { take(given) } } }
    }
    private var ready: Bool { (from == .nothing || (file != nil && problem == nil)) && !name.trimmingCharacters(in: .whitespaces).isEmpty && (1...8192).contains(disk) && machines.busy == nil }
    private func take(_ u: URL) {
        let o = u.startAccessingSecurityScopedResource(); defer { if o { u.stopAccessingSecurityScopedResource() } }
        file = u; found = nil; problem = nil
        do {
            let d = try DiscImage.read(u); found = d; problem = d.refusal
            if !named || name.isEmpty { name = (d.label.isEmpty || d.label == "ISOIMAGE" ? u.deletingPathExtension().lastPathComponent : d.label).replacingOccurrences(of: "_", with: " "); DispatchQueue.main.async { named = false } }
        } catch { problem = error.localizedDescription }
    }
    private func create() {
        machines.create(name: name.trimmingCharacters(in: .whitespacesAndNewlines), cores: cores, memory: memory, disk: Int64(disk) * Sizes.gigabyte, disc: from == .installer ? file : nil, image: from == .image ? file : nil, done: done)
        dismiss()
    }
}

/// What takes room, and where it is.
private struct StoragePage: View {
    @ObservedObject var machine: Machine
    @ObservedObject var installer: Installer
    @ObservedObject var machines: Machines
    private struct Line: Identifiable { let id: String; let icon, title, below: String; let bytes: Int64; let folder: URL }
    @State private var lines: [Line] = []
    @State private var free: (Int64, Int64) = (0, 0)
    var body: some View {
        VStack(spacing: 0) {
            Header(icon: "🗄️", title: "Storage", below: machine.usesOwnFolder ? machine.base.path : "In the app's own folder") { EmptyView() }
            Form {
                Section {
                    LabeledContent("Free on this disk", value: "\(Installer.bytes(free.0)) of \(Installer.bytes(free.1))")
                    ProgressView(value: free.1 > 0 ? 1 - Double(free.0) / Double(free.1) : 0)
                    LabeledContent("Folder for systems and machines") {
                        HStack {
                            Button("Choose…") { Choose.folder { machine.use(folder: $0) } }
                            if machine.usesOwnFolder { Button("Use the App's Own") { machine.use(folder: nil) } }
                        }.disabled(installer.busy || !machines.running.isEmpty || machines.busy != nil)
                    }
                } footer: { Text("Another folder, on an external disk for example, has systems and machines of its own; those in this one stay and are there again when you come back to it. It must be on a disk formatted as APFS.").foregroundStyle(.secondary) }
                Section("What takes room") {
                    ForEach(lines) { l in
                        HStack(spacing: 10) {
                            Text(l.icon)
                            VStack(alignment: .leading, spacing: 1) { Text(l.title); if !l.below.isEmpty { Text(l.below).font(.caption).foregroundStyle(.secondary) } }
                            Spacer()
                            Text(Installer.bytes(l.bytes)).monospacedDigit().foregroundStyle(.secondary)
                            Button { NSWorkspace.shared.activateFileViewerSelecting([l.folder]) } label: { Image(systemName: "magnifyingglass.circle") }.buttonStyle(.borderless).help("Show in Finder").accessibilityLabel("Show \(l.title) in Finder")
                        }
                    }
                    if lines.isEmpty { Text("Nothing installed yet.").foregroundStyle(.secondary) }
                }
                ForEach(Guest.allCases.filter { installer.hasPartial($0, in: machine.base) && installer.running[$0] == nil }) { g in
                    HStack { Text("Unfinished download of \(g.title)"); Spacer(); Button("Remove") { installer.discard(g, in: machine.base) } }
                }
            }
            .formStyle(.grouped).scrollContentBackground(.hidden)
        }
        .task(id: "\(machine.base.path) \(machines.all.count) \(machines.busy ?? "") \(installer.busy)") { await measure() }
    }
    private func measure() async {
        var all: [(String, String, String, String, URL)] = []
        for g in Guest.allCases where machine.installed(g) { let n = machines.snapshots(machine.folder(g)).count; all.append((g.rawValue, g.icon, g.title, n > 0 ? "\(n) snapshot\(n == 1 ? "" : "s")" : "", machine.folder(g))) }
        for m in machines.all {
            let n = machines.snapshots(machines.folder(m.id)).count
            all.append((m.id.uuidString, "💿", m.name, "\(m.disks.count) disk\(m.disks.count == 1 ? "" : "s"), \(Installer.bytes(m.disks.reduce(0) { $0 + $1.size }))" + (n > 0 ? ", \(n) snapshot\(n == 1 ? "" : "s")" : ""), machines.folder(m.id)))
        }
        all.append(("shared", "📁", "Shared folder", "", machine.shared))
        let what = all, base = machine.base
        let r = await Task.detached { () -> ([Line], (Int64, Int64)) in
            let v = try? URL(fileURLWithPath: base.path).resourceValues(forKeys: [.volumeAvailableCapacityForImportantUsageKey, .volumeAvailableCapacityKey, .volumeTotalCapacityKey])
            return (what.map { Line(id: $0.0, icon: $0.1, title: $0.2, below: $0.3, bytes: Machines.used($0.4), folder: $0.4) },
                    (max(v?.volumeAvailableCapacityForImportantUsage ?? 0, Int64(v?.volumeAvailableCapacity ?? 0)), Int64(v?.volumeTotalCapacity ?? 0)))
        }.value
        if !Task.isCancelled { lines = r.0; free = r.1 }
    }
}

/// The window a machine of the user's runs in. Closing it leaves the machine running.
struct OwnWindow: View {
    @ObservedObject var runner: Runner
    @ObservedObject var machines: Machines
    let shared: URL
    @Environment(\.dismiss) private var dismiss
    @Environment(\.openWindow) private var openWindow
    @State private var message = ""
    var body: some View {
        let m = machines[runner.id]
        Group {
            if let vm = runner.vm { OwnScreen(vm: vm, retina: m?.retina ?? false).overlay { if runner.state == .paused { Color.black.opacity(0.5); Image(systemName: "pause.fill").font(.system(size: 64)).foregroundStyle(.white) } } }
            else {
                VStack(spacing: 14) {
                    Text("💿").font(.system(size: 56)); Text(m?.name ?? "This machine was deleted.").font(.title2.weight(.semibold))
                    if case .failed(let e) = runner.state { Text(e).foregroundStyle(.orange).multilineTextAlignment(.center).frame(maxWidth: 460) }
                    if m != nil { Button("Start ▶") { runner.start(shared: shared) }.buttonStyle(.borderedProminent).controlSize(.large) }
                }.frame(maxWidth: .infinity, maxHeight: .infinity)
            }
        }
        .frame(minWidth: 640, minHeight: 400).background(.black).preferredColorScheme(.dark)
        .navigationTitle(m?.name ?? "Machine")
        .overlay(alignment: .bottom) { if !message.isEmpty { Text(message).font(.callout).padding(.horizontal, 16).padding(.vertical, 10).background(.regularMaterial, in: Capsule()).padding(.bottom, 24).allowsHitTesting(false) } }
        .task(id: runner.note) { message = runner.note; if !message.isEmpty { try? await Task.sleep(for: .seconds(6)); if !Task.isCancelled { message = ""; runner.note = "" } } }
        .onChange(of: runner.state) { if runner.state == .stopped { dismiss() } }
        .onAppear { if runner.state == .off { dismiss() } }     // a window macOS opened again from the last time
        .toolbar {
            if runner.vm != nil {
                Button { runner.state == .paused ? runner.resume() : runner.pause() } label: { Image(systemName: runner.state == .paused ? "play.fill" : "pause.fill") }.help(runner.state == .paused ? "Resume" : "Pause").accessibilityLabel(runner.state == .paused ? "Resume" : "Pause")
                Menu {
                    Button("Insert an Image…") { Choose.image("Choose an image to put into the machine.") { runner.setDisc($0) } }
                    Button(m?.disc.map { "Eject \($0.name)" } ?? "Eject") { runner.setDisc(nil) }.disabled(m?.disc == nil)
                } label: { Image(systemName: "opticaldisc") }.help("Installer disc").accessibilityLabel("Installer disc")
                Button { openWindow(id: "terminal", value: TerminalWindow.Target.machine(runner.id)) } label: { Image(systemName: "terminal") }.help("Text console").accessibilityLabel("Text console")
                Menu {
                    Button("Shut Down") { runner.requestStop() }
                    Button("Power Off") { runner.powerOff() }
                } label: { Image(systemName: "power") }.help("Shut down").accessibilityLabel("Shut down")
            }
        }
    }
}

private struct OwnScreen: NSViewRepresentable {
    let vm: VZVirtualMachine
    let retina: Bool
    func makeNSView(context: Context) -> ScreenView {
        let v = ScreenView(); v.capturesSystemKeys = false
        v.automaticallyReconfiguresDisplay = retina; v.followsPoints = !retina; v.machine = vm
        if !retina { DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) { [weak v] in v?.followSize() } }
        return v
    }
    func updateNSView(_ v: ScreenView, context: Context) { v.machine = vm }
}
