#include "setupService.h"

#include <string.h>

#include "FcStage.h"
#include "Identity.h"
#include "SetupApply.h"
#include "SetupPage.h"
#include "TextCopy.h"
#include "bridgeRestart.h"
#include "bridgeState.h"
#include "configService.h"
#include "ControlsStage.h"
#include "diagService.h"
#include "fcLinkService.h"
#include "firmwareUpdate.h"
#include "firmwareVersion.h"
#include "generated/target.h"
#include "setupEntryService.h"

namespace
{
char gApIp[16] = "";
char gApSsid[kSetupSsidChars + 1] = "";
bool gApFailed = false;

} // namespace

void setupServiceBegin()
{
    setupStageBegin(configRuntime());
}

void setupServiceUpdate(uint32_t now)
{
    bridgeRestartPump(firmwareUpdateSelected() || setupSubstate() == SetupSubstate::FactoryReset, now);
}

void setupServicePublish(uint32_t now)
{
    if (!setupStageDue(now))
    {
        return;
    }
    const UpdateStatus update = firmwareUpdateStatus();
    EntryRecord entry;
    SnapshotSources src;
    src.mode = bridgeMode();
    src.update = &update;
    src.link = fcStageLink().facts(now);
    src.entry = setupEntryRecord(entry) ? &entry : nullptr;
    src.controls = &controlsStageSet();
    src.osd = &fcStageElements();
    src.fcBaud = fcLinkBaud();
    src.apIp = gApIp[0] != 0 ? gApIp : nullptr;
    src.apSsid = gApSsid;
    src.target = CB_TARGET_DISPLAY_NAME;
    src.firmware = firmwareVersion();
    (void)setupStagePublish(now, src, diagnostics());
}

bool setupFactoryErase()
{
    return identityFactoryReset();
}

void setupNoteAp(const char *ssid, const char *ip)
{
    copyBounded(gApSsid, ssid, kSetupSsidChars);
    strncpy(gApIp, ip, sizeof gApIp - 1);
    gApIp[sizeof gApIp - 1] = 0;
}

void setupNoteApFailed()
{
    gApFailed = true;
}

void setupDiagInputs(DiagInputs &in)
{
    in.setupServiceFailed = gApFailed || setupStageFailed();
}
