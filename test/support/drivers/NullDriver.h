#pragma once

// A driver that does nothing: the link stays Idle, nothing is queued and every
// command is refused. A suite's double derives from it, names its protocol and
// overrides only what its cases read.
#include "CameraDriver.h"

struct NullDriver : CameraDriver
{
    void connect(const CameraRecord &, uint32_t, bool) override {}
    void disconnect() override {}
    CameraLinkState linkState() const override { return CameraLinkState::Idle; }
    bool takeLinkEvent(CameraLinkEvent &) override { return false; }
    bool takeTelemetry(CameraTelemetry &) override { return false; }
    bool sendRecord(RecordDecision, uint32_t) override { return false; }
    bool sendMode(CameraMode, uint32_t) override { return false; }
    bool commandPending() const override { return false; }
    bool takeCommandOutcome(CameraCommand &, CameraCommandOutcome &) override { return false; }
    void update(uint32_t) override {}
};
