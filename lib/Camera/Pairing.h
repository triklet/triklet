#pragma once

#include <stdint.h>

#include "ActiveCamera.h"
#include "CameraDriver.h"
#include "CameraDrivers.h"
#include "CameraSet.h"
#include "Discovery.h"

class CameraScan;

enum class PairingOutcome : uint8_t
{
    None,
    Paired,
    SetFull,
    BindFailed,
    BindTimeout,
    UnsupportedModel,
};

inline const char *pairingOutcomeName(PairingOutcome o)
{
    switch (o)
    {
    case PairingOutcome::None:
        return "None";
    case PairingOutcome::Paired:
        return "Paired";
    case PairingOutcome::SetFull:
        return "SetFull";
    case PairingOutcome::BindFailed:
        return "BindFailed";
    case PairingOutcome::BindTimeout:
        return "BindTimeout";
    case PairingOutcome::UnsupportedModel:
        return "UnsupportedModel";
    }
    return "?";
}

enum class PairingStart : uint8_t
{
    Started,
    Busy,
    SetFull,
    NotServed,
    KeyStoreFull,
    SetUnread,
};

class Pairing
{
public:
    static const uint32_t kBindBoundMs = 15000;
    static const uint32_t kApprovalWaitMs = 30000;
    static const uint32_t kRestoreBoundMs = 15000;

    Pairing(CameraSet &set, CameraDrivers &drivers, ActiveCamera &active, CameraScan &scan);

    PairingStart start(const DiscoveryCandidate &candidate, uint32_t now);

    void update(uint32_t now);

    bool busy() const { return phase_ != Phase::Idle; }
    PairingOutcome outcome() const { return busy() ? PairingOutcome::None : result_; }
    uint8_t pairedSlot() const
    {
        return outcome() == PairingOutcome::Paired ? record_.slot : 0;
    }
    uint8_t releasedSlot() const { return busy() ? releasedSlot_ : 0; }

    bool awaitingApproval() const { return phase_ == Phase::Approving; }

private:
    enum class Phase : uint8_t
    {
        Idle,
        Binding,
        Approving,
        Restoring,
    };

    void persist(uint32_t now);
    void bindFailed(PairingOutcome outcome, uint32_t now);
    void finish();

    CameraSet &set_;
    CameraDrivers &drivers_;
    ActiveCamera &active_;
    CameraScan &scan_;

    CameraDriver *phaseDriver_;

    Phase phase_;
    uint32_t phaseStartMs_;
    CameraRecord record_;
    uint8_t releasedSlot_;
    bool releasedHeld_;
    PairingOutcome result_;
};
