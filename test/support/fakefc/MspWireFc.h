#pragma once

#include <stdint.h>

#include "ControlSample.h"
#include "MspWire.h"

class MspWireFc
{
public:
    enum class Reply : uint8_t
    {
        Answer,
        Silent,
        Error,
        Unsendable,
    };

    static const uint8_t kMaxTracked = 16;

    static const uint8_t kHistory = 64;

    MspWireFc();
    ~MspWireFc();

    bool write(const uint8_t *data, uint8_t len);

    void setReply(uint16_t cmd, Reply r);
    void acceptWrites(bool yes) { acceptWrites_ = yes; }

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

    void setExtendedFlagBytes(uint8_t n) { extraFlagBytes_ = n; }

    void setInavArmingFlags(uint32_t f) { inavArmingFlags_ = f; }

    void setBfFlightModeFlags(uint32_t f) { bfFlightModeFlags_ = f; }

    void setBoxIds(const uint8_t *ids, uint8_t n);

    void setStatusPayloadCap(uint8_t cap) { statusCap_ = cap; }

    void setRc(const uint16_t *values, uint8_t count);

    void setRxMap(const uint8_t *bytes, uint8_t n);

    uint32_t requestCount(uint16_t cmd) const;
    void resetCounts();

    uint8_t historyLength() const { return histLen_; }
    uint16_t historyAt(uint8_t i) const { return i < histLen_ ? hist_[i] : 0; }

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
    uint8_t rxMap_[8];
    uint8_t rxMapLen_;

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
