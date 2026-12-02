#include "cameraService.h"

#include "configService.h"
#include "generated/target.h"

void cameraServiceRadioBegin()
{
    // The target's levels: the same dBm is a different esp_power_level_t
    // ordinal on each part, so they are generated.
    cameraStackRadioBegin(CB_BLE_TX_POWER_LEVEL, CB_BLE_TX_POWER_SETUP_LEVEL);
}

void cameraServiceBegin()
{
    cameraStackBegin(configRuntime());
}
