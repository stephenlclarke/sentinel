import SwiftUI

struct Browser: View {
    @ObservedObject var history: History
    @State private var selection: String?
    @State private var filter = "All"
    @State private var search = CommandLine.arguments.contains("--lilygo") ? "LilyGO" : ""
    @State private var settings = false
    @State private var confirmDelete = false
    #if !os(watchOS)
    @EnvironmentObject var link: BoardLink
    #endif

    private var matches: [Device] {
        history.devices.filter { device in
            let signal = device.latest.signal
            return (filter == "All" || signal.radio == filter) &&
                (search.isEmpty || "\(signal.title) \(signal.code) \(device.latest.scan.source)"
                    .localizedCaseInsensitiveContains(search))
        }
    }

    var body: some View {
        content
            .sheet(isPresented: $settings) {
                NavigationStack {
                    Form {
                        if history.demo { Text("Demo data only") }
                        if !history.demo {
                            #if !os(watchOS)
                            Section("LilyGO") {
                                Text(link.status).font(.callout)
                                Button(link.enabled ? "Disconnect and forget" : "Link board", systemImage: "antenna.radiowaves.left.and.right") {
                                    if link.enabled { link.stop() } else { link.connect() }
                                }.disabled(link.importing)
                                #if os(macOS)
                                Button("Import via USB", systemImage: "cable.connector") { link.importUSB() }
                                    .disabled(link.enabled || link.importing)
                                #endif
                            }
                            #endif
                            Section("Private iCloud") {
                                if PrivateCloud.available {
                                    Toggle("Sync seven-day history", isOn: $history.cloudEnabled)
                                    if history.cloudEnabled { Text(history.cloudStatus).font(.caption) }
                                } else { Label("Local build", systemImage: "icloud.slash") }
                            }
                        }
                        Section("History") {
                            Button("Refresh", systemImage: "arrow.clockwise") { history.refresh() }
                            Button("Delete history", systemImage: "trash", role: .destructive) { confirmDelete = true }
                            .confirmationDialog("Delete all companion sightings and locations?", isPresented: $confirmDelete,
                                                titleVisibility: .visible) {
                                Button("Delete history", role: .destructive) {
                                    history.deleteHistory()
                                    settings = false
                                }
                            } message: {
                                Text("Applies to synced copies on the next sync. The simulator journal and board are separate.")
                            }
                        }
                    }
                    .formStyle(.grouped)
                    .navigationTitle("Sentinel")
                    .toolbar { ToolbarItem(placement: .confirmationAction) { Button("Done") { settings = false } } }
                }
                #if os(macOS)
                .frame(width: 440, height: 520)
                #endif
            }
    }

    private var title: String { history.demo ? "Demo" : "Sentinel" }

    @ViewBuilder private var content: some View {
        #if os(watchOS)
        NavigationStack {
            List {
                Button("Settings", systemImage: "gear") { settings = true }
                Section("Last 7 days") {
                    ForEach(history.devices) { device in
                        NavigationLink { DeviceMap(device: device) } label: { row(device) }
                    }
                    if history.devices.isEmpty { Text("No sightings") }
                }
            }
            .navigationTitle(title)
        }
        #else
        NavigationSplitView {
            VStack(spacing: 0) {
                Picker("Radio", selection: $filter) {
                    ForEach(["All", "Bluetooth LE", "Wi-Fi"], id: \.self) { Text($0) }
                }
                .labelsHidden().pickerStyle(.segmented).padding()
                List(selection: $selection) {
                    Section("Last 7 days  ·  \(matches.count) signals") {
                        ForEach(matches) { device in
                            NavigationLink(value: device.id) { row(device) }
                        }
                    }
                }
                .overlay {
                    if matches.isEmpty {
                        ContentUnavailableView(search.isEmpty ? "No sightings" : "No results",
                                               systemImage: "antenna.radiowaves.left.and.right")
                    }
                }
                .searchable(text: $search, prompt: "Name, ID or source")
            }
            .navigationTitle(title)
            .navigationSplitViewColumnWidth(min: 275, ideal: 315, max: 435)
            .toolbar {
                Button("Settings", systemImage: "gearshape") { settings = true }
                    .help("Board and sync settings")
                #if os(macOS)
                if !history.demo {
                    Button("Import via USB", systemImage: "cable.connector") {
                        settings = true
                        link.importUSB()
                    }
                    .disabled(link.importing || link.enabled)
                    .help("Import saved LilyGO scans via USB")
                }
                #endif
                Button("Refresh", systemImage: "arrow.clockwise") { history.refresh() }
                    .help("Refresh history")
            }
        } detail: {
            if let device = matches.first(where: { $0.id == selection }) {
                DeviceMap(device: device).id(device.id)
            } else {
                ContentUnavailableView("No signal selected", systemImage: "map")
            }
        }
        .onChange(of: matches.map(\.id), initial: true) { _, ids in
            if let selection, !ids.contains(selection) { self.selection = nil }
            #if os(macOS)
            if selection == nil { selection = ids.first }
            #endif
        }
        .onOpenURL { url in
            guard url.scheme == "sentinel-maps", url.host == "device", !history.demo else { return }
            history.refresh()
            let key = "Mac-" + url.lastPathComponent
            guard history.devices.contains(where: { $0.id == key }) else { return }
            filter = "All"
            search = ""
            selection = key
        }
        #endif
    }

    private func row(_ device: Device) -> some View {
        let signal = device.latest.signal
        return HStack {
            Image(systemName: signal.ble ? "wave.3.right" : "wifi")
                .foregroundStyle(signal.ble ? Color.blue : .teal).frame(width: 22)
            VStack(alignment: .leading, spacing: 4) {
                Text(signal.title).font(.headline).lineLimit(1)
                #if !os(watchOS)
                Text("\(device.latest.scan.source)  ·  \(signal.code)").monospacedDigit()
                    .font(.caption).foregroundStyle(.secondary)
                #endif
            }
            Spacer()
            Text("\(device.visits.count)").monospacedDigit().foregroundStyle(.secondary)
        }
        .padding(.vertical, 5)
    }
}
