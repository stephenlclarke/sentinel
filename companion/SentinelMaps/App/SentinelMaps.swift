import SwiftUI

@main
struct SentinelMaps: App {
    @StateObject private var history = History()
    @Environment(\.scenePhase) private var phase
    #if !os(watchOS)
    @StateObject private var link = BoardLink()
    #endif

    var body: some Scene {
        WindowGroup {
            Browser(history: history)
                #if !os(watchOS)
                .environmentObject(link)
                .onAppear { link.attach(history) }
                #endif
                .task(id: phase) {
                    guard phase == .active else { return }
                    history.refresh()
                    while !Task.isCancelled {
                        do { try await Task.sleep(for: .seconds(60)) } catch { return }
                        history.refresh()
                    }
                }
                .alert("History unavailable", isPresented: Binding(get: { history.error != nil },
                                                                  set: { _ in history.error = nil })) {
                    Button("OK") {}
                } message: { Text(history.error ?? "") }
        }
        #if os(macOS)
        .defaultSize(width: 1050, height: 700)
        #endif
    }
}
