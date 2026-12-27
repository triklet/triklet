#include "RuntimePersist.h"

#include "ConfigRuntime.h"
#include "PairPersist.h"

ConfigRuntime *persistRuntime = nullptr;

bool cameraPersistPaired(CameraRecord &record)
{
    return persistRuntime->persistPaired(record);
}

void cameraReleaseBond(const CameraRecord &record)
{
    persistRuntime->releaseBond(record);
}

bool cameraMakeRoomForBond(const CameraRecord &record)
{
    return persistRuntime->makeRoomForBond(record);
}

bool cameraPairingWouldReplaceSet()
{
    return persistRuntime->pairingWouldReplaceStoredSet();
}
