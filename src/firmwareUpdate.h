#pragma once

#include <stddef.h>
#include <stdint.h>

#include "UpdateTransaction.h"

// The upload is the one exception to posted requests: as in ExpressLRS, bytes
// are written to the inactive slot on the server's task as they arrive. Only the session holder
// and the status record cross to the loop task.

// Before the server starts.
void firmwareUpdateBegin();

// Server task. Claims the session before any flash write; false when held.
// True even if the slot would not open; the status says why.
bool firmwareUploadBegin();
void firmwareUploadData(const uint8_t *data, size_t len);
void firmwareUploadEnd();
void firmwareUploadInterrupted();

// The answers to the target-mismatch warning.
void firmwareUpdateConfirm();
void firmwareUpdateCancel();

UpdateStatus firmwareUploadStatus(); // server task
UpdateStatus firmwareUpdateStatus(); // loop task: last published

// Latches true.
bool firmwareUpdateSelected();
