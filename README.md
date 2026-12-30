# Sentinel

<!-- markdownlint-disable MD033 MD013 -->
<img src="docs/sentinel.svg" alt="Sentinel signal mark" width="200" align="left" hspace="20" />

[![Platform: ESP32-S3](https://img.shields.io/badge/ESP32--S3-AMOLED%20Plus-lightgrey?logo=espressif)](#requirements)
[![Simulator: macOS](https://img.shields.io/badge/Simulator-macOS-lightgrey?logo=apple)](#requirements)

<br clear="left" />

Sentinel compares nearby Bluetooth LE advertisements and 2.4 GHz Wi-Fi access point beacons across three manually marked stops. It shows aggregate counts, not device names, addresses or locations. The Mac simulator uses synthetic signals. The board firmware has not been tested on hardware.

## Requirements

- Simulator: macOS, Xcode Command Line Tools, PlatformIO Core, CMake, pkg-config and SDL2. The local browser view also needs Node.js 18 or later.
- Board: [LilyGO T-Display S3 AMOLED Plus](https://lilygo.cc/products/t-display-s3-amoled-plus), 1.91-inch touch display, 16 MB flash and 8 MB OPI PSRAM. Use PlatformIO Core or the PlatformIO extension in VS Code.

Xcode 27.3 can show a padlock on a writable JSON project such as Sentinel Maps. If **Unlock** reports a missing `project.pbxproj`, you can still edit and save settings. Keep `project.xcproj` as the only project definition in the bundle. Xcode rejects projects that contain both files. See [Apple Developer Forums thread 850906](https://developer.apple.com/forums/thread/850906) (Apple Feedback `FB25469130`).

## Mac simulator

Run these commands from the project folder. The simulator and firmware share the LVGL screen, scan controls and comparison logic. Neither simulator mode accesses the board or uses your Mac's radios.

- `make test` runs the matching, charger, touchscreen and renderer checks. The touchscreen test writes screenshots to `build/`.
- `make sim` opens the native window in a Mac desktop session. Press Escape to quit. Press F to fail the next demo scan.
- `make preview` starts the same simulator without a desktop window. Open [the local preview](http://127.0.0.1:8736/) on this Mac. Stop it with Control-C. The preview binds to loopback only and all tabs share one demo session.

Tap **Scan here** three times, waiting for each scan and countdown to finish. The simulated clock runs at 30 times normal speed, so two minutes take four seconds. The first three demo stops share two Bluetooth signals and one Wi-Fi signal. Select **Clear**, then **Confirm** to start again.

## Interpreting results

On the board, scan only when you reach a different place. The timer enforces a two-minute gap but cannot tell whether you moved. **Last stop** counts distinct signals in the latest completed scan. **All 3** shows how many were present at each of the last three completed stops. A dash means there are not enough stops. Results expire after 45 minutes. A failed scan does not replace a completed one.

The board listens for seven seconds on BLE, then passively scans Wi-Fi channels. It does not associate, pair, inspect client traffic or send probe requests. It compares addresses using short HMAC tokens with a random session key in RAM. Clear, expiry of all stops or restart discards the session. Each stop holds up to 192 tokens per radio. A partial count means observations may be missing.

Repeats can come from your own equipment, fellow travellers or a fixed access point. A repeat is not proof of tracking. Zero matches do not rule it out. Short broadcasts and changing identifiers can be missed. Keep [Apple](https://support.apple.com/en-gb/119874) or [Android](https://support.google.com/android/answer/13658562?hl=en-GB) unwanted-tracker alerts enabled for supported tags.

The [ESP32-S3](https://www.espressif.com/en/products/socs/esp32-s3) is not a general RF receiver. Bluetooth Classic, 5 GHz Wi-Fi and cellular signals are outside this scanner's scope. A Flipper Zero can separately show nearby sub-GHz activity under **Sub-GHz > Frequency Analyzer**. A [frequency reading](https://docs.flipper.net/zero/sub-ghz/read) cannot identify a transmitter. Sentinel does not import those readings.

## Firmware checks

`make firmware` builds the ESP32-S3 image without uploading it. The 16 MB partition layout omits flash crash dumps. The board library disables charging during initialisation. Sentinel checks the charger revision, applies the existing AMOLED Plus profile (4,208 mV target, 64 mA precharge, 832 mA charge current), reads it back and enables charging only if the checks pass.

Before any upload, verify the original full-flash backup and confirm the attached cell supports that profile. The simulator tests charger logic with a fake device. It cannot verify the cell, actual charging current, radio reception or physical touch alignment.
