#include "MspWireFc.h"

#include <string.h>

#include "MspCodec.h"
#include "msp_ids.h"

namespace
{

// bf/src/main/fc/runtime_config.h at 2025.12.5, as it appears on the wire.
// Stated here rather than taken from MspPayloads.h: a fake that borrows the
// decoder's constant agrees with whatever position that constant is given.
const uint32_t kWireBfRxFailsafe = 0x00000004;

struct Builder
{
    uint8_t p[128];
    uint8_t n;

    Builder()
        : n(0) { memset(p, 0, sizeof(p)); }

    void u8(uint8_t v) { p[n++] = v; }
    void u16(uint16_t v)
    {
        u8((uint8_t)v);
        u8((uint8_t)(v >> 8));
    }
    void u32(uint32_t v)
    {
        u16((uint16_t)v);
        u16((uint16_t)(v >> 16));
    }
};

} // namespace

MspWireFc::MspWireFc()
    : modes_(), modeCount_(0), variant_(), variantLen_(4), version_(),
      pascalString_(true), apiMajor_(1), apiMinor_(47),
      failsafeTenths_(15), rxFailsafe_(false),
      extraFlagBytes_(0), inavArmingFlags_(0), bfFlightModeFlags_(0),
      boxIds_(), boxIdCount_(0), statusCap_(255), rc_(), rcCount_(0),
      acceptWrites_(true),
      counts_(), countUsed_(0), hist_(), histLen_(0),
      bfMessage_(), bfMessageWrites_(), inavElement_(), inavElementWrites_()
{
    for (uint8_t i = 0; i < ControlSample::kMaxChannels; i++)
    {
        rc_[i] = 1500;
    }
    rcCount_ = 8;
    beBetaflight(25, 12, 5);

    // Betaflight 2025.12.5's captured MSP_BOXIDS reply begins 00 01 02 05 06:
    // ARM first, as it is on any craft where it is active, since BOXARM is
    // boxId 0 and the reply is in boxId order.
    const uint8_t captured[] = {0, 1, 2, 5, 6};
    setBoxIds(captured, sizeof captured);

    mspWire.fc = this;
}

MspWireFc::~MspWireFc()
{
    if (mspWire.fc == this)
    {
        mspWire.fc = nullptr;
    }
}

void MspWireFc::setBoxIds(const uint8_t *ids, uint8_t n)
{
    boxIdCount_ = n < sizeof boxIds_ ? n : (uint8_t)sizeof boxIds_;
    for (uint8_t i = 0; i < boxIdCount_; i++)
        boxIds_[i] = ids[i];
}

void MspWireFc::beBetaflight(uint8_t major, uint8_t minor, uint8_t patch)
{
    beVariant("BTFL", major, minor, patch);
    pascalString_ = true;
}

void MspWireFc::beInav(uint8_t major, uint8_t minor, uint8_t patch)
{
    // beVariant leaves the Pascal string off, which is INAV's shape already.
    beVariant("INAV", major, minor, patch);
}

void MspWireFc::beVariant(const char *fourcc, uint8_t major, uint8_t minor,
                          uint8_t patch)
{
    for (uint8_t i = 0; i < 4; i++)
        variant_[i] = fourcc[i];
    variantLen_ = 4;
    version_[0] = major;
    version_[1] = minor;
    version_[2] = patch;
    pascalString_ = false;
}

void MspWireFc::setReply(uint16_t cmd, Reply r)
{
    for (uint8_t i = 0; i < modeCount_; i++)
    {
        if (modes_[i].cmd == cmd)
        {
            modes_[i].reply = r;
            return;
        }
    }
    if (modeCount_ < kMaxTracked)
    {
        modes_[modeCount_].cmd = cmd;
        modes_[modeCount_].reply = r;
        modeCount_++;
    }
}

MspWireFc::Reply MspWireFc::replyFor(uint16_t cmd) const
{
    for (uint8_t i = 0; i < modeCount_; i++)
    {
        if (modes_[i].cmd == cmd)
            return modes_[i].reply;
    }
    return Reply::Answer;
}

void MspWireFc::setRc(const uint16_t *values, uint8_t count)
{
    rcCount_ = count < ControlSample::kMaxChannels ? count : ControlSample::kMaxChannels;
    for (uint8_t i = 0; i < rcCount_; i++)
    {
        rc_[i] = values[i];
    }
}

uint32_t MspWireFc::requestCount(uint16_t cmd) const
{
    for (uint8_t i = 0; i < countUsed_; i++)
    {
        if (counts_[i].cmd == cmd)
            return counts_[i].n;
    }
    return 0;
}

void MspWireFc::resetCounts()
{
    countUsed_ = 0;
    histLen_ = 0;
}

const char *MspWireFc::bfMessage(uint8_t slot) const
{
    return slot < 4 ? bfMessage_[slot] : "";
}

uint32_t MspWireFc::bfMessageWrites(uint8_t slot) const
{
    return slot < 4 ? bfMessageWrites_[slot] : 0;
}

const uint8_t *MspWireFc::inavElement(uint8_t index) const
{
    return inavElement_[index < 8 ? index : 0];
}

void MspWireFc::inavElementText(uint8_t index, char out[16]) const
{
    const uint8_t *e = inavElement(index);
    for (uint8_t i = 0; i < 15; i++)
        out[i] = (char)e[13 + i];
    out[15] = 0;
}

uint32_t MspWireFc::inavElementWrites(uint8_t index) const
{
    return index < 8 ? inavElementWrites_[index] : 0;
}

bool MspWireFc::write(const uint8_t *data, uint8_t len)
{
    if (!acceptWrites_)
    {
        return false;
    }

    // MspClient hands over one whole frame per call, which is what lets the
    // command be read straight out of it.
    if (len < 9 || data[0] != '$' || data[1] != 'X' || data[2] != '<')
    {
        return false;
    }
    const uint16_t cmd = (uint16_t)(data[4] | ((uint16_t)data[5] << 8));
    const uint16_t size = (uint16_t)(data[6] | ((uint16_t)data[7] << 8));
    if ((uint16_t)len != (uint16_t)(9 + size))
    {
        return false;
    }

    if (histLen_ < kHistory)
    {
        hist_[histLen_++] = cmd;
    }
    bool found = false;
    for (uint8_t i = 0; i < countUsed_ && !found; i++)
    {
        if (counts_[i].cmd == cmd)
        {
            counts_[i].n++;
            found = true;
        }
    }
    if (!found && countUsed_ < kMaxTracked)
    {
        counts_[countUsed_].cmd = cmd;
        counts_[countUsed_].n = 1;
        countUsed_++;
    }
    serve(cmd, data + 8, (uint8_t)size);
    return true;
}

// The two writes, as the FCs take them. Betaflight reads a subtype and a
// length and stores that many characters (bf msp.c:4052 ff.); INAV insists on
// all 28 bytes and an index inside MAX_CUSTOM_ELEMENTS (inav fc_msp.c:3521).
// The figures are the FCs' own, written here rather than taken from
// MspPayloads' constants, so this is an oracle for the encoders and not a
// mirror of them. True when accepted; false is the FC's '!'.
bool MspWireFc::store(uint16_t cmd, const uint8_t *payload, uint8_t len)
{
    if (cmd == MSP2_SET_TEXT)
    {
        if (len < 2)
            return false;
        const uint8_t subtype = payload[0];
        const uint8_t n = payload[1];
        if (subtype < 7 || subtype > 10 || n > 16 || len < (uint8_t)(2 + n))
            return false;
        const uint8_t slot = (uint8_t)(subtype - 7);
        memset(bfMessage_[slot], 0, sizeof bfMessage_[slot]);
        memcpy(bfMessage_[slot], payload + 2, n);
        bfMessageWrites_[slot]++;
        return true;
    }
    if (cmd == MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS)
    {
        if (len != 28 || payload[0] >= 8)
            return false;
        memcpy(inavElement_[payload[0]], payload, 28);
        inavElementWrites_[payload[0]]++;
        return true;
    }
    return true;
}

void MspWireFc::serve(uint16_t cmd, const uint8_t *payload, uint8_t len)
{
    const Reply mode = replyFor(cmd);
    if (mode == Reply::Silent)
    {
        return;
    }
    if (mode == Reply::Error || !store(cmd, payload, len))
    {
        queue(cmd, nullptr, 0, true);
        return;
    }

    Builder b;
    switch (cmd)
    {
    case MSP2_SET_TEXT:
    case MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS:
        // A write is acknowledged with an empty reply to the same command.
        break;

    case MSP_API_VERSION:
        // MSP_PROTOCOL_VERSION leads (bf msp.c:633), which is what makes the
        // API major the second byte rather than the first.
        b.u8(0);
        b.u8(apiMajor_);
        b.u8(apiMinor_);
        break;

    case MSP_FC_VARIANT:
        for (uint8_t i = 0; i < variantLen_ && i < 4; i++)
            b.u8((uint8_t)variant_[i]);
        break;

    case MSP_FC_VERSION:
        b.u8(version_[0]);
        b.u8(version_[1]);
        b.u8(version_[2]);
        if (pascalString_)
        {
            const char *v = "4.6.0";
            b.u8(5);
            for (uint8_t i = 0; i < 5; i++)
                b.u8((uint8_t)v[i]);
        }
        break;

    case MSP2_INAV_CUSTOM_OSD_ELEMENTS:
        b.u8(8);
        b.u8(15);
        b.u8(3);
        break;

    case MSP_FAILSAFE_CONFIG:
        b.u8(failsafeTenths_);
        b.u8(60);
        b.u16(1000);
        b.u8(1);
        b.u16(100);
        b.u8(1);
        break;

    case MSP_BOXIDS:
        for (uint8_t i = 0; i < boxIdCount_; i++)
            b.u8(boxIds_[i]);
        break;

    case MSP_STATUS:
        b.u16(125);
        b.u16(0);
        b.u16(0x0021);
        b.u32(bfFlightModeFlags_);
        b.u8(0);
        b.u16(12);
        b.u16(0);
        b.u8(extraFlagBytes_);
        for (uint8_t i = 0; i < extraFlagBytes_; i++)
            b.u8(0xFF);
        b.u8(29);
        b.u32(rxFailsafe_ ? kWireBfRxFailsafe : 0);
        b.u8(0);
        b.u16(35);
        b.u8(6);
        break;

    case MSP2_INAV_STATUS:
        b.u16(500);
        b.u16(0);
        b.u16(0x0021);
        b.u16(18);
        b.u8(0);
        b.u32(inavArmingFlags_);
        for (uint8_t i = 0; i < 8; i++)
            b.u8(0);
        b.u8(0);
        break;

    case MSP_RC:
        for (uint8_t i = 0; i < rcCount_; i++)
            b.u16(rc_[i]);
        break;

    default:
        // An unlisted command is answered empty rather than silently: the
        // bridge may send only the commands it lists, so asking for one is a
        // defect, and a test should see it as one.
        break;
    }
    if ((cmd == MSP_STATUS || cmd == MSP2_INAV_STATUS) && b.n > statusCap_)
    {
        b.n = statusCap_;
    }
    queue(cmd, b.p, b.n, false);
}

void MspWireFc::queue(uint16_t cmd, const uint8_t *payload, uint8_t len, bool error)
{
    uint8_t frame[8 + 255 + 1];
    uint16_t n = 0;

    frame[n++] = '$';
    frame[n++] = 'X';
    frame[n++] = error ? '!' : '>';

    const uint8_t body = (uint8_t)n;
    frame[n++] = 0;
    frame[n++] = (uint8_t)(cmd & 0xFF);
    frame[n++] = (uint8_t)(cmd >> 8);
    frame[n++] = len;
    frame[n++] = 0;

    const uint8_t crc = mspCrc8DvbS2Update(0, frame + body, (uint16_t)(n - body));
    memcpy(frame + n, payload, len);
    n += len;
    frame[n++] = mspCrc8DvbS2Update(crc, payload, len);

    mspWire.push(frame, n);
}
