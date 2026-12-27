#pragma once

#include <stdint.h>

#include "BlobStore.h"
#include "CameraRecord.h"
#include "ConfigDocument.h"
#include "KeyStore.h"
#include "Reconcile.h"
#include "SnapshotStore.h"

class ConfigRuntime
{
public:
    ConfigRuntime();

    void begin();

    void load();
    void reconcileBonds();
    void markLostBonds();

    const PairSet &pairs() const { return pairs_; }
    const ConfigDocument &document() const { return document_; }

    LoadResult pairResult() const { return pairStore_.loadResult(); }
    LoadResult configResult() const;
    uint32_t configGeneration() const { return configStore_.generation(); }

    const Reconciliation &reconciliation() const { return reconciliation_; }

    bool reconciledChangePending() const { return pending_; }

    Verdict check(const ConfigDocument &doc) const;

    void limitAux(uint8_t maxAux) { maxAux_ = maxAux; }

    CommitResult commit(const ConfigDocument &doc);

    bool pairingWouldReplaceStoredSet() const;

    bool persistPaired(CameraRecord &record);

    void restoreSet(CameraSet &set) const;
    void releaseBond(const CameraRecord &record);
    bool makeRoomForBond(const CameraRecord &record);

    uint8_t bondCount() const { return keyStoreCount(); }

    CommitResult removeCamera(uint8_t slot);

    void syncSet(CameraSet &set) const;

private:
    void landed(const ConfigDocument &doc);
    void deleteOrphanBonds(Reconciliation &found);

    uint8_t entriesByRank(const CameraConfig *out[kCameraSlots]) const;

    PairStore pairStore_;
    ConfigStore configStore_;
    PairSet pairs_;
    ConfigDocument document_;
    Reconciliation reconciliation_;
    bool pending_;
    bool commitOwed_;
    bool pairsKnown_;
    uint8_t maxAux_;
};
