#pragma once

#include <string.h>

#include "BlobKeys.h"
#include "BlobStore.h"
#include "ConfigDocument.h"
#include "ConfigValidate.h"
#include "LoadResult.h"
#include "SnapshotCodec.h"

// The A/B snapshot store, instantiated once per document.

// Migrate has no implementation: an older schema is unusable, so it loads
// Reset with safe defaults.
enum class SchemaDisposition : uint8_t
{
    UseDirectly,
    Migrate,
    Reject,
};

enum class CommitStatus : uint8_t
{
    Ok,
    Invalid,
    StorageError,
};

inline const char *commitStatusName(CommitStatus s)
{
    switch (s)
    {
    case CommitStatus::Ok:
        return "Ok";
    case CommitStatus::Invalid:
        return "Invalid";
    case CommitStatus::StorageError:
        return "StorageError";
    }
    return "?";
}

// `verdict` is meaningful only when status is Invalid.
struct CommitResult
{
    CommitStatus status;
    Verdict verdict;

    CommitResult(CommitStatus status, const Verdict &verdict)
        : status(status), verdict(verdict) {}

    bool ok() const { return status == CommitStatus::Ok; }
};

template <typename Doc>
struct SnapshotCodecTraits;

template <>
struct SnapshotCodecTraits<PairSet>
{
    static const uint32_t kMagic = kPairMagic;
    static const uint16_t kSchema = kPairSchema;
    static const uint16_t kMaxBytes = SnapshotCodec::kPairBytes;

    static uint16_t encode(const PairSet &d, uint32_t gen, uint8_t *buf, uint16_t cap)
    {
        return SnapshotCodec::encodePair(d, gen, buf, cap);
    }
    static bool decode(const uint8_t *buf, uint16_t len, PairSet &out)
    {
        return SnapshotCodec::decodePair(buf, len, out);
    }
};

template <>
struct SnapshotCodecTraits<ConfigDocument>
{
    static const uint32_t kMagic = kConfigMagic;
    static const uint16_t kSchema = kConfigSchema;
    static const uint16_t kMaxBytes = SnapshotCodec::kConfigBytes;

    static uint16_t encode(const ConfigDocument &d, uint32_t gen, uint8_t *buf, uint16_t cap)
    {
        return SnapshotCodec::encodeConfig(d, gen, buf, cap);
    }
    static bool decode(const uint8_t *buf, uint16_t len, ConfigDocument &out)
    {
        return SnapshotCodec::decodeConfig(buf, len, out);
    }
};

// load() and commit() take separate validators: for a ConfigDocument load
// checks the document alone and commit also checks it against the paired set,
// so an interrupted Remove is reconciled rather than reset.
template <typename Doc>
class SnapshotStore
{
public:
    typedef SnapshotCodecTraits<Doc> Codec;

    SnapshotStore(uint8_t keyA, uint8_t keyB)
        : keyA_(keyA), keyB_(keyB), currentKey_(keyA), haveCurrent_(false),
          currentGeneration_(0), result_(LoadResult::Reset)
    {
    }

    static SchemaDisposition disposition(uint16_t schema)
    {
        if (schema == Codec::kSchema)
            return SchemaDisposition::UseDirectly;
        if (schema < Codec::kSchema)
            return SchemaDisposition::Migrate;
        return SchemaDisposition::Reject;
    }

    // Never writes, so a refused snapshot (a newer schema after a downgrade)
    // stays intact.
    template <typename Validate, typename Defaults>
    LoadResult load(Doc &out, Validate isValid, Defaults makeDefaults)
    {
        const uint8_t keys[2] = {keyA_, keyB_};

        Doc best;
        uint32_t bestGen = 0;
        uint8_t bestKey = keyA_;
        uint8_t usable = 0;
        uint8_t absent = 0;

        for (uint8_t i = 0; i < 2; i++)
        {
            uint8_t buf[Codec::kMaxBytes];
            uint16_t len = (uint16_t)sizeof(buf);
            const BlobRead read = blobRead(keys[i], buf, len);
            if (read == BlobRead::Absent)
            {
                absent++;
            }
            Doc candidate;
            uint32_t gen = 0;
            if (read != BlobRead::Ok || !candidateFrom(buf, len, candidate, gen, isValid))
            {
                continue;
            }
            if (usable == 0 || gen > bestGen)
            {
                best = candidate;
                bestGen = gen;
                bestKey = keys[i];
            }
            usable++;
        }

        // Both keys Absent is Blank, not a loss.
        if (usable == 0)
        {
            out = makeDefaults();
            haveCurrent_ = false;
            currentGeneration_ = 0;
            result_ = (absent == 2) ? LoadResult::Blank : LoadResult::Reset;
            return result_;
        }

        out = best;
        currentKey_ = bestKey;
        haveCurrent_ = true;
        currentGeneration_ = bestGen;
        result_ = (usable == 2) ? LoadResult::Ok : LoadResult::Degraded;
        return result_;
    }

    // Writes to the key not holding the current generation, so a failure
    // leaves the previous one authoritative.
    template <typename Validate>
    CommitResult commit(const Doc &doc, Validate isValid)
    {
        const Verdict v = isValid(doc);
        if (!v.ok)
        {
            return CommitResult(CommitStatus::Invalid, v);
        }

        const bool hadCurrent = haveCurrent_;
        if (!land(doc, isValid))
        {
            return storageError();
        }

        // A first commit fills the other key too, unless it holds a newer
        // firmware's snapshot. A failed second write leaves the store Degraded.
        const bool both = hadCurrent || (overwriteCost(targetKey()) < 2 && land(doc, isValid));
        result_ = both ? LoadResult::Ok : LoadResult::Degraded;
        return CommitResult(CommitStatus::Ok, Verdict());
    }

    LoadResult loadResult() const { return result_; }
    uint32_t generation() const { return currentGeneration_; }

private:
    static CommitResult storageError() { return CommitResult(CommitStatus::StorageError, Verdict()); }

    // `currentKey_` and the generation move only once the write reads back.
    template <typename Validate>
    bool land(const Doc &doc, Validate isValid)
    {
        const uint8_t key = targetKey();
        if (!writeVerified(key, doc, currentGeneration_ + 1, isValid))
        {
            return false;
        }
        currentKey_ = key;
        haveCurrent_ = true;
        ++currentGeneration_;
        return true;
    }

    template <typename Validate>
    bool writeVerified(uint8_t key, const Doc &doc, uint32_t gen, Validate isValid)
    {
        uint8_t written[Codec::kMaxBytes];
        const uint16_t n = Codec::encode(doc, gen, written, (uint16_t)sizeof(written));
        if (n == 0 || !blobWrite(key, written, n))
        {
            return false;
        }

        // Catches a true return with half a blob stored.
        uint8_t back[Codec::kMaxBytes];
        uint16_t backLen = (uint16_t)sizeof(back);
        if (blobRead(key, back, backLen) != BlobRead::Ok)
        {
            return false;
        }
        if (backLen != n || memcmp(back, written, n) != 0)
        {
            return false;
        }

        // decode() runs peek() (magic, length, CRC) itself.
        Doc verified;
        if (!Codec::decode(back, backLen, verified))
        {
            return false;
        }
        // A refusal here is a codec round trip that lost a field, so it is a
        // storage error, not Invalid.
        return isValid(verified).ok;
    }

    uint8_t targetKey()
    {
        if (haveCurrent_)
        {
            return (currentKey_ == keyA_) ? keyB_ : keyA_;
        }
        return (overwriteCost(keyB_) < overwriteCost(keyA_)) ? keyB_ : keyA_;
    }

    // 0: nothing any image could use. 1: this image's schema. 2: a sound
    // snapshot at another schema, another firmware's settings, so the last
    // key to overwrite. When both keys hold one the commit still proceeds.
    uint8_t overwriteCost(uint8_t key)
    {
        uint8_t buf[Codec::kMaxBytes];
        uint16_t len = (uint16_t)sizeof(buf);
        if (blobRead(key, buf, len) != BlobRead::Ok)
        {
            return 0;
        }
        SnapshotHeader h;
        if (!SnapshotCodec::peek(buf, len, Codec::kMagic, h))
        {
            return 0;
        }
        return (disposition(h.schema) == SchemaDisposition::UseDirectly) ? 1 : 2;
    }

    template <typename Validate>
    static bool candidateFrom(const uint8_t *buf, uint16_t len, Doc &out, uint32_t &gen, Validate isValid)
    {
        // Structure and CRC, schema, payload, then the document's own rules.
        SnapshotHeader h;
        if (!SnapshotCodec::peek(buf, len, Codec::kMagic, h))
        {
            return false;
        }
        if (disposition(h.schema) != SchemaDisposition::UseDirectly)
        {
            return false;
        }
        if (!Codec::decode(buf, len, out))
        {
            return false;
        }
        if (!isValid(out).ok)
        {
            return false;
        }
        gen = h.generation;
        return true;
    }

    uint8_t keyA_;
    uint8_t keyB_;
    uint8_t currentKey_;
    bool haveCurrent_;
    uint32_t currentGeneration_;
    LoadResult result_;
};

typedef SnapshotStore<PairSet> PairStore;
typedef SnapshotStore<ConfigDocument> ConfigStore;
