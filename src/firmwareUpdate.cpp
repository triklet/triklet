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

// What an image for this hardware names: the marker's prefix, then the target.
// The prefix is read from the image's own marker; it is the four
// bytes the scan reads, held to the marker's magic by
// scripts/test_target_model.py.
//
// Where the hardware is ExpressLRS's, an image may also name it as that
// project's own images do, behind its prefix. This image names it so
// too: the prefix, the upstream hardware-target name and the literal's NUL are
// one sequence, so an ExpressLRS updater offered the image takes it for an
// image for this hardware target. It is not the image's
// identity, the marker is, and the scan lets a marker decide over it.
// The scan's second pattern reads its prefix and name out of the same bytes,
// so the image holds the prefix once; scripts/check_marker.py holds every product
// image to one sequence naming this hardware.
#if CB_ELRS_RESTORE
const char kElrsIdentity[] __attribute__((used)) = "\xBE\xEF\xCA\xFE" CB_ELRS_TARGET_NAME;
#endif

const TargetPattern kPatterns[] = {
    {kTargetMarker, targetName(), false},
#if CB_ELRS_RESTORE
    {kElrsIdentity, kElrsIdentity + TargetScan::kPrefixBytes, true},
#endif
};

// The transaction is the server task's alone.
UpdateTransaction gTxn(kPatterns, sizeof kPatterns / sizeof kPatterns[0]);

// The status for the loop task, one record overwritten: every state it acts on
// (Selected) or shows (Warning, Failed) holds until the user's next step, so a
// value overwritten unread costs nothing.
RtosSnapshot<UpdateStatus> gReported;

UpdateStatus reported()
{
    UpdateStatus s;
    (void)gReported.read(s); // Idle until the first upload
    return s;
}

// After every step: publish the status, and give the session back once the
// update no longer holds it.
void settle()
{
    gReported.publish(gTxn.status());
    if (!gTxn.busy())
    {
        setupLeave(SetupSubstate::FirmwareUpdate);
    }
}

// How often the server task asks the radio while an upload waits on it.
const uint32_t kQuietStepMs = 10;

UpdateStatus withRestore(UpdateStatus s)
{
    // The hardware's, whatever the update is doing.
    s.restore = CB_ELRS_RESTORE != 0;
    return s;
}

} // namespace

bool firmwareUploadBegin()
{
    // A candidate held on the warning already holds the session.
    const bool held = gTxn.holdsCandidate();
    if (!held && !setupTryEnter(SetupSubstate::FirmwareUpdate))
    {
        return false;
    }
    // Not a byte before the radio is quiet. The claim above is
    // what the loop task reads; this task waits for its word, and the BLE
    // worker's, that the link is closed and the scan stopped. A radio still
    // busy past the allowance gives the session back and the upload is
    // refused: the page reads busy, and nothing was written over a live link.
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
    // A transfer or restart under way holds the session, so begin() fails only
    // on the updater's word.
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
