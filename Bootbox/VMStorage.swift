import Foundation

/// Single source of truth for where VM resources (ISOs, disks, snapshots) live,
/// shared by the app, the URL-scheme handlers, the loopback server, and the
/// FileProvider extension. Fixes the prior split where imports landed in the
/// App Group container but the emulator only looked in <Documents>/ISOs.
enum VMStorage {
    static let appGroupID = "group.com.euleryu.bootbox"

    /// App Group container (shared with the FileProvider extension). Falls back
    /// to Documents if the group is unavailable.
    static func container() -> URL {
        FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: appGroupID)
            ?? FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
    }

    /// Where imported ISOs/files live (visible to Files via the FileProvider ext).
    static func importsDir() -> URL {
        let d = container().appendingPathComponent("MiniOSImports", isDirectory: true)
        try? FileManager.default.createDirectory(at: d, withIntermediateDirectories: true)
        return d
    }

    /// Files exchanged with the guests: Files app > Bootbox > Shared (vendor/qemu/fileshare.js keeps it in
    /// step with the running system).
    static func sharedDir() -> URL {
        let d = importsDir().appendingPathComponent("Shared", isDirectory: true)
        try? FileManager.default.createDirectory(at: d, withIntermediateDirectories: true)
        return d
    }

    /// A path inside the Shared folder. The name can come from a guest: nothing hidden, nothing outside.
    static func sharedURL(_ rel: String) -> URL? {
        let parts = rel.split(separator: "/", omittingEmptySubsequences: false)
        guard !parts.isEmpty, parts.count <= 24, !rel.contains("\0"),
              !parts.contains(where: { $0.isEmpty || $0.hasPrefix(".") || $0.utf8.count > 250 }) else { return nil }
        let base = sharedDir().resolvingSymlinksInPath(), root = base.path
        let u = base.appendingPathComponent(rel)
        // no link on the way may lead out of the folder (folders that don't exist yet cannot be links)
        var dir = u.deletingLastPathComponent()
        while dir.path.count > root.count, !FileManager.default.fileExists(atPath: dir.path) { dir.deleteLastPathComponent() }
        let parent = dir.resolvingSymlinksInPath().path
        guard parent == root || parent.hasPrefix(root + "/") else { return nil }
        if (try? u.resourceValues(forKeys: [.isSymbolicLinkKey]))?.isSymbolicLink == true { return nil }
        return u
    }

    /// Every file in the Shared folder: relative path, size, change time (ms).
    static func listShared(limit: Int = 5000) -> [[String: Any]] {
        let keys: [URLResourceKey] = [.isRegularFileKey, .fileSizeKey, .contentModificationDateKey]
        let root = sharedDir().resolvingSymlinksInPath()
        guard let e = FileManager.default.enumerator(at: root, includingPropertiesForKeys: keys, options: [.skipsHiddenFiles]) else { return [] }
        var out: [[String: Any]] = []
        for case let u as URL in e {
            guard let v = try? u.resourceValues(forKeys: Set(keys)), v.isRegularFile == true,
                  !u.lastPathComponent.hasSuffix(".part") else { continue }
            let path = u.resolvingSymlinksInPath().path
            guard path.hasPrefix(root.path + "/") else { continue }
            out.append(["p": String(path.dropFirst(root.path.count + 1)), "s": v.fileSize ?? 0,
                        "m": Int((v.contentModificationDate?.timeIntervalSince1970 ?? 0) * 1000)])
            if out.count >= limit { break }
        }
        return out
    }

    /// Legacy/in-app ISO drop location.
    static func docsISOsDir() -> URL {
        let d = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
            .appendingPathComponent("ISOs", isDirectory: true)
        try? FileManager.default.createDirectory(at: d, withIntermediateDirectories: true)
        return d
    }

    /// Persisted VM state snapshots (per-guest .state.gz written at runtime).
    static func snapshotsDir() -> URL {
        let d = container().appendingPathComponent("MiniOSSnapshots", isDirectory: true)
        try? FileManager.default.createDirectory(at: d, withIntermediateDirectories: true)
        return d
    }

    /// Resolve a VM resource by filename across every location, in priority order:
    /// imported (App Group) → Documents/ISOs → snapshots → bundled web/iso.
    static func resolve(_ name: String, bundleSubdir: String? = "web/iso") -> URL? {
        let fm = FileManager.default
        for c in [importsDir().appendingPathComponent(name),
                  docsISOsDir().appendingPathComponent(name),
                  snapshotsDir().appendingPathComponent(name)] where fm.fileExists(atPath: c.path) {
            return c
        }
        if let sub = bundleSubdir,
           let b = Bundle.main.url(forResource: name, withExtension: nil, subdirectory: sub) { return b }
        return nil
    }

    /// All importable/bootable resources (for the distro picker / boot menu).
    static func listImports() -> [String] {
        ((try? FileManager.default.contentsOfDirectory(atPath: importsDir().path)) ?? [])
            .filter { !$0.hasPrefix(".") }.sorted()
    }

    /// Delete stale `*.part` temp files (interrupted decompresses) so the Files app isn't
    /// cluttered with half-written images. Safe to call at launch — no decompress is in
    /// flight then (the gunzip is only kicked off later from the boot menu).
    static func cleanupStale() {
        if let e = FileManager.default.enumerator(at: sharedDir(), includingPropertiesForKeys: nil) {   // copies cut short
            for case let u as URL in e where u.lastPathComponent.hasPrefix(".") && u.lastPathComponent.hasSuffix(".part") {
                try? FileManager.default.removeItem(at: u)
            }
        }
        let dir = importsDir()
        for n in (try? FileManager.default.contentsOfDirectory(atPath: dir.path)) ?? []
            where n.hasSuffix(".part") || supersededPacks.contains(n) {
            try? FileManager.default.removeItem(at: dir.appendingPathComponent(n))
        }
    }

    /// Downloaded guest packs that a newer, differently-named pack replaced. Nothing references
    /// them any more, so they are only dead weight in the imports folder (~1 GB each).
    private static let supersededPacks: Set<String> = [
        "qemu-android64-warm-2163449947.data.gz",   // Android v3, single-core (build 82-83) → v4 quad-core
        "qemu-android64-warm-2163449947.data",
        "qemu-desktop7-rootfs-711887616.data.gz",   // desktop v7 (twm) → v8 openbox (build 93)
        "qemu-desktop7-rootfs-711887616.data",      //   expanded form (lazy packs, build 87+)
        "qemu-desktop8-rootfs-693375940.data.gz",   // desktop v8 → v9 (build 95)
        "qemu-desktop8-rootfs-693375940.data",
        "qemu-desktop9-rootfs-1300120755.data.gz",  // desktop v9 (its X server never started) → 9b (build 96)
        "qemu-desktop9-rootfs-1300120755.data",
        "qemu-desktop9b-rootfs-1301136108.data.gz", // desktop 9b → v10 (bash terminal, WebKit browser)
        "qemu-desktop9b-rootfs-1301136108.data",
        "qemu-desktop10-rootfs-1262146190.data.gz", // desktop v10 → v11 (CPU-Z driver dialog answered)
        "qemu-desktop10-rootfs-1262146190.data",
        "qemu-desktop11-rootfs-1262582457.data.gz", // desktop v11 → v12 (benchmarks hub, apps, prewarmed browser)
        "qemu-desktop11-rootfs-1262582457.data",
        "qemu-desktop12-rootfs-1276181587.data.gz", // desktop v12 → v13 (faster browser: one web process, mimalloc, ad blocker)
        "qemu-desktop12-rootfs-1276181587.data",
        "qemu-desktop13-rootfs-1276560295.data.gz", // desktop v13 → v14 (Web opens in the native browser)
        "qemu-desktop13-rootfs-1276560295.data",
        "qemu-desktop14-rootfs-1276560403.data.gz", // desktop v14 → v15 (Run all benchmarks, glmark2 from the hub)
        "qemu-desktop14-rootfs-1276560403.data",
        "qemu-desktop15-rootfs-1277329886.data.gz", // desktop v15 → v16 (browser close quits, first page draws, lighter hub, GPU warm-up)
        "qemu-desktop15-rootfs-1277329886.data",
        "qemu-desktop16-rootfs-1276163988.data.gz", // desktop v16 → v17 (font caches valid at boot, benchmarks hold the browser pre-start, terminal prompt)
        "qemu-desktop16-rootfs-1276163988.data",
        "qemu-desktop17-rootfs-1277919982.data.gz", // desktop v17 → v19 (Bootbox GPU bridge driver, privileged container)
        "qemu-desktop17-rootfs-1277919982.data",
        "qemu-desktop19-rootfs-1257421745.data.gz", // desktop v19 → v20 (direct present)
        "qemu-desktop19-rootfs-1257421745.data",
        "qemu-desktop20-rootfs-1259031413.data.gz", // desktop v20 → v21 (direct display)
        "qemu-desktop20-rootfs-1259031413.data",
        "qemu-desktop21-rootfs-1216733120.data.gz", // desktop v21/v22 → v23 (GPU driver without per-frame waits)
        "qemu-desktop21-rootfs-1216733120.data",
        "qemu-desktop22-rootfs-1216733120.data.gz",
        "qemu-desktop22-rootfs-1216733120.data",
        "qemu-desktop23-rootfs-1232902080.data.gz", // desktop v23 → v24 (GPU driver reuses buffer memory)
        "qemu-desktop23-rootfs-1232902080.data",
        "qemu-desktop24-rootfs-1232902080.data.gz", // desktop v24/v25 → v26 (GPU driver: textures in vertex shaders)
        "qemu-desktop24-rootfs-1232902080.data",
        "qemu-desktop25-rootfs-1232902080.data.gz",
        "qemu-desktop25-rootfs-1232902080.data",
        "qemu-desktop26-rootfs-1232902080.data.gz", // desktop v26/v27 → v28 (GPU driver: several frames in flight)
        "qemu-desktop26-rootfs-1232902080.data",
        "qemu-desktop27-rootfs-1232902080.data.gz",
        "qemu-desktop27-rootfs-1232902080.data",
        "qemu-desktop28-rootfs-1249075136.data.gz", // desktop v28 → v29 (faster guest kernel)
        "qemu-desktop28-rootfs-1249075136.data",
        "qemu-desktop29-rootfs-1249599488.data.gz", // desktop v29 → v30 (continues a started desktop)
        "qemu-desktop29-rootfs-1249599488.data",
        "qemu64-v5-rootfs-945742898.data.gz", // terminal v5 → v6 (faster guest kernel)
        "qemu64-v5-rootfs-945742898.data",
        "qemu-android64-warm4-2038076444.data.gz",  // Android v4 → v5 (build 93)
        "qemu-android64-warm4-2038076444.data",
        "qemu-android64-warm5-2161126625.data.gz",  // Android v5 → v6 (build 95)
        "qemu-android64-warm5-2161126625.data",
        "qemu-android64-warm6-2141954248.data.gz",  // Android v6 → v7 (GPU bridge, Pixel-style launcher)
        "qemu-android64-warm6-2141954248.data",
        "qemu-android64-warm7-2542215631.data.gz",  // Android v7 → v8 (GPU direct present, quicker UI)
        "qemu-android64-warm7-2542215631.data",
        "qemu-android64-warm8-2535969139.data.gz",  // Android v8 → v9 (GPU driver thread-safety: no idle drain)
        "qemu-android64-warm8-2535969139.data",
        "qemu-android64-warm9-2538335184.data.gz",  // Android v9 (x86-64) → v10 (ARM64: runs ARM apps)
        "qemu-android64-warm9-2538335184.data",
        "qemu-android64-arm10-2195540803.data.gz",  // Android v10 → v11 (zygote recovers, 60 Hz display)
        "qemu-android64-arm10-2195540803.data",
        "qemu-android64-arm11-2201066306.data.gz",  // Android v11 → v12 (direct touch, button navigation)
        "qemu-android64-arm11-2201066306.data",
        "qemu-android64-arm12-2239371889.data.gz",  // Android v12 → v13 (zram, no KPTI)
        "qemu-android64-arm12-2239371889.data",
        "qemu-android64-arm13-2301600864.data.gz",  // Android v13 (black home screen) → v14
        "qemu-android64-arm13-2301600864.data",
        "qemu-android64-arm14-2305144440.data.gz",  // Android v14 → v15 (typing fixed, web browser)
        "qemu-android64-arm14-2305144440.data",
    ]
}
