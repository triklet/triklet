#include "firmwareVersion.h"

#include "build_commit.h"
#include "releaseVersion.h"

const char *firmwareVersion()
{
    return CB_VERSION " (" CB_BUILD_COMMIT ")";
}
