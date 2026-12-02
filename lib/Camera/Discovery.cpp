#include "Discovery.h"

#include <string.h>

#include "CameraDrivers.h"
#include "CameraSlots.h"
#include "TextCopy.h"

void readAdvertPayload(const uint8_t *payload, uint16_t len, AdvertFacts &f, uint16_t *services,
                       uint8_t cap)
{
    // Assigned once, so every uuid the walk finds lands after those before it.
    f.services = services;
    f.serviceCount = 0;
    uint16_t i = 0;
    while (i < len)
    {
        const uint8_t n = payload[i]; // type byte and data
        if (n == 0 || (uint16_t)(i + 1 + n) > len)
        {
            return;
        }
        const uint8_t type = payload[i + 1];
        const uint8_t *data = &payload[i + 2];
        const uint8_t dlen = (uint8_t)(n - 1);
        switch (type)
        {
        case 0x02: // incomplete list of 16-bit service uuids
        case 0x03: // complete list
            for (uint8_t k = 0; k + 1 < dlen && f.serviceCount < cap; k = (uint8_t)(k + 2))
            {
                services[f.serviceCount++] = (uint16_t)(data[k] | (data[k + 1] << 8));
            }
            break;
        case 0x08: // shortened local name
        case 0x09: // complete local name
            if (f.name == nullptr)
            {
                f.name = (const char *)data;
                f.nameLen = dlen;
            }
            break;
        case 0xFF: // manufacturer specific data, company id first
            if (f.mfr == nullptr)
            {
                f.mfr = data;
                f.mfrLen = dlen;
            }
            break;
        default:
            break;
        }
        i = (uint16_t)(i + 1 + n);
    }
}

// The first driver whose rule matches. The local name is a display
// field, not a model identity, and no match is not guessed at.
bool classifyAdvert(const CameraDrivers &drivers, const AdvertFacts &f, DiscoveryCandidate &out)
{
    const AdvertIdentity id = drivers.advertIdentity(f);
    if (!id.recognised())
    {
        return false;
    }
    const CameraReadiness readiness = drivers.advertReadiness(f); // the one awake rule
    out.bond = f.bond;
    out.identity = id;
    out.rssi = f.rssi;
    out.awakeKnown = readiness != CameraReadiness::Unknown;
    out.awake = readiness == CameraReadiness::Awake;
    copyBounded(out.name, f.name, utf8Fit(f.name, f.nameLen, kCameraNameChars));
    return true;
}

Discovery::Discovery()
    : state_(DiscoveryState::Idle), startMs_(0), paired_(), list_(), count_(0), truncated_(false)
{
}

void Discovery::reset()
{
    state_ = DiscoveryState::Idle;
    count_ = 0;
    truncated_ = false;
    paired_.watch(nullptr, 0);
}

bool Discovery::start(const CameraRecord *records, uint8_t count, uint32_t now)
{
    reset();
    uint8_t used = 0;
    for (uint8_t i = 0; i < count; i++)
    {
        used = (uint8_t)(used + (records[i].used() ? 1 : 0));
    }
    if (used >= kCameraSlots)
    {
        return false; // SET_FULL: refused before a scan starts
    }
    paired_.watch(records, count); // the detected set's own skip rule
    state_ = DiscoveryState::Scanning;
    startMs_ = now;
    return true;
}

void Discovery::offer(const CameraDrivers &drivers, const AdvertFacts &f)
{
    DiscoveryCandidate c;
    if (state_ == DiscoveryState::Scanning && classifyAdvert(drivers, f, c))
    {
        offer(c);
    }
}

void Discovery::offer(const DiscoveryCandidate &c)
{
    // note() is the filter's membership test; the time it stamps is never read.
    if (state_ != DiscoveryState::Scanning || paired_.note(c.bond, 0))
    {
        return;
    }
    for (uint8_t i = 0; i < count_; i++)
    {
        DiscoveryCandidate &row = list_[i];
        if (row.bond == c.bond)
        {
            // An active scan's advertisement and scan response arrive apart,
            // so each keeps what the other already told.
            row.rssi = c.rssi;
            if (c.identity.model != CameraModel::Unknown)
            {
                row.identity = c.identity; // one bond, one maker: only the model can be news
            }
            if (c.awakeKnown)
            {
                row.awakeKnown = true;
                row.awake = c.awake;
            }
            if (c.name[0] != '\0')
            {
                memcpy(row.name, c.name, sizeof row.name);
            }
            return;
        }
    }
    if (count_ >= kCandidates)
    {
        truncated_ = true;
        return;
    }
    list_[count_++] = c;
}

void Discovery::update(uint32_t now)
{
    if (state_ == DiscoveryState::Scanning && (uint32_t)(now - startMs_) >= kDwellMs)
    {
        state_ = DiscoveryState::Complete;
    }
}

bool Discovery::select(const BleBond &bond, DiscoveryCandidate &out)
{
    if (state_ == DiscoveryState::Idle)
    {
        return false;
    }
    for (uint8_t i = 0; i < count_; i++)
    {
        if (list_[i].bond == bond)
        {
            out = list_[i];
            reset();
            return true;
        }
    }
    return false;
}

void Discovery::close()
{
    reset();
}

uint32_t Discovery::elapsedMs(uint32_t now) const
{
    if (state_ == DiscoveryState::Idle)
    {
        return 0;
    }
    const uint32_t e = now - startMs_;
    return e < kDwellMs ? e : kDwellMs;
}
