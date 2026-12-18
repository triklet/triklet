#pragma once

#include <stdint.h>

#include "CameraDriver.h"
#include "CameraProfile.h"
#include "CameraTruth.h"

class ActiveCamera;

RecordDecision recordDecision(const CameraTruth &truth, bool commandPending);

bool recordDecidable(const CameraTruth &truth, bool trigger);

RecordDecision recordEdgeDecision(const CameraTruth &truth, bool entering, bool commandPending,
                                  bool &lost);

bool changeModeDecision(const CameraTruth &truth, uint16_t enabledModes, bool commandPending,
                        CameraMode &target);

bool selectorModeDecision(uint16_t enabledModes, const CameraProfile &profile, CameraMode region,
                          CameraMode &target, bool &lost);

class CameraActions
{
public:
    CameraActions(const ActiveCamera &active, CameraTruth &truth);

    RecordDecision record(uint32_t now);

    RecordDecision recordEdge(bool entering, uint32_t now);

    bool changeMode(const CameraRecord *active, uint16_t enabledModes, uint32_t now);

    bool setMode(const CameraRecord *active, uint16_t enabledModes, CameraMode region,
                 uint32_t now);

    void update(uint32_t now);

    uint32_t pressesLost() const { return lost_; }

private:
    const ActiveCamera &active_;
    CameraTruth &truth_;
    uint32_t lost_;

    RecordDecision sent_;
};
