#pragma once

#include <stdint.h>

#include "FcDialect.h"
#include "MspClient.h"
#include "MspControlPoll.h"
#include "MspPayloads.h"

class FcExchange
{
public:
    FcExchange(MspClient &msp, FcDialect &dialect, MspControlPoll *poll);

    static const uint32_t kRetryMs = 5000;

    void redetected();
    void update(uint32_t now, const MspClient::Reply &r);

    void setRxMapWanted(bool wanted) { rxMapWanted_ = wanted; }

    bool rxMap(RxMap &out) const;

    FcDialect &dialect() { return dialect_; }
    const FcDialect &dialect() const { return dialect_; }

private:
    enum class Turn : uint8_t
    {
        Poll,
        Probe,
        RxMap,
        ArmedReading,
        OsdWrite,
    };

    enum class RxMapState : uint8_t
    {
        Pending,
        Read,
        None,
    };

    struct RetryWait
    {
        bool waiting = false;
        uint32_t at = 0;

        void start(uint32_t now)
        {
            waiting = true;
            at = now + kRetryMs;
        }
        bool over(uint32_t now) const { return !waiting || (int32_t)(now - at) >= 0; }
    };

    bool rxMapDue(uint32_t now) const
    {
        return poll_ == nullptr && rxMapWanted_ && rxMapState_ == RxMapState::Pending && rxMapWait_.over(now);
    }
    void issue(uint32_t now);
    void ended(const MspClient::Reply &r, uint32_t now);
    void rxMapEnded(const MspClient::Reply &r, uint32_t now);

    MspClient &msp_;
    FcDialect &dialect_;
    MspControlPoll *const poll_;

    Turn turn_;
    RetryWait probeWait_;

    bool rxMapWanted_;
    RxMapState rxMapState_;
    RxMap rxMap_;
    RetryWait rxMapWait_;
};
