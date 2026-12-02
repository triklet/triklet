#include "configService.h"

#include "ConfigRuntime.h"
#include "DetailStore.h"
#include "PairPersist.h"

namespace
{

// The third store, the bonds NimBLE holds, is asked during begin(), so the
// stack is up first (setup(), src/main.cpp).
ConfigRuntime gRuntime;

// The cameras' connection details, beside the documents and not in them.
DetailStore gDetails;

} // namespace

void configBegin()
{
    gRuntime.begin();
    gDetails.begin();
}

const ConfigDocument &configDocument()
{
    return gRuntime.document();
}

const PairSet &configPairs()
{
    return gRuntime.pairs();
}

LoadResult configLoadResult()
{
    return gRuntime.configResult();
}

LoadResult pairLoadResult()
{
    return gRuntime.pairResult();
}

const Reconciliation &configReconciliation()
{
    return gRuntime.reconciliation();
}

ConfigRuntime &configRuntime()
{
    return gRuntime;
}

// Camera's persistence and its drivers' details (PairPersist.h, CameraDetails.h),
// on this runtime and this detail store.
bool cameraPersistPaired(CameraRecord &record)
{
    return gRuntime.persistPaired(record);
}

void cameraReleaseBond(const CameraRecord &record)
{
    gRuntime.releaseBond(record);
}

bool cameraMakeRoomForBond(const CameraRecord &record)
{
    return gRuntime.makeRoomForBond(record);
}

bool cameraStoredDetails(const CameraRecord &record, CameraDetails &out)
{
    return gDetails.stored(record, out);
}

void cameraLearnedDetails(uint8_t slot, const CameraDetails &details)
{
    gDetails.learned(slot, details);
}

void cameraDetailsEnterSetup()
{
    gDetails.enterSetup();
}
