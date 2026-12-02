// SnapshotStore: the A/B snapshot store, its commit protocol and its load
// outcomes, broken in every place a power loss can break them. Two snapshots,
// the newest valid one wins; a commit writes, reads back, verifies, then
// switches; and the firmware declares which schemas it uses, migrates or
// rejects.
//
// NOTHING HERE VALIDATES Store. Every run is against MemoryBlobStore; a
// pass says the store handles what a backend can do to it, never that NVS does
// exactly these things and no others.

#include <string.h>
#include <unity.h>

#include "ConfigDefaults.h"
#include "ConfigValidate.h"
#include "MemoryBlobStore.h"
#include "SnapshotStore.h"
#include "TextCopy.h"

void setUp()
{
    blobs = MemoryBlobStore();
}
void tearDown() {}

namespace
{

// Two paired cameras, so the configuration built around them has entries and
// priority contiguity has something to be contiguous over.
PairSet twoPaired()
{
    PairSet s;
    for (uint8_t slot = 1; slot <= 2; slot++)
    {
        PairRecord &r = s.records[slot - 1];
        r.slot = slot;
        r.model = CameraModel::GoPro;
        r.bondLen = kCameraBondBytes;
        for (uint8_t i = 0; i < kCameraBondBytes; i++)
            r.bond[i] = (uint8_t)(slot + i);
    }
    return s;
}

// The store takes validation and defaults from its caller rather than owning
// them, because a ConfigDocument is ruled on against the paired set and a
// PairSet is not. These are what the two callers pass.
struct ConfigValid
{
    const PairSet *paired;
    Verdict operator()(const ConfigDocument &d) const { return ConfigValidate::check(d, *paired); }
};

// LOAD's gate is the document alone, and the load sites below name
// ConfigValidate::checkDocument directly rather than route it through a
// functor -- ConfigValid earns its struct only because it closes over the
// paired set. Handing load the cross-store validator would make
// reconciliation's orphan-entry case (a CameraConfig with no PairRecord)
// unreachable: an interrupted Remove leaves a configuration naming a slot the
// set has lost, and refusing that at load costs the whole document rather
// than the one entry Reconcile would drop.

struct ConfigDefaulter
{
    const PairSet *paired;
    ConfigDocument operator()() const { return ConfigDefaults::make(*paired); }
};

struct PairValid
{
    Verdict operator()(const PairSet &s) const { return PairValidate::check(s); }
};

struct PairDefaulter
{
    PairSet operator()() const { return PairSet(); }
};

// A document distinguishable from the defaults, so a load that returned the
// wrong generation is visible rather than merely equal-looking.
// twoPaired() with camera 2 gone: what PairStore holds after a Remove whose
// ConfigStore write never happened. Remove writes the authority (PairStore)
// first precisely so an interruption lands here.
PairSet onePaired()
{
    PairSet s = twoPaired();
    s.records[1] = PairRecord();
    return s;
}

ConfigDocument namedDocument(const PairSet &p, const char *ssid)
{
    ConfigDocument d = ConfigDefaults::make(p);
    copyBounded(d.bridge.setupSsid, ssid, kSetupSsidChars);
    return d;
}

// A structurally perfect, CRC-correct snapshot at a schema this image does not
// serve: exactly what an older firmware meets after a downgrade.
// The schema is patched in place and the CRC recomputed, so nothing but the
// schema distinguishes it from a blob this image would accept.
// Stamps `schema` on an n-byte snapshot and recomputes its CRC.
void resealAtSchema(uint8_t *buf, uint16_t n, uint16_t schema)
{
    buf[4] = (uint8_t)(schema & 0xFF);
    buf[5] = (uint8_t)((schema >> 8) & 0xFF);

    const uint16_t before = (uint16_t)(n - kSnapshotCrcBytes);
    const uint32_t crc = snapshotCrc32(buf, before);
    buf[before + 0] = (uint8_t)(crc & 0xFF);
    buf[before + 1] = (uint8_t)((crc >> 8) & 0xFF);
    buf[before + 2] = (uint8_t)((crc >> 16) & 0xFF);
    buf[before + 3] = (uint8_t)((crc >> 24) & 0xFF);
}

uint16_t forgeConfigAtSchema(const ConfigDocument &d, uint32_t gen, uint16_t schema,
                             uint8_t *buf, uint16_t cap)
{
    const uint16_t n = SnapshotCodec::encodeConfig(d, gen, buf, cap);
    if (n == 0)
    {
        return 0;
    }
    resealAtSchema(buf, n, schema);
    return n;
}

// forgeConfigAtSchema's twin for the downgrade cases: forge one schema up,
// write it, and hand back the length. The caller keeps the bytes in `keep` so
// it can prove afterwards that they are still there.
uint16_t placeNewerSchema(uint8_t key, const PairSet &p, uint32_t gen,
                          uint8_t *keep)
{
    const uint16_t n = forgeConfigAtSchema(namedDocument(p, "NEWER"), gen,
                                           (uint16_t)(kConfigSchema + 1), keep,
                                           SnapshotCodec::kConfigBytes);
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_TRUE(blobs.write(key, keep, n));
    return n;
}

// Two sound snapshots at this schema, at the generations given, written straight
// to their keys: what load() is asked to choose between must not depend on the
// commit alternation that is not what is under test here.
void placeConfig(uint8_t key, const ConfigDocument &d, uint32_t gen)
{
    uint8_t buf[SnapshotCodec::kConfigBytes];
    const uint16_t n = SnapshotCodec::encodeConfig(d, gen, buf, (uint16_t)sizeof(buf));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_TRUE(blobs.write(key, buf, n));
}

// Bytes in a key that no image could use: a store that held something and
// lost it, which is Reset, as against one never written, which is Blank.
void placeJunk(uint8_t key)
{
    const uint8_t junk[16] = {0};
    TEST_ASSERT_TRUE(blobs.write(key, junk, sizeof(junk)));
}

// Generation 1 alone, in key A, and the store loaded onto it: a store whose next
// commit goes to B. A first commit cannot build this, because it fills both keys.
void holdFirstInKeyA(ConfigStore &store, const PairSet &p)
{
    placeConfig(kConfigKeyA, namedDocument(p, "FIRST"), 1);
    const ConfigDefaulter defaults{&p};
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)store.load(out, ConfigValidate::checkDocument, defaults));
}

// The invariant every failed commit shares: the generation that was
// authoritative before it is still authoritative, and still in its own key.
void generationOneSurvivesInKeyA(const ConfigStore &store)
{
    TEST_ASSERT_EQUAL_UINT32(1, store.generation());

    SnapshotHeader h;
    TEST_ASSERT_TRUE_MESSAGE(SnapshotCodec::peek(blobs.raw(kConfigKeyA),
                                                 blobs.rawLength(kConfigKeyA), kConfigMagic, h),
                             "the previous generation no longer decodes in its key");
    TEST_ASSERT_EQUAL_UINT32(1, h.generation);
}

} // namespace

void a_configuration_survives_commit_and_load()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);

    const ConfigDocument in = namedDocument(p, "FIRST");
    TEST_ASSERT_TRUE(store.commit(in, valid).ok());

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    reader.load(out, ConfigValidate::checkDocument, defaults);
    TEST_ASSERT_EQUAL_STRING("FIRST", out.bridge.setupSsid);
    TEST_ASSERT_EQUAL_UINT16(in.bridge.enabledModes, out.bridge.enabledModes);
    TEST_ASSERT_EQUAL_UINT8(in.cameras[0].slot, out.cameras[0].slot);
    TEST_ASSERT_EQUAL_STRING(in.cameras[0].osdName, out.cameras[0].osdName);
}

void the_first_commit_fills_both_keys_and_the_next_alternates()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);

    // Nothing usable in either key, so the first commit writes generation 1 to
    // A and generation 2 to B.
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "FIRST"), valid).ok());
    TEST_ASSERT_EQUAL_UINT32(2, store.generation());
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)store.loadResult());

    SnapshotHeader a, b;
    TEST_ASSERT_TRUE(SnapshotCodec::peek(blobs.raw(kConfigKeyA), blobs.rawLength(kConfigKeyA),
                                         kConfigMagic, a));
    TEST_ASSERT_TRUE(SnapshotCodec::peek(blobs.raw(kConfigKeyB), blobs.rawLength(kConfigKeyB),
                                         kConfigMagic, b));
    TEST_ASSERT_EQUAL_UINT32(1, a.generation);
    TEST_ASSERT_EQUAL_UINT32(2, b.generation);

    // The next generation goes to the OTHER key, which is the whole point of
    // the pair: the previous one is never the thing being overwritten.
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "SECOND"), valid).ok());
    TEST_ASSERT_EQUAL_UINT32(3, store.generation());
    TEST_ASSERT_TRUE(SnapshotCodec::peek(blobs.raw(kConfigKeyA), blobs.rawLength(kConfigKeyA),
                                         kConfigMagic, a));
    TEST_ASSERT_EQUAL_UINT32(3, a.generation);
}

void commit_refuses_a_document_the_validator_rejects()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);

    // Invalid is refused, never coerced -- and refused before anything is
    // written, so an invalid document cannot cost the store a generation.
    ConfigDocument bad = ConfigDefaults::make(p);
    bad.bridge.enabledModes = 0;
    TEST_ASSERT_FALSE(store.commit(bad, valid).ok());
    TEST_ASSERT_EQUAL_UINT32(0, store.generation());
    TEST_ASSERT_EQUAL_UINT16(0, blobs.rawLength(kConfigKeyA));
    TEST_ASSERT_EQUAL_UINT16(0, blobs.rawLength(kConfigKeyB));
}

void a_refused_commit_carries_the_validators_field_reason_and_slot()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);

    // The Setup page has to name the control or the row it is refusing, so the
    // store hands back the verdict it was given rather than a bool the page
    // would have to re-validate to interpret. Slot 2's default OSD name is
    // CAM2; a lowercase first character refuses on charset and NAMES the row,
    // which a document-wide refusal could not do.
    ConfigDocument bad = ConfigDefaults::make(p);
    bad.cameras[1].osdName[0] = 'a';

    const CommitResult r = store.commit(bad, valid);
    TEST_ASSERT_FALSE(r.ok());
    TEST_ASSERT_EQUAL((int)CommitStatus::Invalid, (int)r.status);
    TEST_ASSERT_EQUAL((int)ConfigField::CameraOsdName, (int)r.verdict.field);
    TEST_ASSERT_EQUAL((int)ConfigReason::OsdNameCharset, (int)r.verdict.reason);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(2, r.verdict.slot, "the refusal did not name the row");

    // Refused before anything is written: no generation spent, no key touched.
    TEST_ASSERT_EQUAL_UINT32(0, store.generation());
    TEST_ASSERT_EQUAL_UINT16(0, blobs.rawLength(kConfigKeyA));
    TEST_ASSERT_EQUAL_UINT16(0, blobs.rawLength(kConfigKeyB));
}

void a_storage_failure_is_not_reported_as_an_invalid_document()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    holdFirstInKeyA(store, p);

    // The document was never in question -- the backend was. Were this
    // reported as Invalid, the Setup page would blame a field the pilot had got
    // right, so the verdict stays default and the status is what distinguishes
    // them.
    blobs.failNextWrite(kConfigKeyB);
    const CommitResult r = store.commit(namedDocument(p, "SECOND"), valid);
    TEST_ASSERT_FALSE(r.ok());
    TEST_ASSERT_EQUAL((int)CommitStatus::StorageError, (int)r.status);
    TEST_ASSERT_TRUE_MESSAGE(r.verdict.ok, "a storage failure carried a validation refusal");
    TEST_ASSERT_EQUAL((int)ConfigField::None, (int)r.verdict.field);
    TEST_ASSERT_EQUAL((int)ConfigReason::Ok, (int)r.verdict.reason);
}

void a_write_that_fails_leaves_the_previous_generation_authoritative()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    holdFirstInKeyA(store, p);

    blobs.failNextWrite(kConfigKeyB);
    TEST_ASSERT_FALSE(store.commit(namedDocument(p, "SECOND"), valid).ok());
    generationOneSurvivesInKeyA(store);
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(0, blobs.rawLength(kConfigKeyB),
                                     "a write that returned false still stored something");

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)reader.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING("FIRST", out.bridge.setupSsid);
}

void a_torn_write_leaves_the_previous_generation_authoritative()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    holdFirstInKeyA(store, p);

    // The write says it worked and stored half a blob. Only the read-back and
    // the byte compare can catch this, which is why a commit does both.
    blobs.tearNextWrite(kConfigKeyB, 40);
    TEST_ASSERT_FALSE(store.commit(namedDocument(p, "SECOND"), valid).ok());
    generationOneSurvivesInKeyA(store);

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)reader.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING("FIRST", out.bridge.setupSsid);
}

void a_read_back_that_fails_leaves_the_previous_generation_authoritative()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    holdFirstInKeyA(store, p);

    // The bytes landed; the verification could not be made. The commit does not
    // switch, so generation 1 stays the authority. What the key now holds is
    // sound and a later load may adopt it -- that is the A/B pair working, not
    // a loss, and the invariant claimed here is only that 1 survived.
    blobs.failNextRead(kConfigKeyB);
    TEST_ASSERT_FALSE(store.commit(namedDocument(p, "SECOND"), valid).ok());
    generationOneSurvivesInKeyA(store);
}

void a_read_back_that_returns_other_bytes_leaves_the_previous_generation_authoritative()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    holdFirstInKeyA(store, p);

    // A read that succeeds and hands back something else: caught by the byte
    // compare, which is the reason a commit compares rather than trusting the
    // write's own return value.
    blobs.corruptNextRead(kConfigKeyB, 20);
    TEST_ASSERT_FALSE(store.commit(namedDocument(p, "SECOND"), valid).ok());
    generationOneSurvivesInKeyA(store);
}

void one_unusable_key_loads_the_other_and_reports_degraded()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "FIRST"), valid).ok());
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "SECOND"), valid).ok());

    // Both keys valid is Ok; then the newer one is destroyed under the store.
    ConfigStore both(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)both.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING("SECOND", out.bridge.setupSsid);

    placeJunk(kConfigKeyA); // generation 3, SECOND

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)reader.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING_MESSAGE("FIRST", out.bridge.setupSsid,
                                     "the surviving generation was not the one loaded");
}

void nothing_usable_loads_the_defaults_and_reports_reset()
{
    const PairSet p = twoPaired();
    const ConfigDefaulter defaults{&p};

    placeJunk(kConfigKeyA);
    placeJunk(kConfigKeyB);
    ConfigStore store(kConfigKeyA, kConfigKeyB);

    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_UINT32(0, store.generation());

    // The defaults are built AROUND the paired set that survived, so the
    // entries are present even though no configuration snapshot was.
    TEST_ASSERT_TRUE(ConfigValidate::check(out, p).ok);
    TEST_ASSERT_EQUAL_UINT8(1, out.cameras[0].slot);
    TEST_ASSERT_EQUAL_UINT8(2, out.cameras[1].slot);
}

// Diagnostics surface a reset where something held failed its check. A store
// that never held anything lost nothing, and saying otherwise tells a new
// bridge's owner that their configuration was reset and their pairings lost.
void a_store_never_written_loads_the_defaults_as_blank()
{
    const PairSet p = twoPaired();
    const ConfigDefaulter defaults{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Blank, (int)store.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_UINT32(0, store.generation());
    TEST_ASSERT_TRUE(ConfigValidate::check(out, p).ok);

    PairStore pairs(kPairKeyA, kPairKeyB);
    PairSet set;
    TEST_ASSERT_EQUAL((int)LoadResult::Blank, (int)pairs.load(set, PairValid(), PairDefaulter()));
}

// Blank is only what the backend calls Absent in BOTH keys. A read that could
// not look, or one key holding anything, is never taken for a new store.
void a_store_is_blank_only_when_both_keys_are_absent()
{
    const PairSet p = twoPaired();
    const ConfigDefaulter defaults{&p};
    ConfigDocument out;

    blobs.failNextRead(kConfigKeyA);
    ConfigStore a(kConfigKeyA, kConfigKeyB);
    TEST_ASSERT_EQUAL_MESSAGE((int)LoadResult::Reset, (int)a.load(out, ConfigValidate::checkDocument, defaults),
                              "a failed read passed for a key holding nothing");

    blobs = MemoryBlobStore();
    placeJunk(kConfigKeyB);
    ConfigStore b(kConfigKeyA, kConfigKeyB);
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)b.load(out, ConfigValidate::checkDocument, defaults));
}

// A new bridge's first Save: nothing to spare in the other key, so both keys are
// filled and the store is Ok at once, in memory and at the next boot.
void a_blank_stores_first_commit_fills_both_keys()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    store.load(out, ConfigValidate::checkDocument, defaults);

    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "FIRST"), valid).ok());
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)store.loadResult());
    TEST_ASSERT_EQUAL_UINT32(2, store.generation());

    SnapshotHeader a, b;
    TEST_ASSERT_TRUE(SnapshotCodec::peek(blobs.raw(kConfigKeyA), blobs.rawLength(kConfigKeyA), kConfigMagic, a));
    TEST_ASSERT_TRUE(SnapshotCodec::peek(blobs.raw(kConfigKeyB), blobs.rawLength(kConfigKeyB), kConfigMagic, b));
    TEST_ASSERT_EQUAL_UINT32(1, a.generation);
    TEST_ASSERT_EQUAL_UINT32(2, b.generation);

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    ConfigDocument back;
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)reader.load(back, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING("FIRST", back.bridge.setupSsid);

    // The next commit alternates as any other does: onto generation 1's key.
    TEST_ASSERT_TRUE(reader.commit(namedDocument(p, "SECOND"), valid).ok());
    TEST_ASSERT_TRUE(SnapshotCodec::peek(blobs.raw(kConfigKeyA), blobs.rawLength(kConfigKeyA), kConfigMagic, a));
    TEST_ASSERT_EQUAL_UINT32(3, a.generation);
}

// The second key's write fails: the Save still landed in the first, so the
// commit is Ok, and the store says Degraded because it now is.
void a_blank_stores_first_commit_is_saved_when_the_second_key_fails()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    store.load(out, ConfigValidate::checkDocument, defaults);

    blobs.failNextWrite(kConfigKeyB);
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "FIRST"), valid).ok());
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)store.loadResult());
    TEST_ASSERT_EQUAL_UINT32(1, store.generation());

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    ConfigDocument back;
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)reader.load(back, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING("FIRST", back.bridge.setupSsid);
}

void the_schema_declaration_names_use_migrate_and_reject()
{
    // Firmware declares which schemas it uses directly, migrates, or
    // must reject. The pair document is at schema 1 and the configuration at 2,
    // whose schema 1 selects Migrate with deliberately no migration behind it
    // -- a_schema_one_store_resets_once_and_keeps_both_snapshots.
    TEST_ASSERT_EQUAL((int)SchemaDisposition::UseDirectly,
                      (int)ConfigStore::disposition(kConfigSchema));
    TEST_ASSERT_EQUAL((int)SchemaDisposition::Reject,
                      (int)ConfigStore::disposition((uint16_t)(kConfigSchema + 1)));
    TEST_ASSERT_EQUAL((int)SchemaDisposition::Migrate,
                      (int)ConfigStore::disposition((uint16_t)(kConfigSchema - 1)));

    TEST_ASSERT_EQUAL((int)SchemaDisposition::UseDirectly,
                      (int)PairStore::disposition(kPairSchema));
    TEST_ASSERT_EQUAL((int)SchemaDisposition::Reject,
                      (int)PairStore::disposition((uint16_t)(kPairSchema + 1)));
}

void a_newer_schema_is_never_a_candidate_even_at_a_higher_generation()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "FIRST"), valid).ok());

    // What a downgraded image meets: the other key holds a sound snapshot at a
    // schema it cannot read, written by newer firmware at a far higher
    // generation. Generation does not beat schema -- an unreadable document is
    // not a candidate at all, so it never wins the comparison.
    uint8_t forged[SnapshotCodec::kConfigBytes];
    placeNewerSchema(kConfigKeyB, p, 99, forged);

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)reader.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING_MESSAGE("FIRST", out.bridge.setupSsid,
                                     "a schema this image cannot read was loaded anyway");
    TEST_ASSERT_EQUAL_UINT32(1, reader.generation());
}

void a_newer_schema_snapshot_is_left_byte_for_byte_by_load()
{
    const PairSet p = twoPaired();
    const ConfigDefaulter defaults{&p};

    uint8_t forged[SnapshotCodec::kConfigBytes];
    const uint16_t n = placeNewerSchema(kConfigKeyA, p, 7, forged);

    // A source that was never migrated is not
    // destroyed. Nothing on the load path writes, so falling to the defaults
    // must leave the refused snapshot exactly where it was -- this is downgrade
    // safety, not merely classification, and it is what makes re-upgrading to
    // the firmware that wrote it a recovery rather than a loss.
    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));

    TEST_ASSERT_EQUAL_UINT16_MESSAGE(n, blobs.rawLength(kConfigKeyA),
                                     "load changed the length of a snapshot it refused");
    TEST_ASSERT_EQUAL_UINT8_ARRAY_MESSAGE(forged, blobs.raw(kConfigKeyA), n,
                                          "load rewrote a snapshot it refused");
}

// A snapshot as the schema-1 image wrote it: today's layout WITHOUT the
// camera-function byte that follows the network name, so one byte shorter and
// its header saying so. Built from the encoder rather than typed out, so it
// moves with every field before the one it removes.
uint16_t forgeSchemaOne(const ConfigDocument &d, uint32_t gen, uint8_t *buf)
{
    uint16_t n = SnapshotCodec::encodeConfig(d, gen, buf, SnapshotCodec::kConfigBytes);
    TEST_ASSERT_TRUE(n > 0);
    const uint16_t at = (uint16_t)(kSnapshotHeaderBytes + 2 + 3 * SnapshotCodec::kControlBytes + 1 +
                                   (kSetupSsidChars + 1));
    memmove(buf + at, buf + at + 1, (size_t)(n - at - 1));
    n = (uint16_t)(n - 1);
    const uint16_t payload = (uint16_t)(n - kSnapshotHeaderBytes - kSnapshotCrcBytes);
    buf[10] = (uint8_t)(payload & 0xFF);
    buf[11] = (uint8_t)(payload >> 8);
    resealAtSchema(buf, n, 1);
    return n;
}

// The camera-function byte is schema 2's, and schema 1 has NO migration. What
// a schema-2 image meets on a store a schema-1 image wrote is both keys at
// schema 1: Migrate, with nothing behind it, so neither is a candidate and the
// load is Reset -- the answer wherever migration cannot complete. The defaults
// carry the function ON, and both refused snapshots are still byte-for-byte in
// their keys, so a later image may yet migrate them.
void a_schema_one_store_resets_once_and_keeps_both_snapshots()
{
    const PairSet p = twoPaired();
    const ConfigDefaulter defaults{&p};

    ConfigDocument old = namedDocument(p, "SCHEMAONE");
    old.bridge.osdSend = false;
    uint8_t a[SnapshotCodec::kConfigBytes];
    uint8_t b[SnapshotCodec::kConfigBytes];
    const uint16_t na = forgeSchemaOne(old, 4, a);
    const uint16_t nb = forgeSchemaOne(old, 5, b);
    TEST_ASSERT_EQUAL_UINT16(SnapshotCodec::kConfigBytes - 1, na);
    TEST_ASSERT_EQUAL((int)SchemaDisposition::Migrate, (int)ConfigStore::disposition(1));
    TEST_ASSERT_TRUE(blobs.write(kConfigKeyA, a, na));
    TEST_ASSERT_TRUE(blobs.write(kConfigKeyB, b, nb));

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_TRUE_MESSAGE(out.bridge.cameraFunction, "the reset did not turn the camera function on");
    TEST_ASSERT_TRUE(out.bridge.osdSend);
    TEST_ASSERT_EQUAL_STRING("triklet", out.bridge.setupSsid);

    TEST_ASSERT_EQUAL_UINT16(na, blobs.rawLength(kConfigKeyA));
    TEST_ASSERT_EQUAL_UINT8_ARRAY_MESSAGE(a, blobs.raw(kConfigKeyA), na, "load rewrote a schema-1 snapshot");
    TEST_ASSERT_EQUAL_UINT16(nb, blobs.rawLength(kConfigKeyB));
    TEST_ASSERT_EQUAL_UINT8_ARRAY_MESSAGE(b, blobs.raw(kConfigKeyB), nb, "load rewrote a schema-1 snapshot");
}

void an_assigned_selector_at_the_usable_edges_survives_commit_and_load()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    // The usable boundary span is 911..2090, and both ends are documents
    // the validator accepts. They are carried through the STORE here -- the A/B
    // keys, the generation, the CRC and the read-back, all new in this slice --
    // rather than through the codec, which already pins a boundary at 1500.
    const uint16_t edges[2] = {911, 2090};
    for (uint8_t i = 0; i < 2; i++)
    {
        ConfigDocument in = ConfigDefaults::make(p);
        in.bridge.mode.kind = ControlKind::Selector;
        in.bridge.mode.aux = 1;
        in.bridge.mode.boundaryUs = edges[i];
        TEST_ASSERT_TRUE_MESSAGE(ConfigValidate::check(in, p).ok,
                                 "a usable boundary edge stopped validating");

        blobs = MemoryBlobStore();
        ConfigStore store(kConfigKeyA, kConfigKeyB);
        TEST_ASSERT_TRUE(store.commit(in, valid).ok());

        ConfigStore reader(kConfigKeyA, kConfigKeyB);
        ConfigDocument out;
        reader.load(out, ConfigValidate::checkDocument, defaults);
        TEST_ASSERT_EQUAL_UINT16_MESSAGE(edges[i], out.bridge.mode.boundaryUs,
                                         "a boundary at a usable edge did not survive");
        TEST_ASSERT_EQUAL((int)ControlKind::Selector, (int)out.bridge.mode.kind);
        TEST_ASSERT_EQUAL_UINT8(1, out.bridge.mode.aux);
    }
}

void the_paired_set_uses_the_same_store()
{
    const PairValid valid;
    const PairDefaulter defaults;

    PairStore store(kPairKeyA, kPairKeyB);

    const PairSet in = twoPaired();
    TEST_ASSERT_TRUE(store.commit(in, valid).ok());

    PairStore reader(kPairKeyA, kPairKeyB);
    PairSet out;
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)reader.load(out, valid, defaults));
    TEST_ASSERT_EQUAL_UINT8(1, out.records[0].slot);
    TEST_ASSERT_EQUAL_UINT8(2, out.records[1].slot);
    TEST_ASSERT_EQUAL_UINT8(kCameraBondBytes, out.records[0].bondLen);
    TEST_ASSERT_EQUAL_UINT8_ARRAY(in.records[1].bond, out.records[1].bond, kCameraBondBytes);
    TEST_ASSERT_EQUAL_UINT8(0, out.records[2].slot);
}

// The load's slot preference, and its limit. A key holding a snapshot this
// image cannot read is taken LAST out of Reset, and is not reserved after that.

void a_first_commit_after_reset_takes_the_free_key_not_the_newer_schema()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    uint8_t forged[SnapshotCodec::kConfigBytes];
    const uint16_t n = placeNewerSchema(kConfigKeyA, p, 99, forged);

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));

    // The pilot's first Save Changes on the downgraded image. A free key exists,
    // so the snapshot the newer firmware left is not what pays for it.
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "SAVED"), valid).ok());
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(n, blobs.rawLength(kConfigKeyA),
                                     "the first commit took a key it could not read");
    TEST_ASSERT_EQUAL_MESSAGE(0, memcmp(blobs.raw(kConfigKeyA), forged, n),
                              "the first commit took a key it could not read");

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    ConfigDocument back;
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)reader.load(back, valid, defaults));
    TEST_ASSERT_EQUAL_STRING("SAVED", back.bridge.setupSsid);
}

void the_free_key_preference_is_best_effort_and_reserves_nothing()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    uint8_t forged[SnapshotCodec::kConfigBytes];
    placeNewerSchema(kConfigKeyA, p, 99, forged);

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    store.load(out, ConfigValidate::checkDocument, defaults);
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "SAVED"), valid).ok());

    // The SECOND save. Commits alternate, so the key the preference spared is
    // now the target and is taken: the rule buys one commit, not a
    // reservation.
    // Pinned deliberately -- this is the limit of the guarantee, not a defect.
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "AGAIN"), valid).ok());

    SnapshotHeader h;
    TEST_ASSERT_TRUE(SnapshotCodec::peek(blobs.raw(kConfigKeyA), blobs.rawLength(kConfigKeyA),
                                         kConfigMagic, h));
    TEST_ASSERT_EQUAL_UINT16_MESSAGE(kConfigSchema, h.schema,
                                     "the second commit did not reclaim the key");
    TEST_ASSERT_EQUAL_UINT32(2, h.generation);

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    ConfigDocument back;
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)reader.load(back, valid, defaults));
    TEST_ASSERT_EQUAL_STRING("AGAIN", back.bridge.setupSsid);
}

void two_unreadable_newer_snapshots_still_leave_the_store_writable()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    // The REALISTIC downgrade: a store in service holds two snapshots, so after
    // one both keys are sound and unreadable. Neither can be spared without
    // making the bridge permanently unconfigurable, so the commit proceeds.
    uint8_t forged[SnapshotCodec::kConfigBytes];
    for (uint8_t key = kConfigKeyA; key <= kConfigKeyB; key++)
    {
        placeNewerSchema(key, p, (uint32_t)(97 + key), forged);
    }

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_TRUE_MESSAGE(
        store.commit(namedDocument(p, "SAVED"), valid).ok(),
        "a downgraded bridge with two newer snapshots could never be configured again");

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    ConfigDocument back;
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)reader.load(back, valid, defaults));
    TEST_ASSERT_EQUAL_STRING("SAVED", back.bridge.setupSsid);
}

void a_refused_snapshot_of_this_schema_is_taken_before_a_newer_one()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    uint8_t forged[SnapshotCodec::kConfigBytes];
    const uint16_t fn = placeNewerSchema(kConfigKeyA, p, 9, forged);

    // B is sound and at THIS schema, and validation refuses it: no mode enabled.
    // Both keys are unusable, but only A is unusable for belonging to
    // another firmware, so B is the one that pays.
    ConfigDocument broken = namedDocument(p, "MINE");
    broken.bridge.enabledModes = 0;
    uint8_t mine[SnapshotCodec::kConfigBytes];
    const uint16_t mn = SnapshotCodec::encodeConfig(broken, 4, mine, (uint16_t)sizeof(mine));
    TEST_ASSERT_TRUE(mn > 0);
    TEST_ASSERT_TRUE(blobs.write(kConfigKeyB, mine, mn));

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "SAVED"), valid).ok());

    TEST_ASSERT_EQUAL_UINT16_MESSAGE(fn, blobs.rawLength(kConfigKeyA),
                                     "the newer-schema key was taken before this image's own");
    TEST_ASSERT_EQUAL_MESSAGE(0, memcmp(blobs.raw(kConfigKeyA), forged, fn),
                              "the newer-schema key was taken before this image's own");
}

void the_newest_valid_generation_wins_whichever_key_holds_it()
{
    const PairSet p = twoPaired();
    const ConfigDefaulter defaults{&p};

    // Two independently verifiable snapshots, and the newest VALID one
    // is the authority. Mirrored deliberately -- with the newer generation only
    // ever in B, a store that merely kept the last key it read would pass, and
    // this case is meant to be the evidence for newest-valid-wins, not a
    // coincidence.
    for (uint8_t newerInA = 0; newerInA < 2; newerInA++)
    {
        const uint8_t newKey = newerInA ? kConfigKeyA : kConfigKeyB;
        const uint8_t oldKey = newerInA ? kConfigKeyB : kConfigKeyA;

        blobs = MemoryBlobStore();
        placeConfig(oldKey, namedDocument(p, "OLD"), 1);
        placeConfig(newKey, namedDocument(p, "NEW"), 2);

        const uint16_t oldLen = blobs.rawLength(oldKey);
        const uint16_t newLen = blobs.rawLength(newKey);
        uint8_t oldCopy[SnapshotCodec::kConfigBytes];
        uint8_t newCopy[SnapshotCodec::kConfigBytes];
        memcpy(oldCopy, blobs.raw(oldKey), oldLen);
        memcpy(newCopy, blobs.raw(newKey), newLen);

        ConfigStore store(kConfigKeyA, kConfigKeyB);
        ConfigDocument out;
        TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)store.load(out, ConfigValidate::checkDocument, defaults));
        TEST_ASSERT_EQUAL_STRING_MESSAGE("NEW", out.bridge.setupSsid,
                                         "an older generation was loaded over a newer one");
        TEST_ASSERT_EQUAL_UINT32(2, store.generation());

        // Both keys are still exactly as they were: nothing on the load path
        // writes, and the generation that lost is not the generation destroyed.
        TEST_ASSERT_EQUAL_UINT16(oldLen, blobs.rawLength(oldKey));
        TEST_ASSERT_EQUAL_UINT16(newLen, blobs.rawLength(newKey));
        TEST_ASSERT_EQUAL_MESSAGE(0, memcmp(blobs.raw(oldKey), oldCopy, oldLen),
                                  "load wrote the key it did not choose");
        TEST_ASSERT_EQUAL_MESSAGE(0, memcmp(blobs.raw(newKey), newCopy, newLen),
                                  "load wrote the key it chose");
    }
}

void a_commit_out_of_reset_fills_both_keys_that_hold_nothing_usable()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    placeJunk(kConfigKeyA);
    placeJunk(kConfigKeyB);
    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));

    // Junk spares nothing, so the first commit out of Reset writes both keys
    // and the two snapshots stand at once, as on a Blank store.
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "FIRST"), valid).ok());
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)store.loadResult());
    TEST_ASSERT_EQUAL_UINT32(2, store.generation());

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)reader.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING("FIRST", out.bridge.setupSsid);
}

void a_commit_out_of_reset_reports_degraded_while_a_newer_snapshot_is_spared()
{
    const PairSet p = twoPaired();
    const ConfigValid valid{&p};
    const ConfigDefaulter defaults{&p};

    uint8_t forged[SnapshotCodec::kConfigBytes];
    placeJunk(kConfigKeyA);
    (void)placeNewerSchema(kConfigKeyB, p, 99, forged);
    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));

    // The newer firmware's snapshot is left for one commit, so there is one
    // snapshot where the store wants two -- and the store says so. Without
    // this case nothing reads loadResult() and the rule could be inverted with
    // no test failing.
    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "FIRST"), valid).ok());
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)store.loadResult());

    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "SECOND"), valid).ok());
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)store.loadResult());
}

// Reconciliation's orphan-entry case (a CameraConfig with no PairRecord),
// which a cross-store rule at load would make unreachable. The document must
// SURVIVE an interrupted Remove -- Reconcile drops the orphan at the next
// commit -- rather than costing the pilot every control assignment, every
// camera name and the network name.
void an_interrupted_remove_keeps_the_configuration_instead_of_resetting_it()
{
    const PairSet before = twoPaired();
    const PairSet after = onePaired();
    const ConfigValid validBefore{&before};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    TEST_ASSERT_TRUE(store.commit(namedDocument(before, "PILOTSOWN"), validBefore).ok());
    TEST_ASSERT_TRUE(store.commit(namedDocument(before, "PILOTSOWN"), validBefore).ok());

    // Next boot: PairStore has lost slot 2, both snapshots still name it.
    const ConfigDefaulter defaults{&after};
    ConfigStore booting(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)booting.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING("PILOTSOWN", out.bridge.setupSsid);
    // The orphan is still present: removing it is Reconcile's job, not load's.
    TEST_ASSERT_EQUAL_UINT8(2, out.cameras[1].slot);
}

// The generation choice must not turn on a cross-store mismatch. With the
// orphan-bearing snapshot NEWER than one predating the pairing, a load that
// checked the cross-store rule would refuse the newer and silently adopt the
// older -- a rollback surfaced only as StorageDegraded, which names storage
// rather than the settings it reverted.
void the_newest_generation_wins_even_when_it_names_a_removed_slot()
{
    const PairSet one = onePaired();
    const PairSet two = twoPaired();
    const ConfigValid validOne{&one};
    const ConfigValid validTwo{&two};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    TEST_ASSERT_TRUE(store.commit(namedDocument(one, "OLDER"), validOne).ok());
    TEST_ASSERT_TRUE(store.commit(namedDocument(two, "NEWER"), validTwo).ok());

    const ConfigDefaulter defaults{&one};
    ConfigStore booting(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)booting.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING("NEWER", out.bridge.setupSsid);
    TEST_ASSERT_EQUAL_UINT32(3, booting.generation());
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_configuration_survives_commit_and_load);
    RUN_TEST(the_first_commit_fills_both_keys_and_the_next_alternates);
    RUN_TEST(commit_refuses_a_document_the_validator_rejects);
    RUN_TEST(a_refused_commit_carries_the_validators_field_reason_and_slot);
    RUN_TEST(a_storage_failure_is_not_reported_as_an_invalid_document);
    RUN_TEST(a_write_that_fails_leaves_the_previous_generation_authoritative);
    RUN_TEST(a_torn_write_leaves_the_previous_generation_authoritative);
    RUN_TEST(a_read_back_that_fails_leaves_the_previous_generation_authoritative);
    RUN_TEST(a_read_back_that_returns_other_bytes_leaves_the_previous_generation_authoritative);
    RUN_TEST(one_unusable_key_loads_the_other_and_reports_degraded);
    RUN_TEST(the_newest_valid_generation_wins_whichever_key_holds_it);
    RUN_TEST(nothing_usable_loads_the_defaults_and_reports_reset);
    RUN_TEST(a_store_never_written_loads_the_defaults_as_blank);
    RUN_TEST(a_store_is_blank_only_when_both_keys_are_absent);
    RUN_TEST(a_blank_stores_first_commit_fills_both_keys);
    RUN_TEST(a_blank_stores_first_commit_is_saved_when_the_second_key_fails);
    RUN_TEST(a_commit_out_of_reset_fills_both_keys_that_hold_nothing_usable);
    RUN_TEST(a_commit_out_of_reset_reports_degraded_while_a_newer_snapshot_is_spared);
    RUN_TEST(the_schema_declaration_names_use_migrate_and_reject);
    RUN_TEST(a_newer_schema_is_never_a_candidate_even_at_a_higher_generation);
    RUN_TEST(a_newer_schema_snapshot_is_left_byte_for_byte_by_load);
    RUN_TEST(a_schema_one_store_resets_once_and_keeps_both_snapshots);
    RUN_TEST(a_first_commit_after_reset_takes_the_free_key_not_the_newer_schema);
    RUN_TEST(the_free_key_preference_is_best_effort_and_reserves_nothing);
    RUN_TEST(two_unreadable_newer_snapshots_still_leave_the_store_writable);
    RUN_TEST(a_refused_snapshot_of_this_schema_is_taken_before_a_newer_one);
    RUN_TEST(an_assigned_selector_at_the_usable_edges_survives_commit_and_load);
    RUN_TEST(the_paired_set_uses_the_same_store);
    RUN_TEST(an_interrupted_remove_keeps_the_configuration_instead_of_resetting_it);
    RUN_TEST(the_newest_generation_wins_even_when_it_names_a_removed_slot);
    return UNITY_END();
}
