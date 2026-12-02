#pragma once

// The binding as the receiver gives it: no modem sleep at start, which Ble
// reads, and both transmit levels at +9 dBm, which the receiver passes to
// cameraStackRadioBegin(). The levels are named, not numbered: the same dBm
// is a different esp_power_level_t on each chip.
#include "esp_bt.h"

#define CB_BLE_TX_POWER_LEVEL ESP_PWR_LVL_P9
#define CB_BLE_TX_POWER_SETUP_LEVEL ESP_PWR_LVL_P9
#define CB_BLE_SLEEP_AT_INIT 0
