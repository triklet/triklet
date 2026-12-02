#include "FcExchange.h"

FcExchange::FcExchange(MspClient &msp, FcDialect &dialect, MspControlPoll *poll)
    : msp_(msp), dialect_(dialect), poll_(poll), turn_(dialect.probePending() ? Turn::Probe : Turn::Poll)
{
}

void FcExchange::redetected()
{
    dialect_.redetected();
    if (poll_ != nullptr)
    {
        poll_->redetected();
    }
    turn_ = dialect_.probePending() ? Turn::Probe : Turn::Poll;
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
    // Ahead of the first poll and outside its pacing.
    if (dialect_.probePending())
    {
        turn_ = Turn::Probe;
        dialect_.sendProbe(now);
        return;
    }

    // No poll, so no boundary: a write goes when the client is free.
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

    // A boundary. A reading or a write held here through the retry backoff
    // keeps it; a reading retired meanwhile gives it back.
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
        dialect_.probeEnded(r.outcome);
        break;

    case Turn::ArmedReading:
        poll_->armedReadingEnded(r, now);
        break;

    case Turn::OsdWrite:
        // '!' is what a short INAV element gets; it settles the slot.
        dialect_.osdEnded(r.outcome);
        break;
    }
    turn_ = Turn::Poll;
}
