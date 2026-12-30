LVGL := .pio/libdeps/t-display-s3-amoled-plus/lvgl
SIM := build/Sentinel.app/Contents/MacOS/Sentinel

.PHONY: test sim sim-build firmware preview
test: sim-build
	ctest --test-dir build --output-on-failure

$(LVGL)/CMakeLists.txt:
	pio pkg install --library 'lvgl/lvgl@8.4.0' --no-save

sim-build: $(LVGL)/CMakeLists.txt
	cmake -S sim -B build -DLVGL_DIR="$(CURDIR)/$(LVGL)"
	cmake --build build --parallel 6

sim: sim-build
	$(SIM)

preview: sim-build
	node sim/preview.mjs

firmware:
	pio run -e t-display-s3-amoled-plus
