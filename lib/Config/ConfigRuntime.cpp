#include "ConfigRuntime.h"

#include <string.h>

#include "ConfigGates.h"
#include "TextCopy.h"

namespace
{
template <typename Store, typename Doc, typename Validate, typename Defaults>
LoadResult loadReadTwice(Store &store, Doc &out, Validate isValid, Defaults makeDefaults)
{
    const LoadResult r = store.load(out, isValid, makeDefaults);
    return r == LoadResult::Reset ? store.load(out, isValid, makeDefaults) : r;
}

} // namespace

ConfigRuntime::ConfigRuntime()
    : pairStore_(kPairKeyA, kPairKeyB),
      configStore_(kConfigKeyA, kConfigKeyB),
      pairs_(),
      document_(),
      reconciliation_(),
      pending_(false),
      commitOwed_(false),
      pairsKnown_(false),
      maxAux_(ControlSample::kMaxAux)
{
}

void ConfigRuntime::begin()
{
    load();
    reconcileBonds();
}

void ConfigRuntime::load()
{
    pairsKnown_ = loadReadTwice(pairStore_, pairs_, PairValidate::check, PairSetEmpty()) != LoadResult::Reset;

    const ConfigDefaultsAround defaults = {&pairs_};
    loadReadTwice(configStore_, document_, ConfigValidate::checkDocument, defaults);

    reconciliation_ = Reconcile::entries(pairs_, document_);
    pending_ = reconciliation_.configChanged();
}

void ConfigRuntime::reconcileBonds()
{
    deleteOrphanBonds(reconciliation_);
    markLostBonds();
}

void ConfigRuntime::deleteOrphanBonds(Reconciliation &found)
{
    if (!pairsKnown_)
    {
        return;
    }
    Reconcile::orphans(pairs_, found);
}

void ConfigRuntime::markLostBonds()
{
    reconciliation_.integrity = Reconcile::integrity(pairs_);
}

Verdict ConfigRuntime::check(const ConfigDocument &doc) const
{
    const ConfigAgainstPaired gate = {&pairs_, &document_, maxAux_};
    return gate(doc);
}

CommitResult ConfigRuntime::commit(const ConfigDocument &doc)
{
    const CommitResult r = configStore_.commit(doc, [this](const ConfigDocument &d) { return check(d); });
    if (r.ok())
    {
        landed(doc);
    }
    return r;
}

void ConfigRuntime::landed(const ConfigDocument &doc)
{
    document_ = doc;
    pending_ = false;
    commitOwed_ = false;
}

LoadResult ConfigRuntime::configResult() const
{
    const LoadResult stored = configStore_.loadResult();
    return (commitOwed_ && stored != LoadResult::Reset) ? LoadResult::Degraded : stored;
}

bool ConfigRuntime::pairingWouldReplaceStoredSet() const
{
    if (pairsKnown_)
    {
        return false;
    }
    PairStore probe(kPairKeyA, kPairKeyB);
    PairSet stored;
    const LoadResult r = probe.load(stored, PairValidate::check, PairSetEmpty());
    return r == LoadResult::Ok || r == LoadResult::Degraded;
}

bool ConfigRuntime::persistPaired(CameraRecord &record)
{
    const uint8_t slot = record.slot;
    if (slot == 0 || slot > kCameraSlots || pairs_.records[slot - 1].used())
    {
        return false;
    }
    if (pairingWouldReplaceStoredSet())
    {
        return false;
    }

    PairSet next = pairs_;
    PairRecord &p = next.records[slot - 1];
    p.slot = slot;
    p.model = record.model;
    p.bondLen = record.bondLen;
    memcpy(p.bond, record.bond, sizeof p.bond);
    if (!pairStore_.commit(next, PairValidate::check).ok())
    {
        return false;
    }
    pairs_ = next;

    ConfigDocument doc = document_;
    Reconcile::entries(pairs_, doc);
    const CameraConfig &c = doc.cameras[slot - 1];
    copyBounded(record.cameraName, c.cameraName, kCameraNameChars);
    copyBounded(record.osdName, c.osdName, kCameraOsdNameChars);

    if (!commit(doc).ok())
    {
        document_ = doc;
        pending_ = true;
        commitOwed_ = true;
    }
    return true;
}

uint8_t ConfigRuntime::entriesByRank(const CameraConfig *out[kCameraSlots]) const
{
    uint8_t n = 0;
    for (uint8_t rank = 1; rank <= kCameraSlots; rank++)
    {
        for (const CameraConfig &c : document_.cameras)
        {
            if (c.used() && c.priorityRank == rank)
            {
                out[n++] = &c;
            }
        }
    }
    return n;
}

void ConfigRuntime::restoreSet(CameraSet &set) const
{
    const CameraConfig *entries[kCameraSlots];
    const uint8_t n = entriesByRank(entries);
    for (uint8_t i = 0; i < n; i++)
    {
        const CameraConfig &c = *entries[i];
        const PairRecord &p = pairs_.records[c.slot - 1];
        if (!p.used())
        {
            continue;
        }
        CameraRecord r;
        r.slot = p.slot;
        r.model = p.model;
        r.bondLen = p.bondLen;
        memcpy(r.bond, p.bond, sizeof r.bond);
        copyBounded(r.cameraName, c.cameraName, kCameraNameChars);
        copyBounded(r.osdName, c.osdName, kCameraOsdNameChars);
        set.restore(r);
    }
    set.setUnusable(reconciliation_.integrity);
}

CommitResult ConfigRuntime::removeCamera(uint8_t slot)
{
    if (slot == 0 || slot > kCameraSlots || !pairs_.records[slot - 1].used())
    {
        Verdict v;
        v.ok = false;
        v.field = ConfigField::CameraSlot;
        v.reason = ConfigReason::SlotNotPaired;
        v.slot = slot;
        return CommitResult(CommitStatus::Invalid, v);
    }

    PairSet next = pairs_;
    const PairRecord gone = next.records[slot - 1];
    next.records[slot - 1] = PairRecord();
    const CommitResult pr = pairStore_.commit(next, PairValidate::check);
    if (!pr.ok())
    {
        return pr;
    }
    pairs_ = next;
    reconciliation_.integrity = (uint8_t)(reconciliation_.integrity & (uint8_t)~(1u << (slot - 1)));

    ConfigDocument doc = document_;
    Reconcile::entries(pairs_, doc);
    if (!commit(doc).ok())
    {
        document_ = doc;
        pending_ = true;
        commitOwed_ = true;
    }

    keyStoreRemove(gone.bond, gone.bondLen);
    return CommitResult(CommitStatus::Ok, Verdict());
}

void ConfigRuntime::syncSet(CameraSet &set) const
{
    const CameraConfig *entries[kCameraSlots];
    const uint8_t count = entriesByRank(entries);
    uint8_t order[kCameraSlots];
    uint8_t n = 0;
    for (uint8_t i = 0; i < count; i++)
    {
        const CameraConfig &c = *entries[i];
        if (set.bySlot(c.slot) != nullptr)
        {
            set.rename(c.slot, c.cameraName, c.osdName);
            order[n++] = c.slot;
        }
    }
    set.setOrder(order, n);
}

void ConfigRuntime::releaseBond(const CameraRecord &record)
{
    keyStoreRemove(record.bond, record.bondLen);
}

bool ConfigRuntime::makeRoomForBond(const CameraRecord &record)
{
    if (bindKeyHomeFor(record.model) != BindKeyHome::Bridge || keyStoreCount() < kCameraSlots)
    {
        return true;
    }
    Reconciliation found;
    deleteOrphanBonds(found);
    return keyStoreCount() < kCameraSlots;
}
