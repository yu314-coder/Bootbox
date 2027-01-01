import Foundation
import Virtualization

/// Takes the connections of the guest's programs to the GPU (guest/gpu, gpu/host.m) and hands them to the renderer.
final class GpuLine: NSObject, VZVirtioSocketListenerDelegate {
    /// False when the Mac has no OpenGL 4.1; nothing listens then, and the guest draws on its processor cores.
    private(set) var available = false
    private let listener = VZVirtioSocketListener()

    /// Before the machine is made: its screen depends on the answer.
    func start() {
        #if DEBUG
        if ProcessInfo.processInfo.environment["BOOTBOX_SOFTWARE"] != nil { available = false; return }
        #endif
        available = gpu_start()
    }
    func listen(on vm: VZVirtualMachine) {
        guard available, let d = vm.socketDevices.first as? VZVirtioSocketDevice else { return }
        listener.delegate = self
        d.setSocketListener(listener, forPort: 7002)
    }
    /// What draws, in words.
    var name: String { available ? gpu_name().components(separatedBy: ",")[0] : "the processor cores (this Mac offers no OpenGL 4.1)" }
    func listener(_ l: VZVirtioSocketListener, shouldAcceptNewConnection c: VZVirtioSocketConnection, from d: VZVirtioSocketDevice) -> Bool {
        gpu_accept(dup(c.fileDescriptor))
        return true
    }
}
