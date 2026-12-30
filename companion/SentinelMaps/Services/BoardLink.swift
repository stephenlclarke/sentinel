#if !os(watchOS)
import CoreBluetooth
import CoreLocation
import SwiftUI

@MainActor
final class BoardLink: NSObject, ObservableObject, @preconcurrency CBCentralManagerDelegate,
    @preconcurrency CBPeripheralDelegate, @preconcurrency CLLocationManagerDelegate {
    private let service = CBUUID(string: "88648A40-1BF2-49D0-AFCC-2115DEBE1D01")
    private let transfers = CBUUID(string: "88648A40-1BF2-49D0-AFCC-2115DEBE1D02")
    private var central: CBCentralManager?
    private var peer: CBPeripheral?
    private var characteristic: CBCharacteristic?
    private var buffer = Data()
    private var awaitingAck = false
    private var location: CLLocationManager?
    private var pending: BoardPacket?
    private var received = Date.distantPast
    private var timeout: Task<Void, Never>?
    private var savedID: String? {
        get { UserDefaults.standard.string(forKey: "pairedBoard") }
        set { UserDefaults.standard.set(newValue, forKey: "pairedBoard") }
    }
    private weak var history: History?
    @Published var status = "Not connected"
    @Published var enabled = false
    @Published var importing = false

    func attach(_ history: History) {
        guard !history.demo else { return }
        self.history = history
        if savedID != nil && !enabled { connect() }
    }

    func connect() {
        enabled = true
        status = "Looking for Sentinel"
        if central == nil {
            central = CBCentralManager(delegate: self, queue: .main)
        } else { search() }
    }

    func stop() {
        enabled = false
        savedID = nil
        central?.stopScan()
        if let peer { central?.cancelPeripheralConnection(peer) }
        reset()
        status = "Not connected"
    }

    private func reset() {
        timeout?.cancel()
        pending = nil
        peer = nil
        characteristic = nil
        buffer.removeAll()
        awaitingAck = false
    }

    func centralManagerDidUpdateState(_ central: CBCentralManager) {
        if central.state != .poweredOn {
            reset()
            status = "Bluetooth unavailable"
        } else { search() }
    }

    private func search() {
        guard enabled, peer == nil, let central, central.state == .poweredOn else { return }
        status = savedID == nil ? "Looking for Sentinel" : "Waiting for saved scans"
        central.scanForPeripherals(withServices: [service])
    }

    func centralManager(_ central: CBCentralManager, didDiscover peripheral: CBPeripheral,
                        advertisementData: [String: Any], rssi RSSI: NSNumber) {
        guard enabled, peer == nil, savedID == nil || savedID == peripheral.identifier.uuidString else { return }
        central.stopScan()
        peer = peripheral
        peripheral.delegate = self
        status = "Connecting"
        central.connect(peripheral)
    }

    func centralManager(_ central: CBCentralManager, didConnect peripheral: CBPeripheral) {
        guard peer == peripheral else { return }
        peripheral.discoverServices([service])
    }

    func centralManager(_ central: CBCentralManager, didFailToConnect peripheral: CBPeripheral, error: Error?) {
        centralManager(central, didDisconnectPeripheral: peripheral, error: error)
    }

    func centralManager(_ central: CBCentralManager, didDisconnectPeripheral peripheral: CBPeripheral, error: Error?) {
        guard peripheral == peer else { return }
        reset()
        search()
    }

    private func retry() {
        if let peer { central?.cancelPeripheralConnection(peer) }
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverServices error: Error?) {
        guard peripheral == peer, let match = peripheral.services?.first(where: { $0.uuid == service }) else { retry(); return }
        peripheral.discoverCharacteristics([transfers], for: match)
    }

    func peripheral(_ peripheral: CBPeripheral, didDiscoverCharacteristicsFor service: CBService, error: Error?) {
        guard peripheral == peer, let match = service.characteristics?.first(where: { $0.uuid == transfers })
        else { retry(); return }
        characteristic = match
        requestChunk()
    }

    private func requestChunk() {
        guard let characteristic else { return }
        var cursor = UInt16(buffer.count).littleEndian
        peer?.writeValue(withUnsafeBytes(of: &cursor) { Data($0) }, for: characteristic, type: .withResponse)
    }

    func peripheral(_ peripheral: CBPeripheral, didWriteValueFor value: CBCharacteristic, error: Error?) {
        guard peripheral == peer, value == characteristic, error == nil else { retry(); return }
        if awaitingAck {
            awaitingAck = false
            buffer.removeAll()
            requestChunk()
        } else { peripheral.readValue(for: value) }
    }

    func peripheral(_ peripheral: CBPeripheral, didUpdateValueFor value: CBCharacteristic, error: Error?) {
        guard peripheral == peer, value == characteristic, error == nil, let chunk = value.value else { retry(); return }
        if chunk.isEmpty && buffer.isEmpty {
            savedID = peripheral.identifier.uuidString
            status = "Up to date"
            history?.refresh()
            central?.cancelPeripheralConnection(peripheral)
            return
        }
        guard !chunk.isEmpty else { retry(); return }
        buffer.append(chunk)
        status = "Receiving scans"
        if buffer.count < BoardPacket.length { requestChunk(); return }
        received = Date()
        guard let packet = try? BoardPacket(buffer, now: received) else { retry(); return }
        savedID = peripheral.identifier.uuidString
        pending = packet
        if abs(packet.scan.date.timeIntervalSince(received)) <= 30 {
            let manager = location ?? CLLocationManager()
            location = manager
            manager.delegate = self
            manager.desiredAccuracy = kCLLocationAccuracyHundredMeters
            timeout = Task {
                do { try await Task.sleep(for: .seconds(8)) } catch { return }
                finish(nil)
            }
            if manager.authorizationStatus == .notDetermined { manager.requestWhenInUseAuthorization() }
            else { manager.requestLocation() }
        } else { finish(nil) }
    }

    func locationManagerDidChangeAuthorization(_ manager: CLLocationManager) {
        guard pending != nil, manager.authorizationStatus != .notDetermined else { return }
        if manager.authorizationStatus == .denied || manager.authorizationStatus == .restricted { finish(nil) }
        else { manager.requestLocation() }
    }

    func locationManager(_ manager: CLLocationManager, didUpdateLocations locations: [CLLocation]) { finish(locations.last) }
    func locationManager(_ manager: CLLocationManager, didFailWithError error: Error) { finish(nil) }

    private func finish(_ location: CLLocation?) {
        guard let packet = pending, let characteristic, let history else { return }
        pending = nil
        timeout?.cancel()
        let point = location.flatMap { Fix($0.coordinate.latitude, $0.coordinate.longitude, $0.horizontalAccuracy) }
        do {
            try history.accept(packet.located(at: point, measured: location?.timestamp ?? .distantPast, received: received))
            var nonce = packet.nonce.littleEndian
            awaitingAck = true
            peer?.writeValue(withUnsafeBytes(of: &nonce) { Data($0) }, for: characteristic, type: .withResponse)
        } catch {
            history.error = "Scan not saved. The original is still on the board."
            retry()
        }
    }

    #if os(macOS)
    func importUSB() {
        guard let history, !importing, !enabled else { return }
        importing = true
        status = "Reading USB"
        Task {
            defer { importing = false }
            do {
                let count = try await USB().drain { scan in try history.accept(scan) }
                status = "Imported \(count) scans"
                history.refresh()
            } catch {
                status = "USB import failed: \(error)"
            }
        }
    }
    #endif
}
#endif
