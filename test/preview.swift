import AppKit
import SwiftUI

@main
struct Preview {
    @MainActor
    static func main() {
        precondition(CommandLine.arguments.contains("--demo"))
        let app = NSApplication.shared
        app.setActivationPolicy(.accessory)
        let history = History()
        let controller = NSHostingController(rootView: Browser(history: history).environmentObject(BoardLink()))
        let window = NSWindow(contentViewController: controller)
        window.setContentSize(NSSize(width: 1050, height: 680))
        window.makeKeyAndOrderFront(nil)
        DispatchQueue.main.asyncAfter(deadline: .now() + 3) {
            let view = controller.view
            guard let rep = view.bitmapImageRepForCachingDisplay(in: view.bounds) else { exit(1) }
            view.cacheDisplay(in: view.bounds, to: rep)
            guard let png = rep.representation(using: .png, properties: [:]) else { exit(1) }
            do { try png.write(to: URL(fileURLWithPath: "build/maps.png")) } catch { exit(1) }
            app.terminate(nil)
        }
        app.run()
    }
}
