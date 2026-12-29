import SwiftUI
import WebKit
import CoreAudioKit

@main
struct MD16CoachApp: App {
    var body: some Scene {
        WindowGroup {
            ContentView()
                .preferredColorScheme(.dark)
        }
    }
}

struct ContentView: View {
    @StateObject private var midi = CoreMIDIManager()
    @State private var showBlePicker = false

    var body: some View {
        VStack(spacing: 0) {
            HStack(spacing: 8) {
                Circle()
                    .fill(midi.isConnected ? Color.green : Color.pink)
                    .frame(width: 9, height: 9)
                Text(midi.statusText)
                    .font(.system(size: 11, weight: .bold, design: .monospaced))
                    .lineLimit(1)
                Spacer()
                Button("BLE MIDI") { showBlePicker = true }
                    .font(.system(size: 11, weight: .bold, design: .monospaced))
                    .padding(.horizontal, 10)
                    .padding(.vertical, 5)
                    .background(Color(red: 1.0, green: 0.165, blue: 0.616))
                    .foregroundColor(.black)
                    .cornerRadius(6)
                Button("RESCAN") { midi.refreshEndpoints() }
                    .font(.system(size: 11, weight: .bold, design: .monospaced))
                    .padding(.horizontal, 8)
                    .padding(.vertical, 5)
                    .background(Color.white.opacity(0.14))
                    .foregroundColor(.white)
                    .cornerRadius(6)
            }
            .padding(.horizontal, 10)
            .padding(.vertical, 6)
            .background(Color.black)

            CoachWebView(midi: midi)
                .ignoresSafeArea(edges: .bottom)
        }
        .sheet(isPresented: $showBlePicker) {
            BLEMIDIPickerView()
        }
    }
}

struct BLEMIDIPickerView: UIViewControllerRepresentable {
    func makeUIViewController(context: Context) -> UINavigationController {
        let vc = CABTMIDICentralViewController()
        vc.title = "Connect FM-1 Bluetooth MIDI"
        return UINavigationController(rootViewController: vc)
    }
    func updateUIViewController(_ uiViewController: UINavigationController, context: Context) {}
}

struct CoachWebView: UIViewRepresentable {
    @ObservedObject var midi: CoreMIDIManager

    func makeCoordinator() -> Coordinator { Coordinator(midi: midi) }

    func makeUIView(context: Context) -> WKWebView {
        let cfg = WKWebViewConfiguration()
        cfg.userContentController.add(context.coordinator, name: "coreMidi")
        cfg.allowsInlineMediaPlayback = true

        let wv = WKWebView(frame: .zero, configuration: cfg)
        wv.isOpaque = false
        wv.backgroundColor = UIColor(red: 0.055, green: 0.059, blue: 0.071, alpha: 1.0)
        wv.navigationDelegate = context.coordinator
        wv.uiDelegate = context.coordinator
        context.coordinator.webView = wv

        if let url = Bundle.main.url(forResource: "index", withExtension: "html") {
            wv.loadFileURL(url, allowingReadAccessTo: url.deletingLastPathComponent())
        }
        return wv
    }

    func updateUIView(_ uiView: WKWebView, context: Context) {
        context.coordinator.pushStatus()
    }

    final class Coordinator: NSObject, WKScriptMessageHandler, WKNavigationDelegate, WKUIDelegate {
        let midi: CoreMIDIManager
        weak var webView: WKWebView?
        private var lastStatusKey: String = ""

        init(midi: CoreMIDIManager) {
            self.midi = midi
            super.init()
            midi.onSysexReceived = { [weak self] bytes in
                let arr = bytes.map(String.init).joined(separator: ",")
                self?.webView?.evaluateJavaScript("window.md16NativeSysex && window.md16NativeSysex([\(arr)]);", completionHandler: nil)
            }
        }

        func userContentController(_ userContentController: WKUserContentController, didReceive message: WKScriptMessage) {
            guard message.name == "coreMidi", let nums = message.body as? [NSNumber] else { return }
            let bytes = nums.map { $0.uint8Value }
            midi.sendSysex(bytes)
        }

        func webView(_ webView: WKWebView, didFinish navigation: WKNavigation!) {
            lastStatusKey = ""
            pushStatus()
        }

        func pushStatus() {
            let key = "\(midi.isConnected)|\(midi.statusText)"
            guard key != lastStatusKey else { return }
            lastStatusKey = key
            let escaped = midi.statusText.replacingOccurrences(of: "'", with: "")
            let ok = midi.isConnected ? "true" : "false"
            webView?.evaluateJavaScript("window.md16NativeStatus && window.md16NativeStatus('\(escaped)', \(ok));", completionHandler: nil)
        }

        // Enable JS alert() & confirm() dialogs (e.g. CLR PAT confirmation) inside WKWebView
        func webView(_ webView: WKWebView, runJavaScriptAlertPanelWithMessage message: String,
                     initiatedByFrame frame: WKFrameInfo, completionHandler: @escaping () -> Void) {
            let ac = UIAlertController(title: "MD-16 Coach", message: message, preferredStyle: .alert)
            ac.addAction(UIAlertAction(title: "OK", style: .default) { _ in completionHandler() })
            topViewController()?.present(ac, animated: true) ?? completionHandler()
        }

        func webView(_ webView: WKWebView, runJavaScriptConfirmPanelWithMessage message: String,
                     initiatedByFrame frame: WKFrameInfo, completionHandler: @escaping (Bool) -> Void) {
            let ac = UIAlertController(title: "MD-16 Coach", message: message, preferredStyle: .alert)
            ac.addAction(UIAlertAction(title: "Cancel", style: .cancel) { _ in completionHandler(false) })
            ac.addAction(UIAlertAction(title: "Confirm", style: .destructive) { _ in completionHandler(true) })
            if let vc = topViewController() { vc.present(ac, animated: true) }
            else { completionHandler(false) }
        }

        private func topViewController() -> UIViewController? {
            let scenes = UIApplication.shared.connectedScenes.compactMap { $0 as? UIWindowScene }
            var vc = scenes.first?.windows.first(where: { $0.isKeyWindow })?.rootViewController
            while let presented = vc?.presentedViewController { vc = presented }
            return vc
        }
    }
}
