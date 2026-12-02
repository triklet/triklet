#pragma once

#include <stdint.h>

// The only product restart: after a selected update image or a completed
// Factory Reset erase. Called each SETUP pass on the loop task; once `due`, the
// bridge restarts after the page has had time to be told.
void bridgeRestartPump(bool due, uint32_t now);
