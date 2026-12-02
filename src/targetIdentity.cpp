#include "generated/target.h"
#include "targetIdentity.h"

// scripts/check_marker.py checks that the built image carries it.
extern const char kTargetMarker[] __attribute__((used)) = CB_TARGET_MARKER;

const char *targetName()
{
    return kTargetMarker + sizeof(CB_TARGET_MARKER_MAGIC) - 1;
}
