import SwiftUI
import WebKit
import UniformTypeIdentifiers

/// Native drag-and-drop: drag an ISO / disk / file from Files (or any app) onto
/// Bootbox to import it. Must be native — WKWebView does NOT surface dragged
/// .iso/.img files to the page's HTML5 drop events.
final class WebDropDelegate: NSObject, UIDropInteractionDelegate {
    static var retained: WebDropDelegate?   // single-window app: keep the delegate alive

    func dropInteraction(_ i: UIDropInteraction, canHandle session: UIDropSession) -> Bool {
        session.hasItemsConforming(toTypeIdentifiers: [UTType.data.identifier])
    }
    func dropInteraction(_ i: UIDropInteraction, sessionDidUpdate session: UIDropSession) -> UIDropProposal {
        UIDropProposal(operation: .copy)   // REQUIRED — drops fail silently without it
    }
    func dropInteraction(_ i: UIDropInteraction, performDrop session: UIDropSession) {
        for item in session.items {
            item.itemProvider.loadFileRepresentation(forTypeIdentifier: UTType.data.identifier) { url, _ in
                guard let url else { return }
                _ = ImportManager.handle(url: url)
            }
        }
    }
}

/// Hosts the WKWebView and captures the HARDWARE keyboard for the in-page v86
/// emulator. The capture must live on a UIViewController via `UIKeyCommand`, NOT
/// on the WKWebView: physical keys are consumed by WebKit's private WKContentView
/// (first responder) before they reach a WKWebView subclass's `pressesBegan`, so
/// that approach receives nothing. `UIKeyCommand`s registered on an ancestor
/// responder, with `wantsPriorityOverSystemBehavior`, fire even while WebKit holds
/// focus — so a Magic Keyboard types into the guest. Each key is forwarded to
/// `window.__emuKey`, which feeds v86's keyboard.
final class KeyCaptureViewController: UIViewController {
    private(set) var webView: WKWebView
    init(webView: WKWebView) { self.webView = webView; super.init(nibName: nil, bundle: nil) }
    required init?(coder: NSCoder) { fatalError("not used") }

    // The web view sits in a plain container so it can be swapped for a fresh one (replaceWebView).
    override func loadView() {
        let container = UIView()
        container.backgroundColor = .black
        view = container
        attach(webView)
    }

    private func attach(_ wv: WKWebView) {
        wv.frame = view.bounds
        wv.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        view.addSubview(wv)
    }

    /// The page's process died: say so and stop, instead of silently starting over. "Restart" loads
    /// a fresh web view (back to the boot menu).
    private var diedView: UIView?
    func showPageDied(_ why: String, restart: @escaping () -> Void) {
        diedView?.removeFromSuperview()
        let v = UIView(frame: view.bounds)
        v.autoresizingMask = [.flexibleWidth, .flexibleHeight]
        v.backgroundColor = UIColor(red: 0.05, green: 0.06, blue: 0.09, alpha: 1)
        let title = UILabel(), body = UILabel(), button = UIButton(type: .system)
        title.text = "The emulator stopped"
        title.font = .boldSystemFont(ofSize: 24); title.textColor = .white
        let system = UIDevice.current.userInterfaceIdiom == .pad ? "iPadOS" : "iOS"
        body.text = "\(system) ended the emulator page: \(why). The guest was not saved.\n\n" + GuestState.summary +
            "\n\nThe log is in Files › Bootbox › Logs › bootbox.log."
        GuestState.reset()
        body.font = .systemFont(ofSize: 16); body.textColor = UIColor(white: 0.8, alpha: 1)
        body.numberOfLines = 0; body.textAlignment = .center
        button.setTitle("Restart Bootbox", for: .normal)
        button.titleLabel?.font = .boldSystemFont(ofSize: 18)
        button.addAction(UIAction { [weak self] _ in
            self?.diedView?.removeFromSuperview(); self?.diedView = nil
            restart()
        }, for: .touchUpInside)
        let share = UIButton(type: .system)
        share.setTitle("Share Log…", for: .normal)
        share.titleLabel?.font = .systemFont(ofSize: 17)
        share.addAction(UIAction { [weak self, weak share] _ in
            guard let self, let share else { return }
            let sheet = UIActivityViewController(activityItems: [BootLog.url], applicationActivities: nil)
            sheet.popoverPresentationController?.sourceView = share   // (required on iPad)
            sheet.popoverPresentationController?.sourceRect = share.bounds
            self.present(sheet, animated: true)
        }, for: .touchUpInside)
        let stack = UIStackView(arrangedSubviews: [title, body, button, share])
        stack.axis = .vertical; stack.spacing = 18; stack.alignment = .center
        stack.translatesAutoresizingMaskIntoConstraints = false
        v.addSubview(stack)
        NSLayoutConstraint.activate([
            stack.centerXAnchor.constraint(equalTo: v.centerXAnchor),
            stack.centerYAnchor.constraint(equalTo: v.centerYAnchor),
            stack.widthAnchor.constraint(lessThanOrEqualTo: v.widthAnchor, constant: -48),
        ])
        view.addSubview(v)
        diedView = v
    }

    /// Drop the current web view (its WebContent process goes with it, and all of its memory) and
    /// show `fresh` instead.
    func replaceWebView(with fresh: WKWebView) {
        let old = webView
        old.configuration.userContentController.removeScriptMessageHandler(forName: "host")
        old.stopLoading()
        old.removeFromSuperview()
        webView = fresh
        attach(fresh)
        becomeFirstResponder()
    }
    override var canBecomeFirstResponder: Bool { true }

    override func viewDidAppear(_ animated: Bool) {
        super.viewDidAppear(animated)
        becomeFirstResponder()
        NotificationCenter.default.addObserver(self, selector: #selector(reassert),
            name: UIResponder.keyboardDidHideNotification, object: nil)
        NotificationCenter.default.addObserver(self, selector: #selector(reassert),
            name: UIApplication.didBecomeActiveNotification, object: nil)
    }
    @objc private func reassert() { becomeFirstResponder() }   // keep capturing after soft-kbd / backgrounding

    // MARK: - key commands (one action for every key we forward to the guest)
    /// Set by BrowserBridge while the full-screen native browser (ids "hb…") covers the guest: keys then go
    /// to the browser page / its address field instead of the guest behind it.
    static var suspended = false
    override var keyCommands: [UIKeyCommand]? { Self.suspended ? nil : Self.commands }

    private static let commands: [UIKeyCommand] = {
        var cmds: [UIKeyCommand] = []
        let sel = #selector(KeyCaptureViewController.onKey(_:))
        func add(_ input: String, _ flags: UIKeyModifierFlags) {
            let c = UIKeyCommand(input: input, modifierFlags: flags, action: sel)
            if #available(iOS 15.0, *) { c.wantsPriorityOverSystemBehavior = true }
            cmds.append(c)
        }
        let letters = "abcdefghijklmnopqrstuvwxyz"
        let others  = "1234567890-=[]\\;',./`"
        for ch in letters { let s = String(ch); add(s, []); add(s, .shift); add(s, .control); add(s, .alternate) }
        for ch in others  { let s = String(ch); add(s, []); add(s, .shift); add(s, .control) }
        add(" ", []); add(" ", .control)
        add("\r", []); add("\t", []); add("\u{8}", [])                 // Enter, Tab, Backspace
        for k in [UIKeyCommand.inputEscape, UIKeyCommand.inputUpArrow, UIKeyCommand.inputDownArrow,
                  UIKeyCommand.inputLeftArrow, UIKeyCommand.inputRightArrow] { add(k, []) }
        return cmds
    }()

    private static let shiftMap: [Character: Character] = [
        "1":"!","2":"@","3":"#","4":"$","5":"%","6":"^","7":"&","8":"*","9":"(","0":")",
        "-":"_","=":"+","[":"{","]":"}","\\":"|",";":":","'":"\"",",":"<",".":">","/":"?","`":"~",
    ]

    @objc private func onKey(_ cmd: UIKeyCommand) {
        let input = cmd.input ?? ""
        let flags = cmd.modifierFlags
        let ctrl = flags.contains(.control), alt = flags.contains(.alternate), shift = flags.contains(.shift)
        var keyName = "", ch = ""
        switch input {
        case "\r", "\n":                    keyName = "Enter"
        case "\t":                          keyName = "Tab"
        case "\u{8}", "\u{7f}":             keyName = "Backspace"
        case UIKeyCommand.inputEscape:      keyName = "Escape"
        case UIKeyCommand.inputUpArrow:     keyName = "ArrowUp"
        case UIKeyCommand.inputDownArrow:   keyName = "ArrowDown"
        case UIKeyCommand.inputLeftArrow:   keyName = "ArrowLeft"
        case UIKeyCommand.inputRightArrow:  keyName = "ArrowRight"
        default:
            guard let c = input.first, input.count == 1 else { return }
            let out: Character = shift ? (c.isLetter ? Character(c.uppercased()) : (Self.shiftMap[c] ?? c)) : c
            ch = String(out); keyName = ch
        }
        let info: [String: Any] = ["key": keyName, "char": ch, "ctrl": ctrl, "alt": alt, "shift": shift]
        guard let data = try? JSONSerialization.data(withJSONObject: info),
              let json = String(data: data, encoding: .utf8) else { return }
        webView.evaluateJavaScript("window.__emuKey&&window.__emuKey(\(json))", completionHandler: nil)
    }
}

/// SwiftUI wrapper that hosts the Bootbox runtime full-screen + native bridges.
struct HostView: View {
    var body: some View {
        WebHostView()
            .background(Color.black)
            // iPad: edge to edge. iPhone: stay out of the Dynamic Island / notch, the home indicator and
            // the landscape side insets (MiniOSApp paints those areas black).
            .ignoresSafeArea(edges: UIDevice.current.userInterfaceIdiom == .pad ? .all : [])
    }
}

struct WebHostView: UIViewControllerRepresentable {
    func makeCoordinator() -> BridgeRouter { BridgeRouter() }

    func makeUIViewController(context: Context) -> KeyCaptureViewController {
        let coordinator = context.coordinator
        MemoryProbe.shared.runIfNeeded()   // once per iOS version: how much memory a page may use
        let vc = KeyCaptureViewController(webView: Self.makeWebView(coordinator))
        coordinator.onFreshReload = { [weak vc] in
            guard let vc else { return }
            vc.replaceWebView(with: Self.makeWebView(coordinator))
        }
        coordinator.onPageDied = { [weak vc] why in
            vc?.showPageDied(why) { [weak vc] in vc?.replaceWebView(with: Self.makeWebView(coordinator)) }
        }
        return vc
    }

    /// A fully configured web view (bridges, schemes, gestures) loading the Bootbox runtime.
    static func makeWebView(_ coordinator: BridgeRouter) -> WKWebView {
        let controller = WKUserContentController()
        controller.add(coordinator, name: "host")

        let config = WKWebViewConfiguration()
        config.userContentController = controller
        config.setURLSchemeHandler(AppSchemeHandler(), forURLScheme: AppSchemeHandler.scheme)
        config.setURLSchemeHandler(ISOSchemeHandler(), forURLScheme: ISOSchemeHandler.scheme)
        config.allowsInlineMediaPlayback = true
        config.mediaTypesRequiringUserActionForPlayback = []
        config.applicationNameForUserAgent = "Bootbox-Host"
        config.suppressesIncrementalRendering = false
        config.defaultWebpagePreferences.allowsContentJavaScript = true
        // The emulator needs WebKit's JIT: never let the page land in a hardened, interpreter-only
        // "enhanced security" WebContent process (iPadOS 26.4+). This is the default; set explicitly.
        if #available(iOS 26.4, *) { config.defaultWebpagePreferences.securityRestrictionMode = .none }

        let webView = WKWebView(frame: .zero, configuration: config)
        if #available(iOS 16.4, *) { webView.isInspectable = true }
        webView.scrollView.isScrollEnabled = false
        webView.scrollView.bounces = false
        webView.scrollView.contentInsetAdjustmentBehavior = .never
        webView.backgroundColor = .black
        webView.isOpaque = false
        webView.allowsBackForwardNavigationGestures = false
        coordinator.webView = webView
        webView.navigationDelegate = coordinator

        // Trackpad / mouse two-finger scroll → guest terminal. scrollView.isScrollEnabled is off (so touch
        // reaches the emulator), which otherwise drops the Magic Keyboard's indirect scroll. maximumNumberOfTouches
        // = 0 makes this fire ONLY for indirect scroll (trackpad/mouse), never touchscreen — so touch input is
        // untouched. The handler bridges the delta to window.__trackpadScroll (run.js → xterm scrollback).
        let scrollPan = UIPanGestureRecognizer(target: coordinator, action: #selector(BridgeRouter.handleTrackpadScroll(_:)))
        scrollPan.maximumNumberOfTouches = 0
        scrollPan.cancelsTouchesInView = false
        scrollPan.delegate = coordinator
        if #available(iOS 13.4, *) { scrollPan.allowedScrollTypesMask = .all }
        webView.addGestureRecognizer(scrollPan)

        let dropper = WebDropDelegate(); WebDropDelegate.retained = dropper
        webView.addInteraction(UIDropInteraction(delegate: dropper))

        let query = coordinator.nextLoadQuery.map { "?" + $0 } ?? ""
        coordinator.nextLoadQuery = nil
        LocalServer.shared.start { base in
            DispatchQueue.main.async {
                if let base = base, let url = URL(string: "index.html" + query, relativeTo: base) {
                    webView.load(URLRequest(url: url))
                } else if let url = URL(string: AppSchemeHandler.indexURL) {
                    webView.load(URLRequest(url: url))
                } else {
                    webView.loadHTMLString("<h1 style='color:white;font-family:sans-serif'>Bootbox runtime not found.</h1>", baseURL: nil)
                }
            }
        }
        return webView
    }

    func updateUIViewController(_ uiViewController: KeyCaptureViewController, context: Context) {}
}
