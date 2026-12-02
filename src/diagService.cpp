#include "diagService.h"

#include "DiagDerive.h"
#include "FcStage.h"
#include "cameraService.h"
#include "configService.h"
#include "setupService.h"

namespace
{

DiagDerive gDerive;
Diagnostics gSet;

} // namespace

void diagnosticsDerive(uint32_t now)
{
    DiagInputs in;
    in.fc = fcStageLink().state();
    in.osdCapable = fcStageLink().osdCapable();
    in.osdSend = configDocument().bridge.osdSend;
    in.rcCurrent = fcStageLink().rcCurrent(now);
    in.configLoad = configLoadResult();
    in.pairLoad = pairLoadResult();
    in.pairingIntegrityLost = configReconciliation().integrity;
    cameraDiagInputs(in);
    setupDiagInputs(in);

    gDerive.derive(in, gSet);
}

const Diagnostics &diagnostics()
{
    return gSet;
}
