#include "scanner.h"
#include "relay.h"
#include <Arduino.h>
#include <esp_bt.h>
#include <esp_bt_main.h>
#include <esp_gap_ble_api.h>
#include <esp_event.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <mbedtls/md.h>
#include <mbedtls/platform_util.h>
#include <atomic>
#include <cstring>
#include <mutex>

namespace watch {
namespace radio {
namespace {
enum class State { Idle, Configuring, Configured, Listening, Received, Error };
std::atomic<State> ble{State::Idle}, wifi{State::Idle};
Signals advertisements;
std::mutex guard;
uint8_t key[32];
bool keyed;
uint32_t started;
esp_ble_scan_params_t params{};

// Never copy addresses, names or advertisement payloads into the journal.
bool observe(Signals &dest, const uint8_t *address, uint8_t type, int rssi, uint8_t channel = 0) {
    uint8_t input[7] = {type};
    std::memcpy(input + 1, address, 6);
    uint8_t digest[32];
    const auto *algo = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!algo || mbedtls_md_hmac(algo, key, sizeof key, input, sizeof input, digest)) return false;
    uint64_t token;
    std::memcpy(&token, digest, sizeof token);
    dest.add(token, rssi, channel);
    return true;
}

void bleEvent(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *data) {
    relay::gap(event, data);
    std::lock_guard<std::mutex> lock(guard);
    if (event == ESP_GAP_BLE_SCAN_PARAM_SET_COMPLETE_EVT && ble == State::Configuring) {
        ble = data->scan_param_cmpl.status == ESP_BT_STATUS_SUCCESS ? State::Configured : State::Error;
    }
    if (ble != State::Listening) return;
    if (event == ESP_GAP_BLE_SCAN_START_COMPLETE_EVT &&
        data->scan_start_cmpl.status != ESP_BT_STATUS_SUCCESS) ble = State::Error;
    if (event != ESP_GAP_BLE_SCAN_RESULT_EVT) return;
    const auto &report = data->scan_rst;
    if (report.search_evt == ESP_GAP_SEARCH_INQ_RES_EVT) {
        if (!observe(advertisements, report.bda, report.ble_addr_type, report.rssi)) ble = State::Error;
    } else if (report.search_evt == ESP_GAP_SEARCH_INQ_CMPL_EVT) {
        if (report.num_dis) advertisements.truncated = true;
        ble = State::Received;
    }
}

void wifiDone(void *, esp_event_base_t, int32_t, void *event) {
    const auto *result = static_cast<wifi_event_sta_scan_done_t *>(event);
    wifi = result && result->status == 0 ? State::Received : State::Error;
}

bool startWifi() {
    wifi_scan_config_t config{};
    config.scan_type = WIFI_SCAN_TYPE_PASSIVE;
    config.scan_time.passive = 220;
    config.show_hidden = true;
    wifi = State::Listening;
    return esp_wifi_scan_start(&config, false) == ESP_OK;
}

bool collectWifi(Signals &dest) {
    uint16_t count = 0;
    if (esp_wifi_scan_get_ap_num(&count) != ESP_OK) return false;
    if (!count) return true;
    if (count > Signals::capacity) {
        count = Signals::capacity;
        dest.truncated = true;
    }
    const size_t bytes = count * sizeof(wifi_ap_record_t);
    auto *records = static_cast<wifi_ap_record_t *>(ps_malloc(bytes));
    if (!records) return false;
    bool ok = esp_wifi_scan_get_ap_records(&count, records) == ESP_OK;
    for (uint16_t i = 0; ok && i < count; ++i)
        ok = observe(dest, records[i].bssid, 0xff, records[i].rssi, records[i].primary);
    mbedtls_platform_zeroize(records, bytes);
    free(records);
    return ok;
}
}  // namespace

bool init() {
    esp_bt_controller_config_t btConfig = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    wifi_init_config_t config = WIFI_INIT_CONFIG_DEFAULT();
    config.nvs_enable = 0;
    params.scan_type = BLE_SCAN_TYPE_PASSIVE;
    params.own_addr_type = BLE_ADDR_TYPE_PUBLIC;
    params.scan_filter_policy = BLE_SCAN_FILTER_ALLOW_ALL;
    params.scan_interval = 0x80;
    params.scan_window = 0x70;
    params.scan_duplicate = BLE_SCAN_DUPLICATE_ENABLE;
    return esp_netif_init() == ESP_OK && esp_event_loop_create_default() == ESP_OK &&
        esp_wifi_init(&config) == ESP_OK && esp_wifi_set_storage(WIFI_STORAGE_RAM) == ESP_OK &&
        esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK &&
        esp_event_handler_register(WIFI_EVENT, WIFI_EVENT_SCAN_DONE, wifiDone, nullptr) == ESP_OK &&
        esp_wifi_start() == ESP_OK &&
        esp_bt_controller_init(&btConfig) == ESP_OK &&
        esp_bt_controller_enable(ESP_BT_MODE_BLE) == ESP_OK &&
        esp_bluedroid_init() == ESP_OK && esp_bluedroid_enable() == ESP_OK &&
        esp_ble_gap_register_callback(bleEvent) == ESP_OK;
}

void forget() {
    if (!keyed) return;
    std::lock_guard<std::mutex> lock(guard);
    mbedtls_platform_zeroize(key, sizeof key);
    keyed = false;
}

bool start() {
    if (!keyed) {
        esp_fill_random(key, sizeof key);
        keyed = true;
    }
    started = millis();
    wifi = State::Idle;
    ble = State::Configuring;
    if (esp_ble_gap_set_scan_params(&params) == ESP_OK) return true;
    ble = State::Idle;
    return false;
}

Phase poll(Stop &sample) {
    // A lost completion event must not let a late callback contaminate the next stop.
    if (millis() - started > 20000 || ble == State::Error) {
        {
            std::lock_guard<std::mutex> lock(guard);
            ble = State::Idle;
            advertisements.clear();
        }
        esp_ble_gap_stop_scanning();
        esp_wifi_scan_stop();
        esp_wifi_clear_ap_list();
        return Phase::Offline;
    }
    if (ble == State::Configured) {
        ble = State::Listening;
        if (esp_ble_gap_start_scanning(7) != ESP_OK) {
            ble = State::Idle;
            return Phase::Failed;
        }
    }
    if (ble == State::Received) {
        {
            std::lock_guard<std::mutex> lock(guard);
            ble = State::Idle;
            sample.ble = advertisements;
            advertisements.clear();
        }
        if (!startWifi()) {
            wifi = State::Idle;
            return Phase::Failed;
        }
    }
    if (wifi == State::Idle) return Phase::Bluetooth;
    if (wifi == State::Listening) return Phase::Wifi;
    const bool ok = wifi == State::Received && collectWifi(sample.wifi);
    esp_wifi_clear_ap_list();
    wifi = State::Idle;
    return ok ? Phase::Ready : Phase::Failed;
}
}  // namespace radio
}  // namespace watch
