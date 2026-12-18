#pragma once

#include <stddef.h>
#include <stdint.h>

#include "WifiPageRoutes.h"

bool wifiUploadBegin();
void wifiUploadData(const uint8_t *data, size_t len);
void wifiUploadInterrupted();
void wifiUploadEnd(WifiAnswer &answer);

const char *wifiApName();
void wifiApUp(const char *ssid, const char *ip);
void wifiApFailed();
