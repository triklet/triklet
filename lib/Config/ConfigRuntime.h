#pragma once

#include <stdint.h>

#include "BlobStore.h"
#include "CameraRecord.h"
#include "ConfigDocument.h"
#include "KeyStore.h"
#include "Reconcile.h"
#include "SnapshotStore.h"

// The configuration, pairing and key stores joined. Kept in lib/ so the native
// suite proves the composition on memory stores. Never fails: a load failure
// leaves a condition and valid defaults.
class ConfigRuntime
{
public:
    ConfigRuntime();

    // BOOT. The paired set loads first; the configuration's defaults and
    // reconciliation are built around it.
    void begin();

    // begin() in two halves, for a product whose key store answers only once
    // its BLE host is up: load() reads the two stores and drops entries no
    // pair record backs; reconcileBonds() then deletes orphan bonds and marks
    // the slots whose bond is gone.
    void load();
    void reconcileBonds();

    const PairSet &pairs() const { return pairs_; }
    const ConfigDocument &document() const { return document_; }

    LoadResult pairResult() const { return pairStore_.loadResult(); }
    // Degraded while the document is ahead of flash after a failed commit.
    LoadResult configResult() const;
    // The configuration's commits so far, as its store counts them.
    uint32_t configGeneration() const { return configStore_.generation(); }

    const Reconciliation &reconciliation() const { return reconciliation_; }

    // Reconciliation changed the document in memory; true until a commit lands.
    bool reconciledChangePending() const { return pending_; }

    // commit()'s gate, alone: the document's own rules and its agreement with
    // the paired set, a control unchanged from the stored one excused from the
    // reachability check. Writes nothing.
    Verdict check(const ConfigDocument &doc) const;

    // Save Changes. On anything but Ok nothing changed and the verdict names
    // the field.
    CommitResult commit(const ConfigDocument &doc);

    // The pair record, then its configuration entry at the lowest priority.
    bool persistPaired(CameraRecord &record);

    // Rebuilds the in-memory set in priority order; a record with a lost bond
    // is restored unusable.
    void restoreSet(CameraSet &set) const;
    void releaseBond(const CameraRecord &record);
    bool makeRoomForBond(const CameraRecord &record);

    uint8_t bondCount() const { return keyStoreCount(); }

    // Pair record first, then the entry (rest renumbered), then the bond.
    // Invalid (SlotNotPaired) for an unpaired slot; StorageError, nothing
    // changed, if the pair record did not commit. An entry that does not land
    // stays in RAM and reads Degraded; the camera is removed either way.
    CommitResult removeCamera(uint8_t slot);

    // The set takes the document's names and order after a Cameras save.
    void syncSet(CameraSet &set) const;

private:
    void landed(const ConfigDocument &doc);

    // Used entries, highest priority first; returns the count.
    uint8_t entriesByRank(const CameraConfig *out[kCameraSlots]) const;

    PairStore pairStore_;
    ConfigStore configStore_;
    PairSet pairs_;
    ConfigDocument document_;
    Reconciliation reconciliation_;
    bool pending_;
    bool commitOwed_; // the document is ahead of flash: a commit failed
};
