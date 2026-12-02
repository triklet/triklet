#pragma once

#include <stdint.h>

#include "CameraSet.h"
#include "KeyStore.h"

// The suite's key store: Config's key-store functions answer from `keys`, one
// per binary, which a suite resets in setUp(). Reset and given no bond, it is
// the store of a build with no BLE stack in it, such as the SITL harness,
// against which reconciliation raises the pairing-integrity condition (a
// PairRecord whose bond the key store does not hold) for every used
// PairRecord whose bind material the bridge holds (BindKeyHome). That IS the
// truth of such a build, and it is never silent.
//
// SCRIPTED means the test states what the platform holds and what it will
// refuse, then asserts what Reconcile did about it. One behaviour is modelled
// deliberately rather than incidentally: a removal COMPACTS the enumeration, so
// the indices above the removed bond shift down. A list-backed bond store does
// that, and a Reconcile walking forward by index while deleting would skip the
// bond after every one it took. Nothing else here claims to be NimBLE, and a
// native pass says only that Reconcile survives what a key store can do to it.
class ScriptedKeyStore
{
public:
    // A full paired set plus an orphan for every slot: the worst case
    // reconciliation has to survive.
    static const uint8_t kMaxBonds = 2 * kCameraSlots;

    ScriptedKeyStore();

    bool holds(const uint8_t *bond, uint8_t len) const;
    uint8_t bondCount() const;
    bool bondAt(uint8_t index, uint8_t *bond, uint8_t &len) const;
    bool removeBond(const uint8_t *bond, uint8_t len);

    // What the platform holds before Reconcile runs.
    bool add(const uint8_t *bond, uint8_t len);

    // One removal refuses and is spent by it -- a backend that will not let go
    // of a bond. Reconciliation raises no condition for an orphan bond (one
    // with no PairRecord), so the orphan simply survives to the next load.
    void failNextRemove();

    // Calls through Config's key-store functions since the reset.
    uint16_t asked;

private:
    struct Bond
    {
        uint8_t bytes[kCameraBondBytes];
        uint8_t len;

        Bond()
            : bytes(), len(0) {}
    };

    int8_t indexOf(const uint8_t *bond, uint8_t len) const;

    Bond bonds[kMaxBonds];
    uint8_t count;
    bool refuseNextRemove;
};

extern ScriptedKeyStore keys;
