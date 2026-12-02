#pragma once

#include <stddef.h>
#include <stdint.h>

#include "WifiPageRoutes.h"

// The standalone's own requests beside the page's (WifiPageRoutes.h): the
// firmware upload and the AP.

// Server task: the firmware upload.
bool wifiUploadBegin();
void wifiUploadData(const uint8_t *data, size_t len);
void wifiUploadInterrupted();
void wifiUploadEnd(WifiAnswer &answer);

// Loop task.
const char *wifiApName();
void wifiApUp(const char *ssid, const char *ip);
// The AP or its name server did not start; called once, and nothing retries.
void wifiApFailed();
