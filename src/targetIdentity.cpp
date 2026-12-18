#include "generated/target.h"
#include "targetIdentity.h"

extern const char kTargetMarker[] __attribute__((used)) = CB_TARGET_MARKER;

const char *targetName()
{
    return kTargetMarker + sizeof(CB_TARGET_MARKER_MAGIC) - 1;
}
