#include "journal.h"
#include <lvgl.h>
#include <cstdio>
#include <algorithm>

namespace mac {
namespace {
constexpr uint32_t bg = 0x090e11, line = 0x263236, white = 0xf4f8f8, muted = 0xa1b3b9;
constexpr uint32_t mint = 0x60e6b3, blue = 0x73baff, amber = 0xffc266;
constexpr size_t pageSize = 4;
enum class View { Home, List, Detail, Confirm };
enum class Command { None, Home, Back, Ble, Wifi, Archive, Toggle, Prev, Next, Delete, Erase, Map,
                     Row0, Row1, Row2, Row3 };
View view = View::Home;
Command command = Command::None;
bool bluetooth, archive, error, live;
size_t page, entry;
lv_obj_t *panel, *homeButtons[3];
std::vector<Sighting> rows, visits;
time_t nextExpiry;
const auto *small = &lv_font_montserrat_14;
const auto *large = &lv_font_montserrat_20;

lv_obj_t *box(lv_obj_t *parent, int x, int y, int w, int h, uint32_t colour) {
    auto *obj = lv_obj_create(parent);
    lv_obj_remove_style_all(obj);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_size(obj, w, h);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_bg_opa(obj, colour ? LV_OPA_COVER : LV_OPA_TRANSP, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(colour), 0);
    return obj;
}

lv_obj_t *text(lv_obj_t *parent, int x, int y, int w, const char *value, uint32_t colour = white,
               const lv_font_t *font = &lv_font_montserrat_16) {
    auto *obj = lv_label_create(parent);
    lv_obj_set_pos(obj, x, y);
    lv_obj_set_width(obj, w);
    lv_obj_set_style_text_font(obj, font, 0);
    lv_obj_set_style_text_color(obj, lv_color_hex(colour), 0);
    lv_label_set_long_mode(obj, LV_LABEL_LONG_DOT);
    lv_obj_set_height(obj, lv_font_get_line_height(font));
    lv_label_set_text(obj, value);
    return obj;
}

void onClick(lv_event_t *event) {
    command = static_cast<Command>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(event)));
}

lv_obj_t *button(lv_obj_t *parent, int x, int y, int w, int h, const char *caption,
                 Command cmd, uint32_t colour = line, uint32_t ink = white) {
    auto *obj = box(parent, x, y, w, h, colour);
    lv_obj_set_style_radius(obj, 6, 0);
    lv_obj_set_style_bg_color(obj, lv_color_hex(0x395059), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(obj, LV_OPA_COVER, LV_STATE_PRESSED);
    if (cmd == Command::None) lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
    else lv_obj_add_event_cb(obj, onClick, LV_EVENT_CLICKED, reinterpret_cast<void *>(cmd));
    if (caption) {
        auto *label = text(obj, 0, 0, w, caption, cmd == Command::None ? muted : ink);
        lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(label);
    }
    return obj;
}

std::string stamp(time_t when, int offset) {
    auto local = when + offset;
    tm value{};
    gmtime_r(&local, &value);
    char result[64];
    std::strftime(result, sizeof result, "%a %d %b %Y  %H:%M:%S", &value);
    return result;
}

std::string name(const Device &d) {
    if (d.name.empty()) return bluetooth ? "Unnamed BLE" : "Hidden Wi-Fi";
    std::string result;
    for (unsigned char c : d.name) {
        if ((c & 0xc0) != 0x80) result += c >= 32 && c < 127 ? char(c) : '?';
    }
    return result;
}

std::string id(const Device &d) {
    char result[16];
    std::snprintf(result, sizeof result, "#%06X", unsigned(d.token & 0xffffff));
    return result;
}

std::string signal(const Device &d) {
    return d.rssi ? std::to_string(d.rssi) + " dBm" : "Unknown";
}

void nav(size_t index, size_t total) {
    button(panel, 410, 195, 52, 40, LV_SYMBOL_LEFT, index ? Command::Prev : Command::None);
    button(panel, 472, 195, 52, 40, LV_SYMBOL_RIGHT, index + 1 < total ? Command::Next : Command::None);
    std::string counter = std::to_string(total ? index + 1 : 0) + " / " + std::to_string(total);
    auto *label = text(panel, 278, 206, 120, counter.c_str(), white);
    lv_obj_set_style_text_align(label, LV_TEXT_ALIGN_RIGHT, 0);
}

void showList(const watch::Scanner &scanner, const Results &latest) {
    button(panel, 10, 4, 48, 38, LV_SYMBOL_LEFT, Command::Home);
    button(panel, 68, 4, 137, 38, "Bluetooth LE", Command::Ble, bluetooth ? blue : line, bluetooth ? bg : white);
    button(panel, 210, 4, 92, 38, "Wi-Fi", Command::Wifi, bluetooth ? line : mint, bluetooth ? white : bg);
    button(panel, 316, 4, 209, 38, archive ? "Show last scan" : "Show 7-day history",
           Command::Toggle, line, amber);
    if (rows.empty()) {
        const auto *warning = bluetooth ? latest.bleIssue : latest.wifiIssue;
        const char *empty = archive ? "No sightings in the last 7 days" :
            (warning ? warning : "No signals in the last scan");
        text(panel, 24, 105, 490, error ? "History unavailable" : empty, muted, large);
    }
    const auto pages = (rows.size() + pageSize - 1) / pageSize;
    if (page >= pages) page = 0;
    for (size_t i = 0; i < pageSize && page * pageSize + i < rows.size(); ++i) {
        const auto &r = rows[page * pageSize + i];
        const auto &d = r.device;
        auto *row = button(panel, 10, 47 + int(i) * 36, 516, 35, nullptr,
                           Command(int(Command::Row0) + int(i)), i % 2 ? 0x111c20 : bg);
        text(row, 5, 8, 202, name(d).c_str());
        text(row, 214, 9, 86, id(d).c_str(), bluetooth ? blue : mint, small);
        text(row, 307, 9, 90, signal(d).c_str(), muted, small);
        const auto h = history(scanner.journey, bluetooth, d.token);
        std::string count = archive ? std::to_string(r.count) + (r.count == 1 ? " scan" : " scans")
                                    : std::string{h.marks[0], ' ', ' ', h.marks[1], ' ', ' ', h.marks[2]};
        text(row, 400, 9, 90, count.c_str(), h.hits == 3 ? amber : white, small);
        text(row, 494, 8, 20, LV_SYMBOL_RIGHT, muted);
    }
    if (archive) {
        button(panel, 10, 195, 176, 40, LV_SYMBOL_TRASH "  Delete history", Command::Delete, line, amber);
        text(panel, 202, 206, 120, ("7 days: " + std::to_string(rows.size())).c_str(), muted, small);
    } else {
        const std::string count = "Last scan: " + std::to_string(rows.size()) + "   /   Stops 1 2 3";
        text(panel, 16, 206, 260, count.c_str(), muted, small);
    }
    nav(page, pages);
}

void showDetail() {
    const auto &s = visits[entry];
    const auto &d = s.device;
    button(panel, 10, 4, 48, 38, LV_SYMBOL_LEFT, Command::Back);
    text(panel, 72, 10, 338, name(d).c_str(), white, large);
    text(panel, 420, 13, 110, id(d).c_str(), bluetooth ? blue : mint);
    const auto local = stamp(d.seen, s.offset);
    const int minutes = std::abs(s.offset) / 60;
    char zone[40];
    std::snprintf(zone, sizeof zone, " UTC%c%02d:%02d", s.offset < 0 ? '-' : '+', minutes/60, minutes%60);
    text(panel, 16, 54, 368, (local + zone).c_str(), white);
    text(panel, 417, 54, 110, signal(d).c_str(), mint);
    char place[100] = "Scan location unavailable";
    if (s.place.accuracy >= 0)
        std::snprintf(place, sizeof place, "Mac: %.3f, %.3f   +/- %d m",
                      s.place.latitude, s.place.longitude, s.place.accuracy);
    text(panel, 16, 85, 506, place, muted);
    auto *detail = text(panel, 16, 116, 504, d.info.empty() ? "No further radio details" : d.info.c_str(), white);
    lv_label_set_long_mode(detail, LV_LABEL_LONG_SCROLL_CIRCULAR);
    const auto &first = visits.back();
    const auto &last = visits.front();
    text(panel, 16, 148, 510, ("First   " + stamp(first.device.seen, first.offset)).c_str(), muted, small);
    text(panel, 16, 169, 510, ("Last    " + stamp(last.device.seen, last.offset)).c_str(), muted, small);
    if (live) button(panel, 10, 195, 168, 40, LV_SYMBOL_GPS "  Map", Command::Map, line, mint);
    else text(panel, 16, 206, 250, "Sightings   /   Latest first", muted, small);
    nav(entry, visits.size());
}

void loadRows(const watch::Scanner &scanner, const Results &latest) {
    rows.clear();
    visits.clear();
    error = !journal.expire(std::time(nullptr));
    if (archive) {
        if (!error) error = !journal.list(bluetooth, rows);
        return;
    }
    for (const auto &d : bluetooth ? latest.ble : latest.wifi)
        rows.push_back({d, latest.place});
    std::sort(rows.begin(), rows.end(), [&](const auto &a, const auto &b) {
        const auto rank = [&](const Device &d) {
            return std::make_pair(history(scanner.journey, bluetooth, d.token).hits, d.rssi ? d.rssi : -128);
        };
        return rank(a.device) > rank(b.device);
    });
}
}  // namespace

void initResults(bool isLive) {
    live = isLive;
    auto *root = lv_scr_act();
    text(root, 149, 14, 220, isLive ? "LIVE   /   Mac radios" : "DEMO   /   30x time",
         isLive ? mint : amber, small);
    for (int i = 0; i < 2; ++i) {
        auto *row = button(root, 8, 77 + i * 46, 308, 44, nullptr, i ? Command::Wifi : Command::Ble, 0);
        text(row, 294, 13, 14, LV_SYMBOL_RIGHT, muted, small);
        homeButtons[i] = row;
    }
    homeButtons[2] = button(root, 391, 3, 134, 37, LV_SYMBOL_LIST "  History", Command::Archive);
    panel = box(root, 0, 0, watch::width, watch::height, bg);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_HIDDEN);
}

bool viewingResults() { return view != View::Home; }

void updateResults(watch::Scanner &scanner, Results &latest) {
    const auto now = std::time(nullptr);
    const bool expired = now >= nextExpiry;
    if (expired) {
        nextExpiry = now + 60;
        if (view == View::Home) journal.expire(now);
    }
    for (auto *btn : homeButtons) {
        if (scanner.busy()) lv_obj_clear_flag(btn, LV_OBJ_FLAG_CLICKABLE);
        else lv_obj_add_flag(btn, LV_OBJ_FLAG_CLICKABLE);
    }
    if (command == Command::None && (!expired || view == View::Home)) return;
    if (scanner.busy()) { command = Command::None; return; }
    const auto action = command;
    command = Command::None;
    if (action == Command::Map && view == View::Detail && entry < visits.size()) {
        openMap(bluetooth, visits[entry].device.token);
        return;
    }
    if (action == Command::Home) view = View::Home;
    else if (action == Command::Delete) view = View::Confirm;
    else if (action == Command::Erase) {
        error = !journal.erase();
        if (!error) {
            scanner.tick(0, watch::Action::Clear);
            resetKey();
            latest = {};
            view = View::Home;
        }
    } else if (action == Command::Prev || action == Command::Next) {
        auto &index = view == View::Detail ? entry : page;
        if (action == Command::Prev && index) --index;
        else if (action == Command::Next) ++index;
    } else if (action >= Command::Row0) {
        const auto index = page * pageSize + int(action) - int(Command::Row0);
        if (index < rows.size()) {
            const auto &row = rows[index];
            if (!journal.sightings(bluetooth, row.device.token, visits) || visits.empty())
                visits = {row};
            entry = 0;
            view = View::Detail;
        }
    } else {
        if (action != Command::Back && action != Command::None) page = 0;
        if (view == View::Home) archive = action == Command::Archive;
        if (action == Command::Toggle) archive = !archive;
        if (action == Command::Ble || action == Command::Archive) bluetooth = true;
        if (action == Command::Wifi) bluetooth = false;
        view = View::List;
        loadRows(scanner, latest);
    }
    lv_obj_clean(panel);
    if (view == View::Home) {
        rows.clear();
        visits.clear();
        lv_obj_add_flag(panel, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_HIDDEN);
    if (view == View::List) showList(scanner, latest);
    else if (view == View::Detail) showDetail();
    else {
        text(panel, 22, 26, 490, "Delete all history?", white, large);
        text(panel, 22, 76, 490, "All sightings, scan locations and current stops", muted);
        text(panel, 22, 101, 490, "will be removed from this Mac.", muted);
        if (error) text(panel, 22, 130, 470, "Could not delete history", amber);
        button(panel, 22, 165, 230, 52, "Cancel", Command::Back);
        button(panel, 268, 165, 246, 52, "Delete history", Command::Erase, amber, bg);
    }
}
}  // namespace mac
