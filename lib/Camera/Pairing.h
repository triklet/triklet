#pragma once

#include <stdint.h>

#include "ActiveCamera.h"
#include "CameraDriver.h"
#include "CameraDrivers.h"
#include "CameraSet.h"
#include "Discovery.h"

class CameraScan;

// The bind of a selected candidate. Pure, on an injected clock.
//
//   Idle --start--> [release the active camera] --> Binding
//   Binding --Connected--> Persisting --committed--> Idle (Paired, new active)
//   Binding --(camera asks its owner)--> Approving --approved--> Persisting
//   Binding | Approving | Persisting --failed, timed out--> Restoring --> Idle
//
// Approving runs its own 30 s against a person, not the bind bound. Restoring
// reconnects the released camera, which is active again whether or not it
// answers; the pairing bracket closes before it. Busy covers Restoring, so the
// deliberate disconnect raises no OFFLINE.

enum class PairingOutcome : uint8_t
{
    None,    // nothing has run since this was built
    Paired,  // the pair record committed: the camera is paired
    SetFull, // refused at start: eight are paired
    // Neither leaves a bond behind: one the stack made on the way is released
    // (cameraReleaseBond).
    BindFailed,       // the camera refused, the link dropped, or the record did not commit
    BindTimeout,      // no answer inside the bind's 15 s, or no approval inside 30 s
    UnsupportedModel, // the camera named a model this release does not list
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

// Each refusal is before anything is disconnected or connected.
enum class PairingStart : uint8_t
{
    Started,
    Busy,         // a bind, or the restore after one, is already running
    SetFull,      // the SET_FULL outcome; the outcome says so too
    NotServed,    // no driver in this image serves the candidate's model
    KeyStoreFull, // the set has a free slot but the key store has no room
};

class Pairing
{
public:
    static const uint32_t kBindBoundMs = 15000;    // the directed bind bound
    static const uint32_t kApprovalWaitMs = 30000; // matches the discovery scan's bound
    // ActiveCamera keeps retrying under backoff past this.
    static const uint32_t kRestoreBoundMs = 15000;

    Pairing(CameraSet &set, CameraDrivers &drivers, ActiveCamera &active, CameraScan &scan);

    // A held camera is released first.
    PairingStart start(const DiscoveryCandidate &candidate, uint32_t now);

    // While busy the driver is Pairing's: do not also update ActiveCamera,
    // which would take the bind's link events.
    void update(uint32_t now);

    bool busy() const { return phase_ != Phase::Idle; }
    PairingOutcome outcome() const { return busy() ? PairingOutcome::None : result_; }
    uint8_t pairedSlot() const // with Paired, else 0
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
        Approving, // a phase, not a flag, so it gets its own clock and bound
        Restoring,
    };

    void persist(uint32_t now);
    void bindFailed(PairingOutcome outcome, uint32_t now);
    void finish();

    CameraSet &set_;
    CameraDrivers &drivers_;
    ActiveCamera &active_;
    CameraScan &scan_;

    // The released and the bound camera may have different drivers; each phase
    // names its own.
    CameraDriver *phaseDriver_;

    Phase phase_;
    uint32_t phaseStartMs_; // restarted by every phase change, including into Approving
    CameraRecord record_;   // the candidate as a record: slot 0 until persisted
    uint8_t releasedSlot_;  // the active camera at start, or 0
    bool releasedHeld_;     // Its link was up (or coming up) at start
    PairingOutcome result_; // the bind's, carried through a failed bind's Restoring and shown once Idle
};
