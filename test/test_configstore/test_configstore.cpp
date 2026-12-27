#include <string.h>
#include <unity.h>

#include "ConfigDefaults.h"
#include "ConfigValidate.h"
#include "MemoryBlobStore.h"
#include "SnapshotStore.h"
#include "StoreSeed.h"
#include "TextCopy.h"

void setUp()
{
    blobs = MemoryBlobStore();
}
void tearDown() {}

namespace
{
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

struct ConfigValid
{
    const PairSet *paired;
    Verdict operator()(const ConfigDocument &d) const { return ConfigValidate::check(d, *paired); }
};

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

void placeConfig(uint8_t key, const ConfigDocument &d, uint32_t gen)
{
    uint8_t buf[SnapshotCodec::kConfigBytes];
    const uint16_t n = SnapshotCodec::encodeConfig(d, gen, buf, (uint16_t)sizeof(buf));
    TEST_ASSERT_TRUE(n > 0);
    TEST_ASSERT_TRUE(blobs.write(key, buf, n));
}

void holdFirstInKeyA(ConfigStore &store, const PairSet &p)
{
    placeConfig(kConfigKeyA, namedDocument(p, "FIRST"), 1);
    const ConfigDefaulter defaults{&p};
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)store.load(out, ConfigValidate::checkDocument, defaults));
}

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

    ConfigDocument bad = ConfigDefaults::make(p);
    bad.cameras[1].osdName[0] = 'a';

    const CommitResult r = store.commit(bad, valid);
    TEST_ASSERT_FALSE(r.ok());
    TEST_ASSERT_EQUAL((int)CommitStatus::Invalid, (int)r.status);
    TEST_ASSERT_EQUAL((int)ConfigField::CameraOsdName, (int)r.verdict.field);
    TEST_ASSERT_EQUAL((int)ConfigReason::OsdNameCharset, (int)r.verdict.reason);
    TEST_ASSERT_EQUAL_UINT8_MESSAGE(2, r.verdict.slot, "the refusal did not name the row");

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

    ConfigStore both(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)both.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING("SECOND", out.bridge.setupSsid);

    TEST_ASSERT_TRUE(placeJunk(kConfigKeyA));

    ConfigStore reader(kConfigKeyA, kConfigKeyB);
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)reader.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING_MESSAGE("FIRST", out.bridge.setupSsid,
                                     "the surviving generation was not the one loaded");
}

void nothing_usable_loads_the_defaults_and_reports_reset()
{
    const PairSet p = twoPaired();
    const ConfigDefaulter defaults{&p};

    TEST_ASSERT_TRUE(placeJunk(kConfigKeyA));
    TEST_ASSERT_TRUE(placeJunk(kConfigKeyB));
    ConfigStore store(kConfigKeyA, kConfigKeyB);

    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_UINT32(0, store.generation());

    TEST_ASSERT_TRUE(ConfigValidate::check(out, p).ok);
    TEST_ASSERT_EQUAL_UINT8(1, out.cameras[0].slot);
    TEST_ASSERT_EQUAL_UINT8(2, out.cameras[1].slot);
}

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
    TEST_ASSERT_TRUE(placeJunk(kConfigKeyB));
    ConfigStore b(kConfigKeyA, kConfigKeyB);
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)b.load(out, ConfigValidate::checkDocument, defaults));
}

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

    TEST_ASSERT_TRUE(reader.commit(namedDocument(p, "SECOND"), valid).ok());
    TEST_ASSERT_TRUE(SnapshotCodec::peek(blobs.raw(kConfigKeyA), blobs.rawLength(kConfigKeyA), kConfigMagic, a));
    TEST_ASSERT_EQUAL_UINT32(3, a.generation);
}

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

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));

    TEST_ASSERT_EQUAL_UINT16_MESSAGE(n, blobs.rawLength(kConfigKeyA),
                                     "load changed the length of a snapshot it refused");
    TEST_ASSERT_EQUAL_UINT8_ARRAY_MESSAGE(forged, blobs.raw(kConfigKeyA), n,
                                          "load rewrote a snapshot it refused");
}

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

    TEST_ASSERT_TRUE(placeJunk(kConfigKeyA));
    TEST_ASSERT_TRUE(placeJunk(kConfigKeyB));
    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));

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
    TEST_ASSERT_TRUE(placeJunk(kConfigKeyA));
    (void)placeNewerSchema(kConfigKeyB, p, 99, forged);
    ConfigStore store(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Reset, (int)store.load(out, ConfigValidate::checkDocument, defaults));

    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "FIRST"), valid).ok());
    TEST_ASSERT_EQUAL((int)LoadResult::Degraded, (int)store.loadResult());

    TEST_ASSERT_TRUE(store.commit(namedDocument(p, "SECOND"), valid).ok());
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)store.loadResult());
}

void an_interrupted_remove_keeps_the_configuration_instead_of_resetting_it()
{
    const PairSet before = twoPaired();
    const PairSet after = onePaired();
    const ConfigValid validBefore{&before};

    ConfigStore store(kConfigKeyA, kConfigKeyB);
    TEST_ASSERT_TRUE(store.commit(namedDocument(before, "PILOTSOWN"), validBefore).ok());
    TEST_ASSERT_TRUE(store.commit(namedDocument(before, "PILOTSOWN"), validBefore).ok());

    const ConfigDefaulter defaults{&after};
    ConfigStore booting(kConfigKeyA, kConfigKeyB);
    ConfigDocument out;
    TEST_ASSERT_EQUAL((int)LoadResult::Ok, (int)booting.load(out, ConfigValidate::checkDocument, defaults));
    TEST_ASSERT_EQUAL_STRING("PILOTSOWN", out.bridge.setupSsid);
    TEST_ASSERT_EQUAL_UINT8(2, out.cameras[1].slot);
}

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
