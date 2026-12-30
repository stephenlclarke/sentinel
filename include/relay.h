#pragma once
#include "outbox.h"
#include <esp_gap_ble_api.h>

namespace relay {
bool init();
void gap(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *data);
void pair();
const char *notice();
void changed();
void poll();
// Calls from the Bluetooth stack and USB share the same journal lock.
size_t read(uint16_t offset, uint8_t *out, size_t length);
bool ack(uint64_t id);
}
