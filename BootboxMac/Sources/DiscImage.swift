import Foundation

/// What an installer image or a disk image is for, read from the image itself: a virtual machine runs systems for the Mac's own
/// kind of processor (ARM64) only, and an image for another one would just show nothing.
struct DiscImage {
    var label = ""
    var arm = false, intel = false
    var windows = false

    /// Why the image cannot be used, if it cannot.
    var refusal: String? {
        guard intel, !arm else { return nil }
        return "This image is for PCs with Intel or AMD processors (x86-64). This Mac runs systems for ARM64: download the edition named “arm64” or “aarch64”."
    }
    var warning: String? {
        if windows { return "Windows has no drivers for the devices of Apple's virtual machines. Its installer may not get far." }
        return arm || intel ? nil : "No start program for ARM64 was found in this image. It will probably not start."
    }

    static func read(_ url: URL) throws -> DiscImage {
        let h = try FileHandle(forReadingFrom: url); defer { try? h.close() }
        func at(_ o: UInt64, _ n: Int) -> Data { (try? h.seek(toOffset: o)) != nil ? Data((try? h.read(upToCount: n)) ?? Data()) : Data() }
        let head = at(0, 1024)
        for (magic, kind) in [("QFI\u{fb}", "a QEMU disk (qcow2)"), ("KDMV", "a VMware disk (VMDK)"), ("PK\u{3}\u{4}", "a zip archive"), ("conectix", "a Virtual PC disk (VHD)"), ("vhdxfile", "a Hyper-V disk (VHDX)")]
        where head.starts(with: magic.unicodeScalars.map { UInt8($0.value) }) { throw unusable(kind) }
        if head.starts(with: [0xfd, 0x37, 0x7a]) || head.starts(with: [0x1f, 0x8b]) || head.starts(with: [0x28, 0xb5, 0x2f, 0xfd]) { throw InstallError("This file is compressed. Unpack it first and choose the image inside.") }
        if head.count > 68, head[64..<68] == Data([0x7f, 0x10, 0xda, 0xbe]) { throw unusable("a VirtualBox disk (VDI)") }

        var r = DiscImage()
        func look(in d: Data) {   // names as a FAT directory holds them
            if d.range(of: Data("BOOTAA64EFI".utf8)) != nil { r.arm = true }
            if d.range(of: Data("BOOTX64 EFI".utf8)) != nil { r.intel = true }
        }
        // ISO 9660: the label, the files in EFI/BOOT, and the small start disks for UEFI
        for s in 16..<32 as Range<UInt64> {
            let d = at(s * 2048, 2048)
            guard d.count == 2048, d[1..<6] == Data("CD001".utf8), d[0] != 255 else { break }
            if d[0] == 1 {
                r.label = String(decoding: d[40..<72], as: UTF8.self).trimmingCharacters(in: .whitespacesAndNewlines.union(.init(charactersIn: "\0")))
                func list(_ dir: Data) -> [(String, Data)] {
                    guard dir.count >= 14 else { return [] }
                    let e = at(UInt64(dir.le32(2)) * 2048, min(Int(dir.le32(10)), 1 << 20)); var o = 0, l: [(String, Data)] = []
                    while o < e.count {
                        let n = Int(e[o]); if n == 0 { o = (o / 2048 + 1) * 2048; continue }
                        guard n >= 34, o + n <= e.count, 33 + Int(e[o + 32]) <= n else { break }
                        l.append((String(decoding: e[(o + 33)..<(o + 33 + Int(e[o + 32]))], as: UTF8.self).uppercased(), Data(e[o..<(o + n)]))); o += n
                    }
                    return l
                }
                let root = list(Data(d[156..<190]))
                if let efi = root.first(where: { $0.0 == "EFI" }), let boot = list(efi.1).first(where: { $0.0 == "BOOT" }) {
                    for (n, _) in list(boot.1) { if n.hasPrefix("BOOTAA64") { r.arm = true }; if n.hasPrefix("BOOTX64") { r.intel = true } }
                }
            } else if d[0] == 0, d[7..<30] == Data("EL TORITO SPECIFICATION".utf8) {
                let c = at(UInt64(d.le32(0x47)) * 2048, 2048)
                for o in stride(from: 32, to: c.count - 31, by: 32) where c[o] == 0x88 { look(in: at(UInt64(c.le32(o + 8)) * 2048, 12 << 20)) }
            }
        }
        r.windows = r.label.hasPrefix("CCCOMA") || r.label.hasPrefix("CPBA") || r.label.hasPrefix("ESD-ISO")
        // A disk or USB stick image: its EFI partition
        if !r.arm, !r.intel, at(512, 8) == Data("EFI PART".utf8) {
            let t = at(1024, 128 * 128), efi = Data([0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11, 0xba, 0x4b, 0x00, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b])
            for o in stride(from: 0, to: t.count - 127, by: 128) where t[o..<(o + 16)] == efi { look(in: at(UInt64(t.le32(o + 32)) * 512, 40 << 20)) }
        }
        return r
    }
    private static func unusable(_ kind: String) -> InstallError { InstallError("This is \(kind). Bootbox takes installer images (.iso) and plain disk images (.img, .raw).") }
}

private extension Data {
    func le32(_ o: Int) -> UInt32 {
        let i = startIndex + o; guard i + 4 <= endIndex else { return 0 }
        return UInt32(self[i]) | UInt32(self[i + 1]) << 8 | UInt32(self[i + 2]) << 16 | UInt32(self[i + 3]) << 24
    }
}
