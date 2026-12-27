#include "FcLink.h"

#include "MspPayloads.h"
#include "msp_ids.h"

namespace
{

uint16_t commandFor(Identification::Answer a)
{
    switch (a)
    {
    case Identification::Answer::ApiVersion:
        return MSP_API_VERSION;
    case Identification::Answer::Variant:
        return MSP_FC_VARIANT;
    case Identification::Answer::Version:
        return MSP_FC_VERSION;
    }
    return MSP_API_VERSION;
}

bool identifying(FcState s)
{
    return s == FcState::Identifying || s == FcState::NotIdentified;
}

bool feed(Identification &id, const MspClient::Reply &r)
{
    if (r.outcome != MspClient::Outcome::Answered)
    {
        return false;
    }
    switch (r.cmd)
    {
    case MSP_API_VERSION: {
        uint8_t major = 0, minor = 0;
        if (!mspDecodeApiVersion(r.payload, r.len, major, minor))
            return false;
        id.onApiVersion(major, minor);
        return true;
    }
    case MSP_FC_VARIANT: {
        char fourcc[4];
        if (!mspDecodeFcVariant(r.payload, r.len, fourcc))
            return false;
        id.onVariant(fourcc);
        return true;
    }
    case MSP_FC_VERSION: {
        uint8_t major = 0, minor = 0, patch = 0;
        if (!mspDecodeFcVersion(r.payload, r.len, major, minor, patch))
            return false;
        id.onVersion(major, minor, patch);
        return true;
    }
    default:
        return false;
    }
}

} // namespace

FcLink::FcLink(MspClient &msp, uint32_t pollPeriodMs, const FcVersionFloors &floors,
               BetaflightControlPoll &bfPoll, InavControlPoll &inavPoll)
    : FcLink(msp, pollPeriodMs, floors, &bfPoll, bfPoll, bfPoll, &inavPoll, inavPoll, inavPoll)
{
}

FcLink::FcLink(MspClient &msp, uint32_t samplePeriodMs, const FcVersionFloors &floors,
               ControlInput &input, ArmedAuthority &armed)
    : FcLink(msp, samplePeriodMs, floors, nullptr, input, armed, nullptr, input, armed)
{
}

FcLink::FcLink(MspClient &msp, uint32_t periodMs, const FcVersionFloors &floors, MspControlPoll *bfPoll,
               ControlInput &bfInput, ArmedAuthority &bfArmed, MspControlPoll *inavPoll, ControlInput &inavInput,
               ArmedAuthority &inavArmed)
    : msp_(msp), ident_(floors), recheckAt_(0), continuityLosses_(0), everIdentified_(false),
      unidentifiedReadingPending_(false),
      rcCurrentMs_(kRcCurrentPolls * periodMs), updateMs_(0), everValid_(false), lastValidMs_(0),
      away_(false), from_(nullptr), inputEpoch_(0), epoch_(0),
      continuityByMsp_(bfPoll != nullptr), bfDialect_(msp), inavDialect_(msp),
      bf_{FcExchange(msp, bfDialect_, bfPoll), bfInput, bfArmed},
      inav_{FcExchange(msp, inavDialect_, inavPoll), inavInput, inavArmed}
{
}

FcLink::Backend *FcLink::active()
{
    if (!ident_.identificationPermitsControl())
    {
        return nullptr;
    }
    switch (ident_.variant())
    {
    case FcVariant::Betaflight:
        return &bf_;
    case FcVariant::Inav:
        return &inav_;
    case FcVariant::Unknown:
    case FcVariant::Other:
        return nullptr;
    }
    return nullptr;
}

void FcLink::dropAssociation()
{
    continuityLosses_++;
    ident_.redetected();
    bf_.exchange.redetected();
    inav_.exchange.redetected();
}

void FcLink::fcAbsent()
{
    if (ident_.state() == FcState::Supported)
    {
        dropAssociation();
    }
}

void FcLink::update(uint32_t now)
{
    updateMs_ = now;

    const uint8_t timeouts = msp_.consecutiveTimeouts();

    msp_.update(now);
    const MspClient::Reply r = msp_.take();

    switch (ident_.state())
    {
    case FcState::Supported:
        if (!continuityByMsp_ || timeouts < kContinuityTimeouts)
        {
            active()->exchange.update(now, r);
            return;
        }
        dropAssociation();
        break;

    case FcState::UnsupportedVariant:
    case FcState::UnsupportedVersion:
        if ((int32_t)(now - recheckAt_) >= 0)
        {
            ident_.redetected();
        }
        return;

    case FcState::Identifying:
    case FcState::NotIdentified:
        break;
    }

    onIdentifying(now, r);

    if (!identifying(ident_.state()))
    {
        everIdentified_ = true;
        return;
    }

    if (!msp_.mayRequest(now))
    {
        return;
    }

    msp_.request(commandFor(ident_.beginRequest(now)), now);
}

void FcLink::onIdentifying(uint32_t now, const MspClient::Reply &r)
{
    if (r.outcome != MspClient::Outcome::None && !feed(ident_, r))
    {
        ident_.requestFailed();
    }

    ident_.tick(now);

    if (ident_.complete() && !ident_.identificationPermitsControl())
    {
        recheckAt_ = now + kUnsupportedRecheckMs;
    }
}

bool FcLink::takeSample(ControlSample &out)
{
    Backend *b = active();
    if (b == nullptr)
    {
        away_ = true;
        return false;
    }
    if (!b->input.takeSample(out))
    {
        return false;
    }
    if (away_ || b != from_ || out.epoch != inputEpoch_)
    {
        epoch_++;
    }
    away_ = false;
    from_ = b;
    inputEpoch_ = out.epoch;
    out.epoch = epoch_;
    if (out.valid)
    {
        everValid_ = true;
        lastValidMs_ = updateMs_;
    }
    return true;
}

void FcLink::requestArmedReading(uint32_t deadline)
{
    unidentifiedReadingPending_ = false;
    bf_.armed.retireArmedReading();
    inav_.armed.retireArmedReading();

    Backend *b = active();
    if (b == nullptr)
    {
        unidentifiedReadingPending_ = true;
        return;
    }
    b->armed.requestArmedReading(deadline);
}

bool FcLink::takeArmedReading(ArmedReading &out)
{
    if (unidentifiedReadingPending_)
    {
        unidentifiedReadingPending_ = false;
        out = ArmedReading::Unknown;
        return true;
    }
    return bf_.armed.takeArmedReading(out) || inav_.armed.takeArmedReading(out);
}

bool FcLink::submitOsdText(uint8_t slot, const char *text)
{
    Backend *b = active();
    return b != nullptr && b->exchange.dialect().osdCapable() && b->exchange.dialect().submitOsdText(slot, text);
}

bool FcLink::takeOsdWriteOutcome(OsdWriteOutcome &out)
{
    return bfDialect_.takeOsdWriteOutcome(out) || inavDialect_.takeOsdWriteOutcome(out);
}

void FcLink::setRxMapWanted(bool wanted)
{
    bf_.exchange.setRxMapWanted(wanted);
    inav_.exchange.setRxMapWanted(wanted);
}
