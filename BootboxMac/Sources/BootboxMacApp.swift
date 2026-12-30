import SwiftUI
import Virtualization

@main
struct BootboxMacApp: App {
    @StateObject private var machine = Machine()
    var body: some Scene {
        Window("Bootbox", id: "main") {
            ContentView(machine: machine).frame(minWidth: 800, minHeight: 520)
        }
        .commands {
            CommandMenu("System") {
                Button("Shut Down") { machine.requestStop() }.disabled(machine.vm == nil)
                Button("Power Off") { machine.powerOff() }.disabled(machine.vm == nil)
                Divider()
                Button("Show Shared Folder") { NSWorkspace.shared.open(machine.shared) }
            }
        }
    }
}

struct MachineView: NSViewRepresentable {
    let vm: VZVirtualMachine
    let resizes: Bool   // Android keeps the size it started with; the picture is scaled
    func makeNSView(context: Context) -> VZVirtualMachineView {
        let v = VZVirtualMachineView()
        v.capturesSystemKeys = false
        v.automaticallyReconfiguresDisplay = resizes
        v.virtualMachine = vm
        DispatchQueue.main.async { v.window?.makeFirstResponder(v) }
        return v
    }
    func updateNSView(_ v: VZVirtualMachineView, context: Context) { if v.virtualMachine !== vm { v.virtualMachine = vm } }
}

/// Android's screen with its buttons; app packages can be dropped on it.
struct AndroidScreen: View {
    @ObservedObject var machine: Machine
    let vm: VZVirtualMachine
    @State private var zoom = false
    var body: some View {
        HStack(spacing: 0) {
            if zoom {
                ScrollView([.horizontal, .vertical]) {
                    MachineView(vm: vm, resizes: false)
                        .frame(width: machine.control.rotation % 2 == 0 ? 1600 : 1000, height: machine.control.rotation % 2 == 0 ? 1000 : 1600)
                }
            } else { MachineView(vm: vm, resizes: false) }
            AndroidToolbar(machine: machine, control: machine.control, zoom: $zoom)
        }
        .dropDestination(for: URL.self) { urls, _ in
            let apks = urls.filter { $0.pathExtension.lowercased() == "apk" }
            apks.forEach { machine.control.install($0, shared: machine.shared) }
            return !apks.isEmpty
        }
    }
}

struct ContentView: View {
    @ObservedObject var machine: Machine
    var body: some View {
        GeometryReader { g in
            if let vm = machine.vm {
                if machine.guest == .android { AndroidScreen(machine: machine, vm: vm) } else { MachineView(vm: vm, resizes: true) }
            } else { menu(size: g.size) }
        }
        .background(Color(red: 0.02, green: 0.04, blue: 0.09))
    }

    private func menu(size: CGSize) -> some View {
        VStack(spacing: 16) {
            Text("Bootbox UEFI  Boot Manager").font(.system(.title3, design: .monospaced).bold())
            ForEach(Guest.allCases) { g in
                Button { machine.guest = g } label: {
                    HStack(spacing: 14) {
                        Text(g.icon).font(.largeTitle)
                        VStack(alignment: .leading) {
                            Text(g.title).font(.system(.headline, design: .monospaced))
                            Text(machine.installed(g) ? g.detail : "not installed yet")
                                .font(.system(.callout, design: .monospaced)).foregroundStyle(.secondary)
                        }
                        Spacer()
                    }
                    .padding(14).frame(width: 560).contentShape(Rectangle())
                    .overlay(RoundedRectangle(cornerRadius: 8).stroke(machine.guest == g ? .blue : .gray.opacity(0.3)))
                }
                .buttonStyle(.plain)
            }
            Text("\(Machine.cores) cores · \(Machine.memory >> 30) GB")
                .font(.system(.callout, design: .monospaced)).foregroundStyle(.secondary)
            Button("Boot ▶") { machine.start(display: size) }
                .buttonStyle(.borderedProminent).controlSize(.large).keyboardShortcut(.defaultAction)
                .disabled(machine.state == .missing)
            Text(message).font(.callout).foregroundStyle(.secondary).multilineTextAlignment(.center)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
        .onAppear {
            #if DEBUG
            if let g = ProcessInfo.processInfo.environment["BOOTBOX_GUEST"].flatMap(Guest.init) { machine.guest = g }
            #endif
            machine.refresh()
            if CommandLine.arguments.contains("--boot"), machine.state == .ready { machine.start(display: size) }
            #if DEBUG
            machine.runScript()
            #endif
        }
    }

    private var message: String {
        switch machine.state {
        case .missing: return "This system is not installed yet."
        case .failed(let e): return e
        case .stopped: return "The system was shut down."
        default: return ""
        }
    }
}
