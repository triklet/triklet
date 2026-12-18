#pragma once

#include "Updater.h"

#if defined(CB_MAINT_BENCH)
#include <stdint.h>

const char *benchOtaClaimSlot();

enum class OtaBootOther : uint8_t
{
    Ok,
    NoOtherSlot,
    BadImage,
};

OtaBootOther benchOtaBootOther();
#endif
