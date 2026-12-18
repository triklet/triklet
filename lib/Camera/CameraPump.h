#pragma once

#include <stdint.h>

#include "ActiveCamera.h"
#include "CameraActions.h"
#include "CameraDriver.h"
#include "CameraTruth.h"

inline void cameraObserveActive(const ActiveCamera &active, CameraTruth &truth, uint32_t now)
{
    truth.observeLink(active.activeSlot(), active.linkState(), now);
}

inline void cameraUpdate(ActiveCamera &active, CameraActions &actions, CameraTruth &truth,
                         uint32_t now, bool binding)
{
    if (!binding)
    {
        active.update(now);
    }

    cameraObserveActive(active, truth, now);

    if (binding)
    {
        return;
    }

    CameraDriver *driver = active.driver();
    CameraTelemetry t;
    while (driver != nullptr && driver->takeTelemetry(t))
    {
        truth.apply(t, now);
    }

    actions.update(now);

    truth.update(now);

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

inline bool cameraRecordPress(ActiveCamera &active, CameraActions &actions, uint32_t now)
{
    if (active.wakeForTrigger(now))
    {
        return true;
    }
    return actions.record(now) != RecordDecision::None;
}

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
