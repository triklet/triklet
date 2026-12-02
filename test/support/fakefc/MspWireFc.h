#pragma once

#include <stdint.h>

#include "ControlSample.h"
#include "MspWire.h"

// A flight controller on the wire. It parses real request frames and answers
// with payloads laid out the way the FC lays them out, so an adapter test
// exercises the codec and the decoders rather than a paraphrase of them. What
// it answers with are fixture values, not captures: a test that needs a
// number sets it and reads it back. It is on `mspWire` for its lifetime.

class MspWireFc
{
public:
    enum class Reply : uint8_t
    {
        Answer,
        Silent, // the transaction times out
        Error,  // the FC replies '!'
    };

    // How many distinct commands setReply/requestCount track, sizing both of
    // the arrays below rather than being restated at each bound.
    static const uint8_t kMaxTracked = 16;

    // How many requests the order log keeps before it stops recording.
    static const uint8_t kHistory = 64;

    MspWireFc();
    ~MspWireFc();

    bool write(const uint8_t *data, uint8_t len);

    void setReply(uint16_t cmd, Reply r);
    void acceptWrites(bool yes) { acceptWrites_ = yes; }

    // Betaflight appends a Pascal string INAV does not send.
    void beBetaflight(uint8_t major, uint8_t minor, uint8_t patch);
    void beInav(uint8_t major, uint8_t minor, uint8_t patch);
    void beVariant(const char *fourcc, uint8_t major, uint8_t minor, uint8_t patch);
    void setVariantLength(uint8_t n) { variantLen_ = n; }
    void setApiVersion(uint8_t major, uint8_t minor)
    {
        apiMajor_ = major;
        apiMinor_ = minor;
    }

    void setFailsafeDelay(uint8_t tenths) { failsafeTenths_ = tenths; }
    void setRxFailsafeAsserted(bool a) { rxFailsafe_ = a; }

    // How many extended flight-mode-flag bytes this build emits, which is what
    // moves Betaflight's arming word (bf msp.c:1116-1121).
    void setExtendedFlagBytes(uint8_t n) { extraFlagBytes_ = n; }

    void setInavArmingFlags(uint32_t f) { inavArmingFlags_ = f; }

    // MSP_STATUS's flight-mode flags at offset 6 (bf msp.c:1105), the word
    // the Setup interlock's ARM bit (located through MSP_BOXIDS) is read from.
    void setBfFlightModeFlags(uint32_t f) { bfFlightModeFlags_ = f; }

    // MSP_BOXIDS: the permanent IDs of the ACTIVE boxes, in the order the FC
    // packs their status bits. The default mirrors the pinned
    // capture, where ARM leads; a test that wants ARM elsewhere, or absent,
    // says so.
    void setBoxIds(const uint8_t *ids, uint8_t n);

    // Truncates MSP_STATUS and MSP2_INAV_STATUS payloads to this many bytes:
    // the reply a decoder must decline rather than read short.
    void setStatusPayloadCap(uint8_t cap) { statusCap_ = cap; }

    void setRc(const uint16_t *values, uint8_t count);

    uint32_t requestCount(uint16_t cmd) const;
    void resetCounts();

    // The order requests arrived in, for the tests that care where a write
    // fell relative to a poll. Cleared with the counts.
    uint8_t historyLength() const { return histLen_; }
    uint16_t historyAt(uint8_t i) const { return i < histLen_ ? hist_[i] : 0; }

    // What the FC's OSD text holds after the writes it accepted. Betaflight:
    // pilotConfig.message[slot], as written, NUL-terminated. INAV: the 28
    // bytes of osdCustomElements[index] as sent, and the text part of them.
    const char *bfMessage(uint8_t slot) const;
    uint32_t bfMessageWrites(uint8_t slot) const;
    const uint8_t *inavElement(uint8_t index) const;
    void inavElementText(uint8_t index, char out[16]) const;
    uint32_t inavElementWrites(uint8_t index) const;

private:
    void queue(uint16_t cmd, const uint8_t *payload, uint8_t len, bool error);
    void serve(uint16_t cmd, const uint8_t *payload, uint8_t len);
    bool store(uint16_t cmd, const uint8_t *payload, uint8_t len);

    Reply replyFor(uint16_t cmd) const;

    struct Mode
    {
        uint16_t cmd;
        Reply reply;
    };

    Mode modes_[kMaxTracked];
    uint8_t modeCount_;

    char variant_[4];
    uint8_t variantLen_;
    uint8_t version_[3];
    bool pascalString_;
    uint8_t apiMajor_;
    uint8_t apiMinor_;

    uint8_t failsafeTenths_;
    bool rxFailsafe_;
    uint8_t extraFlagBytes_;
    uint32_t inavArmingFlags_;
    uint32_t bfFlightModeFlags_;
    uint8_t boxIds_[64];
    uint8_t boxIdCount_;
    uint8_t statusCap_;
    uint16_t rc_[ControlSample::kMaxChannels];
    uint8_t rcCount_;

    bool acceptWrites_;

    struct Count
    {
        uint16_t cmd;
        uint32_t n;
    };
    Count counts_[kMaxTracked];
    uint8_t countUsed_;

    uint16_t hist_[kHistory];
    uint8_t histLen_;

    char bfMessage_[4][17];
    uint32_t bfMessageWrites_[4];
    uint8_t inavElement_[8][28];
    uint32_t inavElementWrites_[8];
};
