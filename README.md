# Sentinel

<!-- markdownlint-disable MD033 MD013 -->
<img src="docs/sentinel.svg" alt="Sentinel signal mark" width="200" align="left" hspace="20" />

[![Platform: ESP32-S3](https://img.shields.io/badge/ESP32--S3-AMOLED%20Plus-lightgrey?logo=espressif)](#requirements)
[![Simulator: macOS](https://img.shields.io/badge/Simulator-macOS-lightgrey?logo=apple)](#requirements)
[![Maps: Apple platforms](https://img.shields.io/badge/Maps-macOS%2014%20%7C%20iOS%2017%20%7C%20watchOS%2010-lightgrey?logo=apple)](#requirements)

<br clear="left" />

Sentinel compares nearby Bluetooth LE advertisements and Wi-Fi access points across three manually marked stops. The LilyGO saves scans offline. Sentinel Maps shows seven days of observations, with a map when a scan location is available.

## Requirements

- Simulator: macOS, Xcode Command Line Tools, PlatformIO Core, CMake, pkg-config and SDL2. The local browser view also needs Node.js 18 or later.
- Maps requires Xcode 27 or later for the JSON project format. The app runs on macOS 14, iOS 17 or watchOS 10 or later. The watch is a standalone viewer and cannot receive scans from the board.
- Board: [LilyGO T-Display S3 AMOLED Plus](https://lilygo.cc/products/t-display-s3-amoled-plus), 1.91-inch touch display, 16 MB flash and 8 MB OPI PSRAM. Use PlatformIO Core or the PlatformIO extension in VS Code.

## Out for a walk

1. Check that the board shows no clock or storage warning. After clock loss, use USB import to set the clock before leaving.
2. Tap **Scan here** at each stop. Wait for the **Saved offline** count to increase. Allow two minutes between stops. There is no automatic scanning.
3. Keep the board powered for continuous comparison. Restart, **Clear** and expiry of the comparison reset the session key, not the stored scans.
4. Connect the board by USB. Run `make maps`, then select **Settings > Import via USB**. Only one USB modem should be connected. The Mac sets the board clock to UTC and acknowledges each scan after local storage succeeds. Do not run a serial monitor during import.

Search for **LilyGO** in Maps to see the board results separately from Mac scans, or launch with `--lilygo`. The app reads each saved scan back from disk before acknowledging it. A partial scan can mean discarded Bluetooth packets even when the signal count is below the limit.

The internal queue holds up to 864 stops without a phone or microSD card. The board keeps a UTC timestamp, random scan ID, radio, keyed signal ID, signal strength and Wi-Fi channel. It checks each packet before transfer. A full queue stops accepting new scans. Unacknowledged scans expire after seven days when the clock is valid and the board is running. The queue is not encrypted. Keep physical and USB access private.

For a non-destructive check, run `make build/board-status` then `build/board-status /dev/cu.usbmodem2101 --peek` with the actual port name. Omit `--peek` for status only. Use `--set-clock` to set the clock without importing.

## Sentinel Maps

Open [SentinelMaps.xcodeproj](companion/SentinelMaps.xcodeproj) and select the Mac, iPhone or watch destination. Debug is local only. Use `make maps-preview` to render the Mac layout with sample data. A Debug launch with `--demo` uses synthetic observations only.

Xcode 27.3 can show a padlock on a writable JSON project such as Sentinel Maps. If **Unlock** reports a missing `project.pbxproj`, you can still edit and save settings. Keep `project.xcproj` as the only project definition in the bundle. Xcode rejects projects that contain both files. See [Apple Developer Forums thread 850906](https://developer.apple.com/forums/thread/850906) (Apple Feedback `FB25469130`).

The Mac reads the simulator journal without changing it. Select a signal in Maps or open **Map** from a live simulator detail page. The locations are approximate receiver positions. A pin groups sightings at the same rounded coordinates. Choose an entry to focus the map. Offline scans have **No location** unless a receiver supplied a recent fix at the time. USB import never substitutes the return address. IDs are not matched between the board and the Mac.

For Bluetooth transfer, press **BOOT** briefly on the running board. Select **Settings > Link board** on the Mac or iPhone and use the code shown on the board. The pairing window lasts 60 seconds. A linked app looks for the board again when scans are waiting. Leave the app open for reliable transfer. A live transfer can request one location fix; both the fix and receipt must be within 30 seconds of the scan. No background location access is required. Use one receiver at a time. **Disconnect and forget** removes the app's remembered ID, not the system Bluetooth bond.

For [private iCloud sync](https://developer.apple.com/documentation/cloudkit/enabling-cloudkit-in-your-app), use the same Apple developer team and CloudKit container on all three platforms. Xcode needs a valid account session and provisioning profiles. Build Release, or run `make maps-cloud TEAM=yourTeamID` for the Mac. Enable **Sync seven-day history** on each device with the same iCloud account. This includes names, radio details and approximate scan locations. The ESP32 never uses Apple credentials. The app refreshes on activation, manually and each minute while active. Expiry and deletion on offline copies wait for sync.

**Delete history** in Maps clears the companion history and sets a deletion time for synced copies. It does not erase the source simulator database or the board queue. The simulator's separate delete control removes its journal and resets the comparison key. The Mac companion also applies that deletion time at its next refresh.

## Mac simulator

Run these commands from the project folder. The simulator and firmware share the LVGL dashboard and comparison logic. No simulator mode connects to the board.

- `make sim` opens the native app in **LIVE / Mac radios** mode. Press Escape to quit. Use `open build/Sentinel.app --args --scan-once` to request one scan on launch.
- `make sim-demo` opens the native app with sample data. Press F to fail the next demo scan.
- `make preview` starts a demo-only [local preview](http://127.0.0.1:8736/). It cannot read live history or use the Mac's radios. Stop it with Control-C.
- `make test` runs journal, matching, charger, touchscreen and renderer checks with synthetic data. Test screenshots go to `build/`.

In demo mode the clock runs at 30 times normal speed. Two minutes take four seconds. The first three demo stops share two Bluetooth signals and one Wi-Fi signal. Demo history stays in memory.

### Live scans

Select **Scan here**. Allow Bluetooth and Location Services in **System Settings > Privacy & Security**. Sentinel requests one approximate Mac location per scan, not background location updates. Core Bluetooth reports advertising peripherals. Core WLAN scans all bands available on this Mac, not just 2.4 GHz. It can use active probes. Sentinel does not pair with devices, join networks or list Wi-Fi clients. If one radio is unavailable, only the other radio's results count.

Select **Bluetooth LE** or **Wi-Fi APs** for the latest list. Repeats appear first. The right column marks stops from oldest to newest: a number means seen, a dot means not seen, a question mark means unavailable, and a dash means no stop yet. Select a row to see the name, local ID, signal strength, local date and time, UTC offset, first and last sightings and available radio details. Use the arrows to review individual sightings. Coordinates describe the **Mac**, not the transmitter. They are rounded to three decimal places with a minimum displayed uncertainty of 100 metres. No recent fix means the location is unavailable.

**History** groups sightings from the last seven days by radio and local ID. Each scan records one observation per distinct identifier, including the available name, Wi-Fi channel, band, noise and country code or Bluetooth transmit power, company code, connectability and advertised service UUIDs. Different devices can share names. Changed identifiers count separately. A short ID is for display only. Sentinel uses a keyed digest of the macOS peripheral ID or access point BSSID for comparison. It does not save raw addresses, advertisement payloads or network credentials.

**Clear** resets the three-stop comparison only. **History > Delete history > Delete history** removes both radios' records, local identifier key and current stops. History survives a restart, but the current comparison does not. Sentinel removes expired records at launch, during use and before a new save. When the app is closed, cleanup waits for the next launch. The SQLite database in `~/Library/Application Support/Sentinel/` is local, restricted to your account and not separately encrypted. Treat its location and device information as private.

## Interpreting results

Scan only when you reach a different place. The timer enforces a two-minute gap but cannot tell whether you moved. **Last stop** counts distinct signals in the latest completed scan. **All 3** counts signals present at all three completed stops. A dash means there is insufficient data for that radio. The dashboard compares up to 192 signals per radio per stop, even if the Mac journal records more. Stops expire after 45 minutes. A failed scan does not replace a completed one.

The board listens for seven seconds on BLE, then passively scans Wi-Fi channels. Scanning does not pair with observed devices, associate with networks, inspect client traffic or send probe requests. Pairing with a companion is a separate active operation. It compares addresses using short HMAC tokens with a random session key in RAM. Each stop holds up to 192 tokens per radio. A partial count means observations may be missing.

Repeats can come from your own equipment, fellow travellers or a fixed access point. A repeat is not proof of tracking. Zero matches do not rule it out. Short broadcasts and changing identifiers can be missed. Keep [Apple](https://support.apple.com/en-gb/119874) or [Android](https://support.google.com/android/answer/13658562?hl=en-GB) unwanted-tracker alerts enabled for supported tags.

The [ESP32-S3](https://www.espressif.com/en/products/socs/esp32-s3) is not a general RF receiver. Bluetooth Classic, 5 GHz Wi-Fi and cellular signals are outside this scanner's scope. A Flipper Zero can separately show nearby sub-GHz activity under **Sub-GHz > Frequency Analyzer**. A [frequency reading](https://docs.flipper.net/zero/sub-ghz/read) cannot identify a transmitter. Sentinel does not import those readings.

## Firmware checks

`make firmware` builds the ESP32-S3 image without uploading it. The 16 MB partition layout uses the previous SPIFFS space for the scan queue and omits flash crash dumps. The board library disables charging during initialisation. Sentinel checks the charger revision, sets a 4,176 mV target, 64 mA precharge, 512 mA charge limit and 128 mA termination. It checks the settings before enabling charging. This profile targets the [MakerFocus 3,000 mAh 1S pack](https://www.makerfocus.com/products/makerfocus-3-7v-3000mah-lithium-rechargeable-battery-1s-3c-lipo-battery-pack-of-4).

Before any upload, verify a full-flash backup and confirm the attached cell supports the profile. The simulator tests charging logic with a fake device. Hardware checks on one AMOLED Plus verified charger register settings, charging status and a five-stop USB import including acknowledgements. Actual current, full charge termination, Bluetooth reconnection and iCloud propagation still need physical or signed device checks.
