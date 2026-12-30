#include "journal.h"
#include <SDL.h>
#include <lvgl.h>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#ifdef __APPLE__
#include <CoreGraphics/CGDirectDisplay.h>
#include <CoreGraphics/CGSession.h>
#endif

namespace {
using namespace watch;
Scanner scanner;
std::array<lv_color_t, width * height> pixels{};
lv_indev_data_t mouse{};
uint64_t clockMs;
uint64_t started;
unsigned fixture;
bool failNext;
constexpr int magnification = 2;
bool live;
mac::Results latest;

void flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *data) {
    const int length = lv_area_get_width(area);
    for (int y = area->y1; y <= area->y2; ++y) {
        std::memcpy(pixels.data() + y * width + area->x1, data, length * sizeof(*data));
        data += length;
    }
    lv_disp_flush_ready(drv);
}

void init() {
    lv_init();
    static lv_color_t buffer[width * 24];
    static lv_disp_draw_buf_t buf;
    static lv_disp_drv_t driver;
    static lv_indev_drv_t input;
    lv_disp_draw_buf_init(&buf, buffer, nullptr, width * 24);
    lv_disp_drv_init(&driver);
    driver.hor_res = width;
    driver.ver_res = height;
    driver.draw_buf = &buf;
    driver.flush_cb = flush;
    lv_disp_drv_register(&driver);
    lv_indev_drv_init(&input);
    input.type = LV_INDEV_TYPE_POINTER;
    input.read_cb = [](lv_indev_drv_t *, lv_indev_data_t *data) { *data = mouse; };
    lv_indev_drv_register(&input);
    initDisplay(!live);
    mac::initResults(live);
}

void frame(uint32_t ms) {
    static uint64_t lastDraw = 0;
    clockMs += ms;
    lv_tick_inc(ms);
    lv_timer_handler();
    const auto before = scanner.phase;
    const auto action = takeAction();
    const uint32_t now = clockMs * (live ? 1 : 30) / 1000;
    scanner.tick(now, action);
    if (scanner.journey.empty() && !scanner.busy()) latest = {};
    if (!lastDraw || clockMs - lastDraw >= 80 || before != scanner.phase || action != Action::None) {
        mac::updateResults(scanner, latest);
        scanner.render(now, "", live ? mac::notice() : nullptr);
        lastDraw = clockMs;
    }
}

void check(bool ok, const char *description) {
    if (!ok) {
        std::fprintf(stderr, "Simulator check failed: %s\n", description);
        std::exit(1);
    }
}

void advance(unsigned ms) {
    for (unsigned i = 0; i < ms; i += 10) frame(10);
}

void tap(int x, int y) {
    mouse.point = {lv_coord_t(x), lv_coord_t(y)};
    mouse.state = LV_INDEV_STATE_PRESSED;
    advance(90);
    mouse.state = LV_INDEV_STATE_RELEASED;
    advance(120);
}

void snapshot(const char *name) {
    // Save LVGL's actual RGB565 output, including the same font metrics as the board.
    auto *surface = SDL_CreateRGBSurfaceWithFormatFrom(pixels.data(), width, height,
        16, width * 2, SDL_PIXELFORMAT_RGB565);
    check(surface && SDL_SaveBMP(surface, name) == 0, "save framebuffer");
    SDL_FreeSurface(surface);
}

void exercise() {
    advance(150);
    snapshot("ready.bmp");
    for (int i = 1; i <= 3; ++i) {
        tap(428, 137);
        check(scanner.phase == Phase::Bluetooth, "start BLE");
        advance(900);
        check(scanner.phase == Phase::Wifi, "switch to Wi-Fi");
        advance(950);
        check(scanner.journey.summary().stops == size_t(i), "record one stop");
        tap(428, 137);
        check(!scanner.busy(), "ignore tap during cooldown");
        advance(4000);
    }
    auto result = scanner.journey.summary();
    check(result.repeatBle == 2 && result.repeatWifi == 1, "three-stop matches");
    snapshot("matches.bmp");
    tap(101, 95);
    check(mac::viewingResults(), "open BLE list");
    snapshot("devices.bmp");
    tap(150, 63);
    snapshot("sighting.bmp");
    tap(495, 214);
    tap(37, 21);
    tap(250, 23);
    snapshot("wifi.bmp");
    tap(418, 22);
    snapshot("archive.bmp");
    tap(37, 21);
    check(!mac::viewingResults(), "return to dashboard");
    failNext = true;
    tap(428, 137);
    advance(1900);
    check(scanner.phase == Phase::Failed && scanner.journey.summary().ble == result.ble,
          "discard partial scan");
    snapshot("failed.bmp");
    tap(450, 210);
    snapshot("clear.bmp");
    tap(430, 135);
    check(!scanner.journey.empty(), "cancel clear");
    tap(450, 210);
    tap(450, 210);
    check(scanner.journey.empty() && scanner.phase == Phase::Ready, "confirm clear");
    tap(451, 22);
    tap(98, 212);
    snapshot("delete.bmp");
    tap(120, 193);
    std::vector<mac::Sighting> rows;
    check(mac::journal.list(true, rows) && !rows.empty(), "cancel keeps history");
    tap(98, 212);
    tap(396, 191);
    check(mac::journal.list(true, rows) && rows.empty() && !mac::viewingResults(), "delete history");
    scanner.offline();
    advance(120);
    tap(428, 137);
    check(scanner.phase == Phase::Offline, "offline input disabled");
    snapshot("offline.bmp");
    std::puts("Touchscreen checks passed");
}

// The local preview requests a frame with an optional tap in display coordinates.
void stream() {
    advance(150);
    auto last = SDL_GetTicks();
    int x, y;
    while (std::scanf("%d %d", &x, &y) == 2) {
        const auto now = SDL_GetTicks();
        const auto elapsed = now - last;
        last = now;
        if (elapsed > 1000) frame(elapsed);
        else advance(elapsed);
        if (x >= 0 && x < width && y >= 0 && y < height) tap(x, y);
        if (std::fwrite(pixels.data(), sizeof(lv_color_t), pixels.size(), stdout) != pixels.size()) break;
        std::fflush(stdout);
    }
}

void runWindow(bool test, bool scanOnLaunch) {
    auto *window = SDL_CreateWindow(live ? "Sentinel | Mac radios" : "Sentinel | Demo", SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED, width * magnification, height * magnification, SDL_WINDOW_SHOWN);
    check(window, SDL_GetError());
    auto *renderer = SDL_CreateRenderer(window, -1, 0);
    check(renderer, SDL_GetError());
    auto *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB565,
        SDL_TEXTUREACCESS_STREAMING, width, height);
    check(texture, SDL_GetError());
    uint32_t previous = SDL_GetTicks();
    bool running = true;
    while (running) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT ||
                (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE)) running = false;
            if (!live && event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_f) failNext = true;
        }
        int x, y;
        const bool down = SDL_GetMouseState(&x, &y) & SDL_BUTTON_LMASK;
        mouse.point = {lv_coord_t(x / magnification), lv_coord_t(y / magnification)};
        mouse.state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        const uint32_t now = SDL_GetTicks();
        if (scanOnLaunch && clockMs >= 500 && (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS)) {
            scanner.tick(clockMs / 1000, Action::Scan);
            scanOnLaunch = false;
        }
        frame(now - previous);
        previous = now;
        check(SDL_UpdateTexture(texture, nullptr, pixels.data(), width * 2) == 0, "update texture");
        check(SDL_RenderCopy(renderer, texture, nullptr, nullptr) == 0, "copy texture");
        if (test && clockMs >= 150) {
            uint16_t pixel = 0;
            SDL_Rect sample{350 * magnification, 120 * magnification, 1, 1};
            check(SDL_RenderReadPixels(renderer, &sample, SDL_PIXELFORMAT_RGB565, &pixel, 2) == 0 &&
                  pixel == lv_color_hex(0x60e6b3).full, "scan button colour");
            running = false;
        }
        SDL_RenderPresent(renderer);
        SDL_Delay(8);
    }
    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
}
}  // namespace

namespace watch::radio {
bool start() {
    if (live) return mac::start();
    started = clockMs;
    return true;
}

Phase poll(Stop &sample) {
    if (live) return mac::poll(sample, latest);
    const auto elapsed = clockMs - started;
    if (elapsed < 850) return Phase::Bluetooth;
    sample.ble.add(1);
    sample.ble.add(2);
    if (elapsed < 1700) return Phase::Wifi;
    if (failNext) {
        failNext = false;
        return Phase::Failed;
    }
    const auto base = 100 + 100 * fixture;
    for (unsigned i = 0; i < 9 + fixture % 5; ++i) sample.ble.add(base + i);
    sample.wifi.add(3);
    for (unsigned i = 0; i < 4 + fixture % 4; ++i) sample.wifi.add(base + i);
    latest = {};
    const auto now = std::time(nullptr);
    for (size_t i = 0; i < sample.ble.count; ++i)
        latest.ble.push_back({sample.ble.tokens[i], i == 0 ? "Demo headphones" : "", -48 - int(i),
                              0, "Connectable / TX -8 dBm / Company 0000", now});
    for (size_t i = 0; i < sample.wifi.count; ++i)
        latest.wifi.push_back({sample.wifi.tokens[i], "Demo network", -55 - int(i), 6,
                               "2.4 GHz / Ch 6 / Noise -92 dBm", now});
    latest.place = {51.507, -0.128, 120};
    mac::journal.save(latest, now);
    ++fixture;
    return Phase::Ready;
}

void forget() {
    if (live) mac::forget();
    else fixture = 0;
}
}  // namespace watch::radio

int main(int argc, char **argv) {
    const bool test = argc == 2 && std::strcmp(argv[1], "--test") == 0;
    const bool renderTest = argc == 2 && std::strcmp(argv[1], "--render-test") == 0;
    const bool preview = argc == 2 && std::strcmp(argv[1], "--stream") == 0;
    const bool demo = argc == 2 && std::strcmp(argv[1], "--demo") == 0;
    live = !test && !renderTest && !preview && !demo;
    if (test || renderTest || preview) {
        SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    }
#ifdef __APPLE__
    else {
        uint32_t displays = 0;
        const auto session = CGSessionCopyCurrentDictionary();
        const bool desktop = session && CGGetActiveDisplayList(0, nullptr, &displays) == kCGErrorSuccess && displays;
        if (session) CFRelease(session);
        if (!desktop) {
            std::fputs("No desktop display available. Use make preview instead.\n", stderr);
            return 1;
        }
    }
#endif
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "SDL startup failed: %s\n", SDL_GetError());
        return 1;
    }
    if (live ? !mac::openJournal() : !mac::journal.open(":memory:")) {
        std::fputs("Cannot open Sentinel history.\n", stderr);
        return 1;
    }
    init();
    if (test) exercise();
    else if (preview) stream();
    else runWindow(renderTest, live && argc == 2 && std::strcmp(argv[1], "--scan-once") == 0);
    SDL_Quit();
}
