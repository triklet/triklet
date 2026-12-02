#pragma once

#include <stdint.h>

#include "CameraDriver.h"
#include "CameraProfile.h"
#include "CameraTruth.h"

class ActiveCamera;

// Record and Change Mode: a decision over camera-confirmed state, then one
// command to the active driver. A press is delivered once or lost, never
// queued. The decisions are free functions so the tables test as tables.

// Never a blind toggle: a camera whose recording state is not valid gets
// nothing.
RecordDecision recordDecision(const CameraTruth &truth, bool commandPending);

// Available with a confirmed mode and, for a Trigger in Video, a valid
// recording state.
bool recordDecidable(const CameraTruth &truth, bool trigger);

// Never reads recording state: the intent is in the switch position. `lost` is
// false for Photo's leaving edge, which has no operation.
RecordDecision recordEdgeDecision(const CameraTruth &truth, bool entering, bool commandPending,
                                  bool &lost);

// True with `target` set when a mode change is to be sent; Other is never a
// target.
bool changeModeDecision(const CameraTruth &truth, uint16_t enabledModes, bool commandPending,
                        CameraMode &target);

// A Selector region sends its mode even when the camera is already in it, so
// the pilot can undo a change made on the body. A region the model lacks is
// dead (false, `lost` false); one the model is not established to drive is
// lost.
bool selectorModeDecision(uint16_t enabledModes, const CameraProfile &profile, CameraMode region,
                          CameraMode &target, bool &lost);

class CameraActions
{
public:
    CameraActions(const ActiveCamera &active, CameraTruth &truth);

    RecordDecision record(uint32_t now); // None means the press was lost

    // None: the edge was lost, or Photo's leaving edge had nothing to send.
    RecordDecision recordEdge(bool entering, uint32_t now);

    // enabledModes: one cameraModeBit per canonical mode. False means nothing
    // was sent.
    bool changeMode(const CameraRecord *active, uint16_t enabledModes, uint32_t now);

    // As changeMode(), without resolving against the confirmed mode.
    bool setMode(const CameraRecord *active, uint16_t enabledModes, CameraMode region,
                 uint32_t now);

    // Every pass: takes the driver's acknowledgements into the truth.
    void update(uint32_t now);

    uint32_t pressesLost() const { return lost_; }

private:
    const ActiveCamera &active_;
    CameraTruth &truth_;
    uint32_t lost_;

    // The command awaiting acknowledgement, so the OSD's capture latch anchors
    // on the decision made. One is enough: only one command is outstanding at a
    // time. A Switch Camera while one is outstanding leaves it stale until the
    // next send.
    RecordDecision sent_;
};
