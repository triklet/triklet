#pragma once

// RUN's camera pass, in one order. The truth's inputs land first and a derive
// closes the pass, so an outcome acknowledged this pass is reflected in it.
// Pure; tested on the host.

#include <stdint.h>

#include "ActiveCamera.h"
#include "CameraActions.h"
#include "CameraDriver.h"
#include "CameraTruth.h"

// Run again by cameraStackSettle() after controls and Setup have moved the
// selection.
inline void cameraObserveActive(const ActiveCamera &active, CameraTruth &truth, uint32_t now)
{
    truth.observeLink(active.activeSlot(), active.linkState(), now);
}

// `binding` is Pairing::busy(): a bind owns the driver. No default, so every
// caller says.
inline void cameraUpdate(ActiveCamera &active, CameraActions &actions, CameraTruth &truth,
                         uint32_t now, bool binding)
{
    // Pumps every driver. Not during a bind: Pairing consumes the link events.
    if (!binding)
    {
        active.update(now);
    }

    // Always, a bind included, so the truth sees the release and the adoption.
    cameraObserveActive(active, truth, now);

    if (binding)
    {
        // The telemetry is the released camera's and no press is accepted
        // during a bind.
        return;
    }

    // The active driver's only: another driver's describes a camera the OSD is
    // not reporting.
    CameraDriver *driver = active.driver();
    CameraTelemetry t;
    while (driver != nullptr && driver->takeTelemetry(t))
    {
        truth.apply(t, now);
    }

    actions.update(now);

    // A derive after the outcomes, so a command anchored this pass is visible
    // this pass.
    truth.update(now);

    // A press carried across the wake resolves by its control's own table once
    // the camera reports what that table reads.
    const bool trigger = active.pendingTrigger();
    if (active.pendingRecord() && recordDecidable(truth, trigger))
    {
        active.dropPendingRecord();
        if (trigger)
        {
            (void)actions.record(now);
        }
        else
        {
            (void)actions.recordEdge(true, now);
        }
    }
}

// Carried across the wake when the lazy start withholds the connect; a second
// press meanwhile is lost. True when carried or sent.
inline bool cameraRecordPress(ActiveCamera &active, CameraActions &actions, uint32_t now)
{
    if (active.wakeForTrigger(now))
    {
        return true;
    }
    return actions.record(now) != RecordDecision::None;
}

// An entering edge is carried across the wake as above; a leaving edge drops a
// carried press.
inline void cameraRecordEdge(ActiveCamera &active, CameraActions &actions, bool entering, uint32_t now)
{
    if (entering && active.wakeForRecord(now))
    {
        return;
    }
    if (!entering)
    {
        active.dropPendingRecord();
    }
    (void)actions.recordEdge(entering, now);
}
