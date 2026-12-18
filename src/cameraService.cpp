#include "cameraService.h"

#include "configService.h"
#include "generated/target.h"

void cameraServiceRadioBegin()
{
    cameraStackRadioBegin(CB_BLE_TX_POWER_LEVEL, CB_BLE_TX_POWER_SETUP_LEVEL);
}

void cameraServiceBegin()
{
    cameraStackBegin(configRuntime());
}
