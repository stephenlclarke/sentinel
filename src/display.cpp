#include "display.h"
#include <lvgl.h>
#include <cstdio>
#include <cstring>

namespace watch {
namespace {
constexpr uint32_t background = 0x090e11, line = 0x263236, white = 0xf4f8f8;
constexpr uint32_t muted = 0xa1b3b9, mint = 0x60e6b3, blue = 0x73baff, amber = 0xffc266;
const auto *small = &lv_font_montserrat_14;
const auto *normal = &lv_font_montserrat_16;
const auto *large = &lv_font_montserrat_20;
const auto *number = &lv_font_montserrat_28;

lv_obj_t *counts[4], *bars[3], *powerLabel, *progress, *status;
lv_obj_t *scan, *scanText, *clear, *clearText;
Action pending = Action::None;
bool confirming = false;

void colour(lv_obj_t *obj, uint32_t value) {
    lv_obj_set_style_text_color(obj, lv_color_hex(value), 0);
}

void fill(lv_obj_t *obj, uint32_t value) {
    lv_obj_set_style_bg_color(obj, lv_color_hex(value), 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, 0);
}

lv_obj_t *rect(int x, int y, int w, int h, uint32_t value) {
    auto *obj = lv_obj_create(lv_scr_act());
    lv_obj_remove_style_all(obj);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    fill(obj, value);
    return obj;
}

lv_obj_t *label(int x, int y, const char *text, const lv_font_t *font,
                uint32_t value, int rightWidth = 0) {
    auto *obj = lv_label_create(lv_scr_act());
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_pos(obj, x, y);
    if (rightWidth) {
        lv_obj_set_width(obj, rightWidth);
        lv_obj_set_style_text_align(obj, LV_TEXT_ALIGN_RIGHT, 0);
    }
    lv_label_set_text(obj, text);
    colour(obj, value);
    return obj;
}

void clicked(lv_event_t *event) {
    const bool primary = lv_event_get_target(event) == scan;
    if (confirming) {
        if (!primary) pending = Action::Clear;
        confirming = false;
    } else if (primary) {
        pending = Action::Scan;
    } else {
        confirming = true;
    }
}

lv_obj_t *button(int x, int y, int w, int h, lv_obj_t **text) {
    auto *obj = rect(x, y, w, h, line);
    lv_obj_set_style_radius(obj, 7, 0);
    lv_obj_set_style_bg_opa(obj, LV_OPA_70, LV_STATE_PRESSED);
    lv_obj_add_event_cb(obj, clicked, LV_EVENT_CLICKED, nullptr);
    *text = lv_label_create(obj);
    lv_obj_set_style_text_font(*text, normal, 0);
    lv_obj_center(*text);
    return obj;
}

void setButton(lv_obj_t *obj, lv_obj_t *text, const char *caption, bool enabled, uint32_t bg) {
    if (enabled) lv_obj_add_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    else lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    fill(obj, enabled ? bg : 0x172125);
    colour(text, !enabled ? muted : (bg == line ? white : background));
    lv_label_set_text(text, caption);
}

const char *message(const Summary &s, Phase phase) {
    if (confirming) return "Clear all stops and results?";
    if (phase == Phase::Offline) return "Radio unavailable. Restart required.";
    if (phase == Phase::Failed) return "Scan failed. Stop not saved.";
    if (phase == Phase::Bluetooth) return "Listening for Bluetooth LE";
    if (phase == Phase::Wifi) return "Listening for Wi-Fi beacons";
    if (s.limited) return "Scan limit reached. Partial counts.";
    if (!s.stops) return "Ready for the first stop";
    if (s.stops < 3) return "Next scan at a different place";
    if (!s.bleCompared || !s.wifiCompared) return "Incomplete radio history";
    return s.repeatBle || s.repeatWifi ? "Seen at all 3 stops. Source unknown."
                                       : "No matches across all 3 stops";
}
}  // namespace

void initDisplay(bool demo) {
    auto *root = lv_scr_act();
    lv_obj_remove_style_all(root);
    lv_obj_clear_flag(root, LV_OBJ_FLAG_SCROLLABLE);
    fill(root, background);
    const int waves[] = {8, 16, 24, 12, 6};
    for (int i = 0; i < 5; ++i) rect(16 + 5 * i, 22 - waves[i] / 2, 3, waves[i], mint);
    label(48, 10, "Sentinel", large, white);
    (void)demo;
    powerLabel = label(288, 14, "", small, muted, 232);
    rect(16, 43, 504, 1, line);
    label(16, 57, "SIGNAL", small, muted);
    label(146, 57, "Last stop", small, muted, 80);
    label(235, 57, "All 3", small, muted, 64);
    label(18, 88, LV_SYMBOL_BLUETOOTH, large, blue);
    label(47, 91, "Bluetooth LE", normal, white);
    label(16, 135, LV_SYMBOL_WIFI, large, mint);
    label(47, 138, "Wi-Fi APs", normal, white);
    rect(16, 121, 283, 1, line);
    for (int i = 0; i < 4; ++i) {
        counts[i] = label(i % 2 ? 235 : 162, 82 + 47 * (i / 2), "-", number, white, 64);
    }
    rect(318, 58, 1, 108, line);
    label(338, 57, "STOPS", small, muted);
    progress = label(435, 54, "", normal, white, 85);
    for (int i = 0; i < 3; ++i) bars[i] = rect(338 + 62 * i, 85, 58, 6, line);
    scan = button(338, 109, 182, 56, &scanText);
    rect(16, 180, 504, 1, line);
    status = label(16, 202, "", normal, muted);
    clear = button(402, 189, 118, 44, &clearText);
}

Action takeAction() {
    const auto action = pending;
    pending = Action::None;
    return action;
}

void draw(const Summary &s, Phase phase, uint32_t wait, const char *power, const char *notice) {
    const bool busy = phase == Phase::Bluetooth || phase == Phase::Wifi;
    if (!s.stops || busy) confirming = false;
    lv_label_set_text(powerLabel, power);
    lv_label_set_text_fmt(progress, "%u / 3", unsigned(s.stops));
    for (size_t i = 0; i < 3; ++i) fill(bars[i], i < s.stops ? mint : line);
    const size_t values[] = {s.ble, s.repeatBle, s.wifi, s.repeatWifi};
    const bool availableCounts[] = {s.bleAvailable, s.bleCompared, s.wifiAvailable, s.wifiCompared};
    for (int i = 0; i < 4; ++i) {
        const bool repeat = i % 2;
        const bool valid = availableCounts[i];
        if (valid) lv_label_set_text_fmt(counts[i], "%u", unsigned(values[i]));
        else lv_label_set_text(counts[i], "-");
        colour(counts[i], !valid ? muted : (repeat && values[i] ? amber : white));
    }
    char caption[32];
    const bool available = !busy && !wait && phase != Phase::Offline;
    if (confirming) std::strcpy(caption, "Cancel");
    else if (phase == Phase::Offline) std::strcpy(caption, "Offline");
    else if (busy) std::strcpy(caption, "Scanning...");
    else if (wait) std::snprintf(caption, sizeof caption, "Next in %u:%02u", unsigned(wait/60), unsigned(wait%60));
    else std::strcpy(caption, LV_SYMBOL_PLUS "  Scan here");
    setButton(scan, scanText, caption, available || confirming, confirming ? line : mint);
    setButton(clear, clearText, confirming ? "Confirm" : LV_SYMBOL_TRASH "  Clear",
              s.stops && !busy, confirming ? amber : line);
    lv_label_set_text(status, notice && !confirming ? notice : message(s, phase));
    colour(status, notice || phase == Phase::Failed || phase == Phase::Offline || confirming ||
           s.limited || s.repeatBle || s.repeatWifi ? amber : muted);
}
}  // namespace watch
