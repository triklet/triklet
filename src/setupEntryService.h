#pragma once

#include <stdint.h>

#include "OsdFormatter.h"
#include "SetupEntry.h"

void setupEntryBegin(uint32_t now);

bool requestSetupEntry(SetupAuthority a, uint32_t now);

void setupEntryUpdate(uint32_t now);

bool setupEntryRecord(EntryRecord &out);

bool setupEntryEligible();

bool setupEntryShow(uint32_t now, OsdElements &out);
