#include "relay.h"
#include <Arduino.h>
#include <esp_gatts_api.h>
#include <atomic>

namespace relay {
namespace {
// 88648A40-1BF2-49D0-AFCC-2115DEBE1D01, characteristic ends in 02.
uint8_t service[] = {1, 0x1d, 0xbe, 0xde, 0x15, 0x21, 0xcc, 0xaf,
                     0xd0, 0x49, 0xf2, 0x1b, 0x40, 0x8a, 0x64, 0x88};
esp_gatt_if_t server;
uint16_t valueHandle, cursor;
uint16_t payload = 20;
std::atomic<int> client{-1};
std::atomic<bool> configured{false}, advertising{false}, pending{false}, bonded{false};
std::atomic<uint32_t> until{0}, passkey{UINT32_MAX}, activity{0};
bool pairing() { return until && int32_t(until - millis()) > 0; }

void disconnect() {
    if (client >= 0) esp_ble_gatts_close(server, client);
}

void gatt(esp_gatts_cb_event_t event, esp_gatt_if_t interface, esp_ble_gatts_cb_param_t *p) {
    switch (event) {
    case ESP_GATTS_REG_EVT: {
        if (p->reg.status != ESP_GATT_OK) return;
        server = interface;
        esp_gatt_srvc_id_t id{};
        id.is_primary = true;
        id.id.uuid.len = ESP_UUID_LEN_128;
        std::memcpy(id.id.uuid.uuid.uuid128, service, 16);
        esp_ble_gatts_create_service(server, &id, 4);
        break;
    }
    case ESP_GATTS_CREATE_EVT: {
        if (p->create.status != ESP_GATT_OK) return;
        esp_bt_uuid_t uuid = p->create.service_id.id.uuid;
        uuid.uuid.uuid128[0] = 2;
        esp_ble_gatts_start_service(p->create.service_handle);
        esp_attr_control_t mode{ESP_GATT_RSP_BY_APP};
        esp_ble_gatts_add_char(p->create.service_handle, &uuid,
            ESP_GATT_PERM_READ_ENC_MITM | ESP_GATT_PERM_WRITE_ENC_MITM,
            ESP_GATT_CHAR_PROP_BIT_READ | ESP_GATT_CHAR_PROP_BIT_WRITE, nullptr, &mode);
        break;
    }
    case ESP_GATTS_ADD_CHAR_EVT: {
        if (p->add_char.status != ESP_GATT_OK) return;
        valueHandle = p->add_char.attr_handle;
        esp_ble_adv_data_t adv{};
        adv.service_uuid_len = 16;
        adv.p_service_uuid = service;
        adv.flag = ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT;
        esp_ble_gap_config_adv_data(&adv);
        break;
    }
    case ESP_GATTS_CONNECT_EVT:
        advertising = false;
        if (client >= 0 || (!pairing() && !bonded)) {
            esp_ble_gatts_close(interface, p->connect.conn_id);
            return;
        }
        client = p->connect.conn_id;
        cursor = 0;
        payload = 20;
        activity = millis();
        esp_ble_set_encryption(p->connect.remote_bda, ESP_BLE_SEC_ENCRYPT_MITM);
        break;
    case ESP_GATTS_MTU_EVT:
        payload = std::min<uint16_t>(180, p->mtu.mtu - 3);
        break;
    case ESP_GATTS_DISCONNECT_EVT:
        if (p->disconnect.conn_id == client) {
            client = -1;
            passkey = UINT32_MAX;
        }
        break;
    case ESP_GATTS_READ_EVT: {
        const auto &r = p->read;
        esp_gatt_rsp_t rsp{};
        auto &v = rsp.attr_value;
        v.handle = valueHandle;
        const bool ok = r.conn_id == client && r.handle == valueHandle && !r.offset && (bonded || pairing());
        if (ok) {
            activity = millis();
            v.len = read(cursor, v.value, payload);
            if (!v.len && !cursor) pending = false;
        }
        esp_ble_gatts_send_response(server, r.conn_id, r.trans_id, ok ? ESP_GATT_OK : ESP_GATT_READ_NOT_PERMIT, &rsp);
        break;
    }
    case ESP_GATTS_WRITE_EVT: {
        const auto &w = p->write;
        bool ok = false;
        if (w.conn_id == client && w.handle == valueHandle && !w.is_prep && !w.offset && (bonded || pairing())) {
            activity = millis();
            if (w.len == 2) {
                cursor = w.value[0] | (uint16_t(w.value[1]) << 8);
                ok = cursor < sizeof(watch::Packet);
            } else if (w.len == 8) {
                uint64_t nonce;
                std::memcpy(&nonce, w.value, 8);
                ok = ack(nonce);
                cursor = 0;
            }
        }
        if (w.need_rsp) esp_ble_gatts_send_response(server, w.conn_id, w.trans_id,
            ok ? ESP_GATT_OK : ESP_GATT_WRITE_NOT_PERMIT, nullptr);
        break;
    }
    default: break;
    }
}
}  // namespace

void gap(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *data) {
    switch (event) {
    case ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT:
        configured = data->adv_data_cmpl.status == ESP_BT_STATUS_SUCCESS;
        break;
    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
        advertising = data->adv_start_cmpl.status == ESP_BT_STATUS_SUCCESS;
        break;
    case ESP_GAP_BLE_SEC_REQ_EVT:
        esp_ble_gap_security_rsp(data->ble_security.ble_req.bd_addr, pairing() || bonded);
        break;
    case ESP_GAP_BLE_PASSKEY_NOTIF_EVT:
        if (pairing()) passkey = data->ble_security.key_notif.passkey;
        else disconnect();
        break;
    case ESP_GAP_BLE_AUTH_CMPL_EVT: {
        const auto &a = data->ble_security.auth_cmpl;
        if (a.success && (a.auth_mode & ESP_LE_AUTH_REQ_SC_MITM_BOND) == ESP_LE_AUTH_REQ_SC_MITM_BOND) {
            bonded = true;
            until = 0;
        } else disconnect();
        passkey = UINT32_MAX;
        break;
    }
    default: break;
    }
}

bool init() {
    uint8_t auth = ESP_LE_AUTH_REQ_SC_MITM_BOND, io = ESP_IO_CAP_OUT;
    uint8_t accept = ESP_BLE_ONLY_ACCEPT_SPECIFIED_AUTH_ENABLE;
    bonded = esp_ble_get_bond_device_num() > 0;
    uint8_t keys = ESP_BLE_ENC_KEY_MASK | ESP_BLE_ID_KEY_MASK;
    return esp_ble_gap_set_security_param(ESP_BLE_SM_AUTHEN_REQ_MODE, &auth, 1) == ESP_OK &&
        esp_ble_gap_set_security_param(ESP_BLE_SM_IOCAP_MODE, &io, 1) == ESP_OK &&
        esp_ble_gap_set_security_param(ESP_BLE_SM_ONLY_ACCEPT_SPECIFIED_SEC_AUTH, &accept, 1) == ESP_OK &&
        esp_ble_gap_set_security_param(ESP_BLE_SM_SET_INIT_KEY, &keys, 1) == ESP_OK &&
        esp_ble_gap_set_security_param(ESP_BLE_SM_SET_RSP_KEY, &keys, 1) == ESP_OK &&
        esp_ble_gatts_register_callback(gatt) == ESP_OK && esp_ble_gatts_app_register(1) == ESP_OK;
}

void changed() { pending = true; }
void pair() { if (configured) until = millis() + 60000; }

void poll() {
    if (!configured) return;
    static uint32_t last;
    if (millis() - last < 500) return;
    last = millis();
    if (client >= 0) {
        if ((!pairing() && !bonded) || millis() - activity > 65000) disconnect();
        return;
    }
    if (pairing() || (bonded && pending)) {
        if (advertising) return;
        esp_ble_adv_params_t params{};
        params.adv_int_min = 320;
        params.adv_int_max = 480;
        params.adv_type = ADV_TYPE_IND;
        params.own_addr_type = BLE_ADDR_TYPE_PUBLIC;
        params.channel_map = ADV_CHNL_ALL;
        params.adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY;
        if (esp_ble_gap_start_advertising(&params) == ESP_OK) advertising = true;
    } else if (advertising) {
        esp_ble_gap_stop_advertising();
        advertising = false;
    }
}

const char *notice() {
    static char code[40];
    if (!pairing()) return nullptr;
    if (passkey == UINT32_MAX) return "Pairing open for 60 seconds";
    std::snprintf(code, sizeof code, "Pairing code: %06u", unsigned(passkey));
    return code;
}
}  // namespace relay
