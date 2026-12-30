LVGL := .pio/libdeps/t-display-s3-amoled-plus/lvgl
SIM := build/Sentinel.app/Contents/MacOS/Sentinel

.PHONY: test sim sim-demo sim-build firmware preview maps maps-build maps-test maps-preview maps-cloud
DERIVED := $(HOME)/Library/Developer/Xcode/DerivedData/SentinelMaps-local
APP := companion/SentinelMaps
PACKET := $(APP)/Models/Scan.swift $(APP)/Models/BoardPacket.swift
XCODE := xcodebuild -quiet -project companion/SentinelMaps.xcodeproj -scheme SentinelMaps
MAC_DEST := -destination 'platform=macOS,arch=$(shell uname -m)'
-include build/signing.mk
test: maps-test
	ctest --test-dir build --output-on-failure

maps-test: sim-build
	build/outbox-test build/fixture.bin
	xcrun swiftc $(PACKET) $(APP)/Stores/Archive.swift test/companion.swift -o build/companion-test
	build/companion-test build/fixture.bin

maps-preview:
	mkdir -p build
	xcrun swiftc -DDEBUG $(APP)/Models/*.swift $(APP)/Stores/*.swift $(APP)/Services/*.swift $(APP)/Views/*.swift test/preview.swift -o build/maps-preview
	build/maps-preview --demo

build/board-status: $(PACKET) $(APP)/Services/USB.swift script/board-status.swift
	mkdir -p build
	xcrun swiftc $^ -o $@

$(LVGL)/CMakeLists.txt:
	pio pkg install --library 'lvgl/lvgl@8.4.0' --no-save

sim-build: $(LVGL)/CMakeLists.txt
	cmake -S sim -B build -DLVGL_DIR="$(CURDIR)/$(LVGL)"
	cmake --build build --parallel 6

sim: sim-build maps-build
	open -n build/Sentinel.app

maps-build:
	$(XCODE) -configuration Debug $(MAC_DEST) -derivedDataPath "$(DERIVED)" $(if $(TEAM),DEVELOPMENT_TEAM=$(TEAM) CODE_SIGN_IDENTITY='Apple Development') build
	codesign --verify --strict "$(DERIVED)/Build/Products/Debug/SentinelMaps.app"
	mkdir -p build
	ln -sfn "$(DERIVED)/Build/Products/Debug/SentinelMaps.app" build/SentinelMaps.app

maps-cloud:
	@test -n "$(TEAM)" || { echo "Set TEAM to your Apple Developer team ID"; exit 1; }
	$(XCODE) -configuration Release $(MAC_DEST) -derivedDataPath "$(DERIVED)" DEVELOPMENT_TEAM=$(TEAM) -allowProvisioningUpdates build
	codesign --verify --strict "$(DERIVED)/Build/Products/Release/SentinelMaps.app"
	mkdir -p build
	ln -sfn "$(DERIVED)/Build/Products/Release/SentinelMaps.app" build/SentinelMaps.app

maps: maps-build
	open build/SentinelMaps.app

sim-demo: sim-build
	open -n build/Sentinel.app --args --demo

preview: sim-build
	node sim/preview.mjs

firmware:
	pio run -e t-display-s3-amoled-plus
