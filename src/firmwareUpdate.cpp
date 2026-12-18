#include "firmwareUpdate.h"

#include <Arduino.h>

#include "generated/target.h"
#include "CameraStack.h"
#include "RadioQuiet.h"
#include "RtosQueue.h"
#include "RtosTask.h"
#include "setupService.h"
#include "targetIdentity.h"

namespace
{
#if CB_ELRS_RESTORE
const char kElrsIdentity[] __attribute__((used)) = "\xBE\xEF\xCA\xFE" CB_ELRS_TARGET_NAME;
#endif

const TargetPattern kPatterns[] = {
    {kTargetMarker, targetName(), false},
#if CB_ELRS_RESTORE
    {kElrsIdentity, kElrsIdentity + TargetScan::kPrefixBytes, true},
#endif
};

UpdateTransaction gTxn(kPatterns, sizeof kPatterns / sizeof kPatterns[0]);

RtosSnapshot<UpdateStatus> gReported;

UpdateStatus reported()
{
    UpdateStatus s;
    (void)gReported.read(s);
    return s;
}

void settle()
{
    gReported.publish(gTxn.status());
    if (!gTxn.busy())
    {
        setupLeave(SetupSubstate::FirmwareUpdate);
    }
}

const uint32_t kQuietStepMs = 10;

UpdateStatus withRestore(UpdateStatus s)
{
    s.restore = CB_ELRS_RESTORE != 0;
    return s;
}

} // namespace

bool firmwareUploadBegin()
{
    const bool held = gTxn.holdsCandidate();
    if (!held && !setupTryEnter(SetupSubstate::FirmwareUpdate))
    {
        return false;
    }
    const uint32_t since = millis();
    UpdateQuiet quiet;
    while ((quiet = updateQuietAfter(millis() - since, cameraStackQuiet())) == UpdateQuiet::Waiting)
    {
        rtosSleepMs(kQuietStepMs);
    }
    if (quiet == UpdateQuiet::Late)
    {
        if (!held)
        {
            setupLeave(SetupSubstate::FirmwareUpdate);
        }
        return false;
    }
    gTxn.begin();
    settle();
    return true;
}

void firmwareUploadData(const uint8_t *data, size_t len)
{
    gTxn.data(data, len);
    settle();
}

void firmwareUploadEnd()
{
    gTxn.end();
    settle();
}

void firmwareUploadInterrupted()
{
    gTxn.interrupted();
    settle();
}

void firmwareUpdateConfirm()
{
    gTxn.confirm();
    settle();
}

void firmwareUpdateCancel()
{
    gTxn.cancel();
    settle();
}

UpdateStatus firmwareUploadStatus()
{
    return withRestore(gTxn.status());
}

void firmwareUpdateBegin()
{
    gReported.begin();
}

UpdateStatus firmwareUpdateStatus()
{
    return withRestore(reported());
}

bool firmwareUpdateSelected()
{
    return reported().state == UpdateState::Selected;
}
