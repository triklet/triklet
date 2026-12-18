#include "FcExchange.h"

#include "msp_ids.h"

FcExchange::FcExchange(MspClient &msp, FcDialect &dialect, MspControlPoll *poll)
    : msp_(msp), dialect_(dialect), poll_(poll), turn_(dialect.probeDue() ? Turn::Probe : Turn::Poll),
      probeWait_(), rxMapWanted_(false), rxMapState_(RxMapState::Pending), rxMap_(), rxMapWait_()
{
}

void FcExchange::redetected()
{
    dialect_.redetected();
    if (poll_ != nullptr)
    {
        poll_->redetected();
    }
    turn_ = dialect_.probeDue() ? Turn::Probe : Turn::Poll;
    probeWait_ = RetryWait();
    rxMapState_ = RxMapState::Pending;
    rxMapWait_ = RetryWait();
}

bool FcExchange::rxMap(RxMap &out) const
{
    if (rxMapState_ != RxMapState::Read)
    {
        return false;
    }
    out = rxMap_;
    return true;
}

void FcExchange::update(uint32_t now)
{
    msp_.update(now);

    const MspClient::Reply r = msp_.take();
    if (r.outcome != MspClient::Outcome::None)
    {
        ended(r, now);
    }
    if (poll_ != nullptr && turn_ != Turn::ArmedReading)
    {
        poll_->expireArmedReading(now);
    }

    if (!msp_.outstanding())
    {
        issue(now);
    }
}

void FcExchange::issue(uint32_t now)
{
    if (dialect_.probeDue() && probeWait_.over(now) && (poll_ == nullptr || poll_->atBoundary()))
    {
        turn_ = Turn::Probe;
        dialect_.sendProbe(now);
        return;
    }
    if (rxMapDue(now))
    {
        turn_ = Turn::RxMap;
        (void)msp_.request(MSP_RX_MAP, now);
        return;
    }

    if (poll_ == nullptr)
    {
        turn_ = Turn::Poll;
        if (dialect_.osdQueued())
        {
            turn_ = Turn::OsdWrite;
            dialect_.sendOsdText(now);
        }
        return;
    }

    if (turn_ == Turn::Poll && !poll_->atBoundary())
    {
        poll_->issue(now);
        return;
    }

    if (poll_->armedReadingOwed())
    {
        turn_ = Turn::ArmedReading;
        poll_->sendArmedReading(now);
        return;
    }
    if (dialect_.osdQueued())
    {
        turn_ = Turn::OsdWrite;
        dialect_.sendOsdText(now);
        return;
    }

    turn_ = Turn::Poll;
    poll_->issue(now);
}

void FcExchange::ended(const MspClient::Reply &r, uint32_t now)
{
    switch (turn_)
    {
    case Turn::Poll:
        if (poll_ != nullptr)
        {
            poll_->ended(r, now);
        }
        return;

    case Turn::Probe:
        if (!dialect_.probeEnded(r.outcome))
        {
            probeWait_.start(now);
        }
        break;

    case Turn::RxMap:
        rxMapEnded(r, now);
        break;

    case Turn::ArmedReading:
        poll_->armedReadingEnded(r, now);
        break;

    case Turn::OsdWrite:
        dialect_.osdEnded(r.outcome);
        break;
    }
    turn_ = Turn::Poll;
}

void FcExchange::rxMapEnded(const MspClient::Reply &r, uint32_t now)
{
    switch (r.outcome)
    {
    case MspClient::Outcome::Answered:
        rxMapState_ = mspDecodeRxMap(r.payload, r.len, rxMap_) ? RxMapState::Read : RxMapState::None;
        return;
    case MspClient::Outcome::Rejected:
        rxMapState_ = RxMapState::None;
        return;
    case MspClient::Outcome::None:
    case MspClient::Outcome::TimedOut:
    case MspClient::Outcome::Unsendable:
        rxMapWait_.start(now);
        return;
    }
}
