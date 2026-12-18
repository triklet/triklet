#pragma once

#include <stddef.h>
#include <stdint.h>

#include "UpdateTransaction.h"

void firmwareUpdateBegin();

bool firmwareUploadBegin();
void firmwareUploadData(const uint8_t *data, size_t len);
void firmwareUploadEnd();
void firmwareUploadInterrupted();

void firmwareUpdateConfirm();
void firmwareUpdateCancel();

UpdateStatus firmwareUploadStatus();
UpdateStatus firmwareUpdateStatus();

bool firmwareUpdateSelected();
