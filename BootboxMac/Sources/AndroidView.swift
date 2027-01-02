import SwiftUI
import Virtualization

/// Android knows fingers, not wheels: scrolling becomes a finger that follows it and lifts at the end.
///
/// The finger moves once per picture of the display. A trackpad's movement is passed on as it is; a mouse wheel's comes in
/// steps, which the finger covers in a short glide.
@MainActor
final class ScrollFinger: NSObject {
    private weak var view: NSView?
    private let touch: (NSEvent.EventType, NSPoint) -> Void
    private var start = NSPoint.zero, at = NSPoint.zero, goal = NSPoint.zero      // in the window
    private var down = false, ending = false, stepwise = false
    private var last = 0.0, heard = 0.0
    private var link: CADisplayLink?
    /// How far a finger moves before Android takes it for scrolling, in points of the view: the first step covers it, or each
    /// scroll would begin with a dead stretch.
    var slop: CGFloat = 9

    init(_ v: NSView, touch: @escaping (NSEvent.EventType, NSPoint) -> Void) { view = v; self.touch = touch }

    func scroll(_ e: NSEvent) {
        guard let v = view, e.momentumPhase.isEmpty else { return }      // Android has its own momentum
        let unit: CGFloat = e.hasPreciseScrollingDeltas ? 1 : 30
        let dx = e.scrollingDeltaX * unit, dy = -e.scrollingDeltaY * unit
        heard = CACurrentMediaTime(); stepwise = e.phase.isEmpty
        if dx != 0 || dy != 0 {
            if !down {
                start = e.window === v.window ? e.locationInWindow : v.window.map { $0.convertPoint(fromScreen: NSEvent.mouseLocation) } ?? .zero
                if !inside(start) { start = v.convert(NSPoint(x: v.bounds.midX, y: v.bounds.midY), to: nil) }
                press(dx, dy)
            }
            goal.x += dx; goal.y += dy; ending = false
        }
        if e.phase.contains(.ended) || e.phase.contains(.cancelled) { ending = true }
        if down, link == nil {
            last = heard
            link = v.displayLink(target: self, selector: #selector(step)); link?.add(to: .main, forMode: .common)
        }
    }

    private func press(_ dx: CGFloat, _ dy: CGFloat) {
        touch(.leftMouseDown, start); down = true
        at = start
        if abs(dx) > abs(dy) { at.x += dx < 0 ? -slop : slop } else { at.y += dy < 0 ? -slop : slop }
        goal = at
    }

    private func inside(_ p: NSPoint) -> Bool { view.map { $0.bounds.insetBy(dx: 2, dy: 2).contains($0.convert(p, from: nil)) } ?? false }

    @objc private func step() {
        guard down, view?.window != nil else { return stop() }
        let now = CACurrentMediaTime(), left = NSPoint(x: goal.x - at.x, y: goal.y - at.y)
        let part = stepwise && abs(left.x) + abs(left.y) > 1 ? 1 - exp(-(now - last) / 0.045) : 1
        last = now
        if left != .zero {
            let to = NSPoint(x: at.x + left.x * part, y: at.y + left.y * part)
            if inside(to) { at = to; touch(.leftMouseDragged, at) }
            else {                                                       // at the edge: put the finger down again
                touch(.leftMouseUp, at); let rest = NSPoint(x: goal.x - at.x, y: goal.y - at.y)
                press(rest.x, rest.y); goal.x += rest.x; goal.y += rest.y
                if !inside(goal) { goal = at }                           // one event longer than the whole screen
            }
        }
        let quiet = now - heard
        if left == .zero || ending, ending || quiet > (stepwise ? 0.12 : 1) { stop() }
    }

    private func stop() {
        link?.invalidate(); link = nil
        if down { touch(.leftMouseUp, at); down = false }
        ending = false
    }
}

/// Android's screen in its own proportions, in the middle of the room there is. It can be enlarged, by a pinch on the trackpad
/// too; the part in view then follows the pointer to the edges.
final class AndroidZoom: NSView {
    let screen: ScreenView
    var shape = CGSize(width: 16, height: 10) { didSet { if shape != oldValue { needsLayout = true } } }
    var onZoom: ((CGFloat) -> Void)?
    private(set) var zoom: CGFloat = 1
    private var corner = NSPoint.zero        // of the view, in the enlarged screen
    private var link: CADisplayLink?, last = 0.0
    static let most: CGFloat = 4

    init(_ s: ScreenView) {
        screen = s
        super.init(frame: .zero)
        clipsToBounds = true; addSubview(s)
        s.onMagnify = { [weak self] e in self?.pinch(e) }
    }
    required init?(coder: NSCoder) { nil }

    /// The screen's size without enlargement, and with it.
    private var fitted: NSSize {
        let k = min(bounds.width / max(shape.width, 1), bounds.height / max(shape.height, 1))
        return NSSize(width: shape.width * k, height: shape.height * k)
    }
    private var full: NSSize { NSSize(width: fitted.width * zoom, height: fitted.height * zoom) }

    override func layout() { super.layout(); place() }
    override func setFrameSize(_ s: NSSize) { super.setFrameSize(s); place() }

    private func place() {
        guard bounds.width > 1, bounds.height > 1 else { return }
        let f = full
        corner.x = min(max(corner.x, 0), max(0, f.width - bounds.width)); corner.y = min(max(corner.y, 0), max(0, f.height - bounds.height))
        let r = NSRect(x: f.width < bounds.width ? (bounds.width - f.width) / 2 : -corner.x,
                       y: f.height < bounds.height ? (bounds.height - f.height) / 2 : -corner.y, width: f.width, height: f.height)
        if screen.frame != r { screen.frame = r }
        screen.finger.slop = 9 * f.width / max(1, shape.width / 2)       // Android's 8 dp, at two pixels each
    }

    /// Enlarges around a point of this view, which stays where it is.
    func set(_ z: CGFloat, around p: NSPoint? = nil) {
        let z = min(max(z, 1), Self.most), p = p ?? NSPoint(x: bounds.midX, y: bounds.midY)
        guard z != zoom else { return }
        let old = screen.frame, k = z / zoom
        zoom = z
        corner = NSPoint(x: (p.x - old.minX) * k - p.x, y: (p.y - old.minY) * k - p.y)
        place()
        if z == 1 { rest() }
    }

    private func pinch(_ e: NSEvent) {
        var z = zoom * (1 + e.magnification)
        if e.phase.contains(.ended), z < 1.08 { z = 1 }
        set(z, around: convert(e.locationInWindow, from: nil)); onZoom?(zoom)
    }

    // The pointer at an edge moves the part in view.
    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        trackingAreas.forEach(removeTrackingArea)
        addTrackingArea(NSTrackingArea(rect: .zero, options: [.mouseMoved, .mouseEnteredAndExited, .activeInKeyWindow, .inVisibleRect], owner: self))
    }
    override func mouseMoved(with e: NSEvent) {
        guard zoom > 1, link == nil, push(convert(e.locationInWindow, from: nil)) != .zero else { return }
        last = CACurrentMediaTime()
        link = displayLink(target: self, selector: #selector(step)); link?.add(to: .main, forMode: .common)
    }
    override func mouseExited(with e: NSEvent) { rest() }
    override func viewWillMove(toWindow w: NSWindow?) { super.viewWillMove(toWindow: w); if w == nil { rest() } }

    /// How hard the pointer pushes at the edges, -1 to 1 each way.
    private func push(_ p: NSPoint) -> NSPoint {
        func one(_ v: CGFloat, _ length: CGFloat) -> CGFloat {
            let edge = min(56, length / 5)
            return v < edge ? max(-1, (v - edge) / edge) : v > length - edge ? min(1, (v - length + edge) / edge) : 0
        }
        guard bounds.contains(p) else { return .zero }
        let f = full
        return NSPoint(x: f.width > bounds.width ? one(p.x, bounds.width) : 0, y: f.height > bounds.height ? one(p.y, bounds.height) : 0)
    }
    @objc private func step() {
        guard let w = window, zoom > 1 else { return rest() }
        let now = CACurrentMediaTime(), dt = min(now - last, 0.05); last = now
        guard NSEvent.pressedMouseButtons == 0 else { return }            // not under a finger
        let p = push(convert(w.mouseLocationOutsideOfEventStream, from: nil)), before = corner
        corner.x += p.x * 1100 * dt; corner.y += p.y * 1100 * dt
        place()
        if p == .zero || corner == before { rest() }
    }
    private func rest() { link?.invalidate(); link = nil }
}

struct AndroidMachineView: NSViewRepresentable {
    let vm: VZVirtualMachine
    let onDrop: ([URL]) -> Bool
    let shape: CGSize
    let turn: Int
    @Binding var zoom: CGFloat
    func makeNSView(context: Context) -> AndroidZoom {
        let v = ScreenView(frame: NSRect(x: 0, y: 0, width: 640, height: 400))
        let g = GpuView(frame: v.bounds); g.autoresizingMask = [.width, .height]; v.addSubview(g)
        v.onDrop = onDrop
        v.capturesSystemKeys = false
        v.scrollsByTouch = true
        v.automaticallyReconfiguresDisplay = false   // Android keeps the size it started with; the picture is scaled
        v.machine = vm
        return AndroidZoom(v)
    }
    func updateNSView(_ z: AndroidZoom, context: Context) {
        z.shape = shape
        z.onZoom = { zoom = $0 }
        z.set(zoom)
        z.screen.machine = vm
        z.screen.subviews.compactMap { $0 as? GpuView }.forEach { if $0.turn != Int32(turn) { $0.turn = Int32(turn) } }
    }
}
