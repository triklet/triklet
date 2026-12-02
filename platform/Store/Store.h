#pragma once

#include "BlobStore.h"

// BlobStore.h's functions over the ESP32's NVS, namespace `cb`; lib/Config
// stays platform-free. It never initialises or erases the partition: the
// Arduino core does, and its whole-partition erase takes pairings, config and
// NimBLE bonds together.

// While closed, blobWrite() and blobErase() refuse and touch nothing. Open at
// start; a build that confines its writes to one window closes it at boot and
// opens it only inside that window. Reads are never gated.
void storeWritesAllow(bool allow);
