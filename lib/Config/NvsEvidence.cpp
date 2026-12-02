#include "NvsEvidence.h"

#if defined(CB_MAINT_BENCH)

#include <string.h>

#include "ConfigGates.h"
#include "SnapshotCodec.h"
#include "SnapshotStore.h"
#include "TextCopy.h"

namespace
{

bool sameBytes(const uint8_t *a, uint16_t na, const uint8_t *b, uint16_t nb)
{
    return na != 0 && na == nb && memcmp(a, b, na) == 0;
}

// Equality through the codec: the encoder writes exactly the bytes that
// persist, so padding cannot fool it and no second definition of the shape can
// drift.
bool samePair(const PairSet &a, const PairSet &b)
{
    uint8_t x[SnapshotCodec::kPairBytes];
    uint8_t y[SnapshotCodec::kPairBytes];
    return sameBytes(x, SnapshotCodec::encodePair(a, 0, x, (uint16_t)sizeof x),
                     y, SnapshotCodec::encodePair(b, 0, y, (uint16_t)sizeof y));
}

bool sameConfig(const ConfigDocument &a, const ConfigDocument &b)
{
    uint8_t x[SnapshotCodec::kConfigBytes];
    uint8_t y[SnapshotCodec::kConfigBytes];
    return sameBytes(x, SnapshotCodec::encodeConfig(a, 0, x, (uint16_t)sizeof x),
                     y, SnapshotCodec::encodeConfig(b, 0, y, (uint16_t)sizeof y));
}

} // namespace

PairSet NvsEvidence::pairFor(uint8_t snapshot)
{
    PairSet set;
    for (uint8_t i = 0; i < kSeededSlots; i++)
    {
        PairRecord &r = set.records[i];
        r.slot = (uint8_t)(i + 1);
        r.model = (snapshot == 1) ? CameraModel::GoPro : CameraModel::OsmoNano;
        r.bondLen = kCameraBondBytes;
        for (uint8_t b = 0; b < kCameraBondBytes; b++)
        {
            // Distinct per snapshot and slot: a record from the wrong key or
            // slot differs.
            r.bond[b] = (uint8_t)(0x10u * snapshot + i);
        }
    }
    return set;
}

ConfigDocument NvsEvidence::configFor(uint8_t snapshot)
{
    ConfigDocument doc;

    // The snapshots differ in several fields 12.24 rules on, so a stale one
    // shows in more than one place.
    doc.bridge.enabledModes =
        (snapshot == 1) ? cameraModeBit(CameraMode::Video)
                        : (uint16_t)(cameraModeBit(CameraMode::Video) | cameraModeBit(CameraMode::Photo));
    doc.bridge.osdSend = (snapshot == 1);
    copyBounded(doc.bridge.setupSsid, (snapshot == 1) ? "SeedGenOne" : "SeedGenTwo",
                kSetupSsidChars);
    // Controls stay Unassigned, which 12.24 permits and Reset relies on.

    for (uint8_t i = 0; i < kSeededSlots; i++)
    {
        CameraConfig &c = doc.cameras[i];
        c.slot = (uint8_t)(i + 1);
        c.priorityRank = (uint8_t)(i + 1);
        copyBounded(c.cameraName, (snapshot == 1) ? "Seed one" : "Seed two", kCameraNameChars);

        // The OSD name's alphabet, unique across slots, never the reserved
        // CAMn form.
        char osd[kCameraOsdNameChars + 1];
        osd[0] = 'G';
        osd[1] = (char)('0' + snapshot);
        osd[2] = (char)('A' + i);
        osd[3] = 0;
        copyBounded(c.osdName, osd, kCameraOsdNameChars);
    }
    return doc;
}

uint8_t NvsEvidence::seed()
{
    // Fresh stores, deliberately not loaded: with no current generation the
    // first commit fills both keys and the second takes one, so a seed leaves
    // the same arrangement whatever an earlier run left.
    PairStore pairs(kPairKeyA, kPairKeyB);
    ConfigStore configs(kConfigKeyA, kConfigKeyB);

    for (uint8_t snapshot = 1; snapshot <= kNewestSnapshot; snapshot++)
    {
        const PairSet set = pairFor(snapshot);
        if (!pairs.commit(set, PairValidate::check).ok())
        {
            return (snapshot == 1) ? kSeedPairGen1 : kSeedPairGen2;
        }

        const ConfigAgainstPaired against = {&set, nullptr};
        if (!configs.commit(configFor(snapshot), against).ok())
        {
            return (snapshot == 1) ? kSeedConfigGen1 : kSeedConfigGen2;
        }
    }
    return kOk;
}

namespace
{

// One encoded snapshot with a byte in the middle changed, to one key.
template <typename Doc>
bool writeDamaged(uint8_t key, const Doc &doc)
{
    uint8_t buf[SnapshotCodecTraits<Doc>::kMaxBytes];
    const uint16_t n = SnapshotCodecTraits<Doc>::encode(doc, 1, buf, (uint16_t)sizeof buf);
    if (n == 0)
    {
        return false;
    }
    buf[n / 2] ^= 0xFF;
    return blobWrite(key, buf, n);
}

} // namespace

uint8_t NvsEvidence::seedCorrupt()
{
    const PairSet set = pairFor(1);
    const ConfigDocument doc = configFor(1);
    const bool ok = writeDamaged(kPairKeyA, set) && writeDamaged(kPairKeyB, set) &&
                    writeDamaged(kConfigKeyA, doc) && writeDamaged(kConfigKeyB, doc);
    return ok ? kOk : kCorruptWrite;
}

ConfigDocument NvsEvidence::withUnreachableGeometry(const ConfigDocument &doc)
{
    ConfigDocument out = doc;

    ControlConfig &record = out.bridge.record;
    record.kind = ControlKind::Switch;
    record.range = Range{2100, 2400};

    ControlConfig &mode = out.bridge.mode;
    mode.kind = ControlKind::Selector;
    mode.boundaryUs = 910;
    mode.boundary2Us = 2091;

    ControlConfig &switchCamera = out.bridge.switchCamera;
    switchCamera.kind = ControlKind::Trigger;
    switchCamera.range = Range{800, 900};

    ControlConfig *const controls[] = {&record, &mode, &switchCamera};
    for (uint8_t i = 0; i < kControlActions; i++)
    {
        if (!controls[i]->assigned())
        {
            controls[i]->aux = (uint8_t)(i + 1);
        }
    }
    return out;
}

uint8_t NvsEvidence::seedUnreachable()
{
    // Loaded as the product loads them, so the write is the next generation.
    PairStore pairs(kPairKeyA, kPairKeyB);
    ConfigStore configs(kConfigKeyA, kConfigKeyB);

    PairSet set;
    pairs.load(set, PairValidate::check, PairSetEmpty());
    const ConfigDefaultsAround around = {&set};
    ConfigDocument doc;
    configs.load(doc, ConfigValidate::checkDocument, around);

    const bool ok = configs.commit(withUnreachableGeometry(doc), ConfigValidate::checkDocument).ok();
    return ok ? kOk : kUnreachableWrite;
}

uint8_t NvsEvidence::verify(uint8_t *out, uint8_t cap)
{
    if (out == nullptr || cap < 4)
    {
        return 0;
    }

    PairStore pairs(kPairKeyA, kPairKeyB);
    ConfigStore configs(kConfigKeyA, kConfigKeyB);

    PairSet loadedPairs;
    const LoadResult pairResult = pairs.load(loadedPairs, PairValidate::check, PairSetEmpty());

    const ConfigDefaultsAround around = {&loadedPairs};
    ConfigDocument loadedConfig;
    // Load's gate is the document alone.
    const LoadResult configResult =
        configs.load(loadedConfig, ConfigValidate::checkDocument, around);

    uint8_t reason = kOk;
    if (pairResult != LoadResult::Ok)
    {
        reason = kPairNotOk;
    }
    else if (pairs.generation() != kNewestGeneration)
    {
        reason = kPairGeneration;
    }
    else if (!samePair(loadedPairs, pairFor(kNewestSnapshot)))
    {
        reason = kPairContents;
    }
    else if (configResult != LoadResult::Ok)
    {
        reason = kConfigNotOk;
    }
    else if (configs.generation() != kNewestGeneration)
    {
        reason = kConfigGeneration;
    }
    else if (!sameConfig(loadedConfig, configFor(kNewestSnapshot)))
    {
        reason = kConfigContents;
    }

    out[0] = (uint8_t)(reason == kOk ? 1 : 0);
    out[1] = reason;
    out[2] = (uint8_t)pairs.generation();
    out[3] = (uint8_t)configs.generation();
    return 4;
}

#endif // CB_MAINT_BENCH
