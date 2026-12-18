#pragma once

#include <stdint.h>
#include <string.h>

#include "CameraDriver.h"
#include "CameraSlots.h"

struct BleBond
{
    uint8_t addr[6];
    uint8_t type;

    BleBond()
        : addr(), type(0) {}

    static bool unpack(const uint8_t *bytes, uint8_t len, BleBond &out)
    {
        if (bytes == nullptr || len != kCameraBondBytes)
        {
            return false;
        }
        memcpy(out.addr, bytes, 6);
        out.type = bytes[6];
        return true;
    }

    static bool unpack(const CameraRecord &record, BleBond &out)
    {
        return unpack(record.bond, record.bondLen, out);
    }

    uint8_t pack(uint8_t *out) const
    {
        memcpy(out, addr, 6);
        out[6] = type;
        return kCameraBondBytes;
    }

    bool operator==(const BleBond &o) const
    {
        return type == o.type && memcmp(addr, o.addr, 6) == 0;
    }
};

class BondList;

class SeenTable
{
public:
    static const uint8_t kEntries = kCameraSlots;
    static const uint32_t kNever = 0xFFFFFFFFu;

    SeenTable()
        : e_(), count_(0) {}

    void watch(const CameraRecord *records, uint8_t count)
    {
        Entry next[kEntries];
        uint8_t n = 0;
        for (uint8_t i = 0; i < count && n < kEntries; i++)
        {
            BleBond b;
            if (!records[i].used() || !BleBond::unpack(records[i], b))
            {
                continue;
            }
            next[n].bond = b;
            for (uint8_t j = 0; j < count_; j++)
            {
                if (e_[j].bond == b)
                {
                    next[n].lastMs = e_[j].lastMs;
                    next[n].heard = e_[j].heard;
                    next[n].readiness = e_[j].readiness;
                    next[n].known = e_[j].known;
                    next[n].knownMs = e_[j].knownMs;
                    break;
                }
            }
            n++;
        }
        for (uint8_t i = 0; i < n; i++)
            e_[i] = next[i];
        count_ = n;
    }

    bool note(const BleBond &b, uint32_t ms, CameraReadiness readiness = CameraReadiness::Unknown)
    {
        for (uint8_t i = 0; i < count_; i++)
        {
            if (e_[i].bond == b)
            {
                e_[i].lastMs = ms;
                e_[i].heard = true;
                e_[i].readiness = readiness;
                if (readiness != CameraReadiness::Unknown)
                {
                    e_[i].known = readiness;
                    e_[i].knownMs = ms;
                }
                return true;
            }
        }
        return false;
    }

    uint32_t msSince(const BleBond &b, uint32_t now) const
    {
        for (uint8_t i = 0; i < count_; i++)
        {
            if (e_[i].bond == b && e_[i].heard)
            {
                return age(now, e_[i].lastMs);
            }
        }
        return kNever;
    }

    CameraReadiness readiness(const BleBond &b) const
    {
        for (uint8_t i = 0; i < count_; i++)
        {
            if (e_[i].bond == b && e_[i].heard)
            {
                return e_[i].readiness;
            }
        }
        return CameraReadiness::Unknown;
    }

    struct Reading
    {
        uint32_t msSinceHeard = kNever;
        CameraReadiness known = CameraReadiness::Unknown;
        uint32_t msSinceKnown = kNever;
    };
    Reading reading(const BleBond &b, uint32_t now) const
    {
        Reading r;
        for (uint8_t i = 0; i < count_; i++)
        {
            if (e_[i].bond == b)
            {
                if (e_[i].heard)
                {
                    r.msSinceHeard = age(now, e_[i].lastMs);
                }
                if (e_[i].known != CameraReadiness::Unknown)
                {
                    r.known = e_[i].known;
                    r.msSinceKnown = age(now, e_[i].knownMs);
                }
                break;
            }
        }
        return r;
    }

    void bonds(BondList &out) const;

private:
    static uint32_t age(uint32_t now, uint32_t ms)
    {
        const int32_t a = (int32_t)(now - ms);
        return a < 0 ? 0 : (uint32_t)a;
    }

    struct Entry
    {
        BleBond bond;
        uint32_t lastMs;
        bool heard;
        CameraReadiness readiness;
        CameraReadiness known;
        uint32_t knownMs;
        Entry()
            : bond(), lastMs(0), heard(false), readiness(CameraReadiness::Unknown),
              known(CameraReadiness::Unknown), knownMs(0) {}
    };
    Entry e_[kEntries];
    uint8_t count_;
};

class BondList
{
public:
    static const uint8_t kEntries = kCameraSlots;

    BondList()
        : b_(), count_(0) {}

    void clear() { count_ = 0; }
    bool push(const BleBond &b)
    {
        if (count_ >= kEntries)
        {
            return false;
        }
        b_[count_++] = b;
        return true;
    }

    uint8_t count() const { return count_; }

    bool at(uint8_t index, BleBond &out) const
    {
        if (index >= count_)
        {
            return false;
        }
        out = b_[index];
        return true;
    }

    bool holds(const BleBond &b) const
    {
        for (uint8_t i = 0; i < count_; i++)
        {
            if (b_[i] == b)
            {
                return true;
            }
        }
        return false;
    }

    bool operator==(const BondList &o) const
    {
        if (count_ != o.count_)
        {
            return false;
        }
        for (uint8_t i = 0; i < count_; i++)
        {
            if (!(b_[i] == o.b_[i]))
            {
                return false;
            }
        }
        return true;
    }

private:
    BleBond b_[kEntries];
    uint8_t count_;
};

inline void SeenTable::bonds(BondList &out) const
{
    out.clear();
    for (uint8_t i = 0; i < count_; i++)
    {
        out.push(e_[i].bond);
    }
}
