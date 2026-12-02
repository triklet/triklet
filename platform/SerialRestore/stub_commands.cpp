/*
 * SPDX-FileCopyrightText: 2019-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "generated/target.h"

#if CB_ELRS_RESTORE

#include "soc_support.h"
#include "stub_commands.h"
#include "stub_flasher.h"
#include "slip.h"

#if defined(HAS_SECURITY_INFO)
// Camera Bridge (change 3): the ROM entry points are target data, so the chip
// branch upstream spells here is one the generated header has already made.
uint32_t (* GetSecurityInfoProc)(int* pMsg, int* pnErr, uint8_t *buf) = (uint32_t (*)(int* pMsg, int* pnErr, uint8_t *buf))CB_ELRS_SECURITY_INFO_ROM;  // pMsg and pnErr unused in ROM
#if CB_ELRS_SECURITY_INFO_ROM_ECO7
extern uint32_t _rom_eco_version; // rom constant to define ECO version
uint32_t (*GetSecurityInfoProcNewEco)(int* pMsg, int* pnErr, uint8_t *buf) = (uint32_t (*)(int* pMsg, int* pnErr, uint8_t *buf))CB_ELRS_SECURITY_INFO_ROM_ECO7;  // GetSecurityInfo for C3 ECO7+
#endif

esp_command_error handle_get_security_info()
{
  uint8_t buf[SECURITY_INFO_BYTES];
  esp_command_error ret;

  #if CB_ELRS_SECURITY_INFO_ROM_ECO7
  if (_rom_eco_version >= 7)
    ret = (esp_command_error)GetSecurityInfoProcNewEco(NULL, NULL, buf);
  else
    ret = (esp_command_error)GetSecurityInfoProc(NULL, NULL, buf);
  #else
  ret = (esp_command_error)(*GetSecurityInfoProc)(NULL, NULL, buf);
  #endif
  if (ret == ESP_UPDATE_OK)
    SLIP_send_frame_data_buf(buf, sizeof(buf));
  return ret;
}
#endif
#endif