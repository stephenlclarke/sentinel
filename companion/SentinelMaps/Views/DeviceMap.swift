import SwiftUI
import MapKit

struct DeviceMap: View {
    let device: Device
    @State private var camera: MapCameraPosition = .automatic
    @State private var selected: String?

    private var points: [Fix] {
        var seen = Set<String>()
        return device.visits.compactMap { $0.scan.location }.filter {
            seen.insert("\($0.latitude)/\($0.longitude)").inserted
        }
    }

    var body: some View {
        #if os(watchOS)
        ScrollView {
            if !points.isEmpty { map.frame(height: 145) }
            ForEach(device.visits) { visit in
                details(visit)
                Divider()
            }
        }
        .navigationTitle(device.latest.signal.title)
        #else
        VStack(spacing: 0) {
            if points.isEmpty {
                ContentUnavailableView("No scan location", systemImage: "location.slash")
                    .frame(maxHeight: 155)
            } else {
                map.frame(minHeight: 150)
            }
            Divider()
            HStack {
                Text("Sightings").font(.headline)
                Text("\(device.visits.count)").foregroundStyle(.secondary)
                Spacer()
                Text("\(points.count) scan locations").foregroundStyle(.secondary)
            }.padding()
            ScrollViewReader { reader in
                List(device.visits) { visit in
                    Button {
                        selected = visit.id
                        if let point = visit.scan.location {
                            let span = max(650, Double(point.accuracy) * 4)
                            camera = .region(MKCoordinateRegion(center: point.coordinate, latitudinalMeters: span,
                                                                longitudinalMeters: span))
                        } else { camera = .automatic }
                    } label: {
                        HStack(alignment: .top, spacing: 12) {
                            Image(systemName: visit.scan.location == nil ? "location.slash" : "mappin.circle.fill")
                                .font(.title2).foregroundStyle(visit.scan.location == nil ? Color.secondary : .teal)
                            details(visit)
                            Spacer()
                            if visit.signal.strength != 0 {
                                Text("\(visit.signal.strength) dBm").font(.callout).monospacedDigit()
                            }
                        }.contentShape(Rectangle()).padding(.vertical, 4)
                    }
                    .buttonStyle(.plain)
                    .listRowBackground(selected == visit.id ? Color.teal.opacity(0.13) : nil)
                }
                .listStyle(.plain)
                .frame(minHeight: 115, maxHeight: 265)
                .onChange(of: selected) { _, id in if let id { reader.scrollTo(id) } }
            }
        }
        .navigationTitle(device.latest.signal.title)
        #if os(iOS)
        .navigationBarTitleDisplayMode(.inline)
        #endif
        .toolbar {
            Button("Show all scan locations", systemImage: "map") {
                selected = nil
                camera = .automatic
            }.disabled(points.isEmpty).help("Show all scan locations")
        }
        #endif
    }

    private var map: some View {
        Map(position: $camera) {
            ForEach(points, id: \.self) { point in
                MapCircle(center: point.coordinate, radius: Double(point.accuracy))
                    .foregroundStyle(.teal.opacity(0.14)).stroke(.teal.opacity(0.6), lineWidth: 1)
                Annotation("Scan", coordinate: point.coordinate) {
                    let visits = device.visits.filter { visit in
                        visit.scan.location?.latitude == point.latitude && visit.scan.location?.longitude == point.longitude
                    }
                    Button {
                        selected = visits.first?.id
                    } label: {
                        Text("\(visits.count)").font(.headline).foregroundStyle(.white)
                            .frame(width: 32, height: 32)
                            .background(visits.contains(where: { $0.id == selected }) ? Color.indigo : Color.teal,
                                        in: Circle())
                            .overlay(Circle().stroke(.white, lineWidth: 2))
                            .shadow(radius: 2)
                    }.buttonStyle(.plain)
                }.annotationTitles(.hidden)
            }
        }
        .mapStyle(.standard(elevation: .flat, pointsOfInterest: .excludingAll))
    }

    private func details(_ visit: Visit) -> some View {
        VStack(alignment: .leading, spacing: 5) {
            Text(visit.stamp).font(.subheadline.weight(.medium)).monospacedDigit().foregroundStyle(.primary)
            if let fix = visit.scan.location {
                Text(String(format: "%@  ·  %.3f, %.3f  ± %d m", visit.scan.source, fix.latitude, fix.longitude, fix.accuracy))
            } else { Text("\(visit.scan.source)  ·  No location") }
            if !visit.signal.details.isEmpty { Text(visit.signal.details).lineLimit(3) }
        }
        .font(.caption)
    }
}

extension Fix {
    var coordinate: CLLocationCoordinate2D { CLLocationCoordinate2D(latitude: latitude, longitude: longitude) }
}
