#include "configService.h"

#include "ConfigRuntime.h"
#include "DetailStore.h"
#include "PairPersist.h"

namespace
{
ConfigRuntime gRuntime;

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

bool cameraPairingWouldReplaceSet()
{
    return gRuntime.pairingWouldReplaceStoredSet();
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
