#include "ElrsRestore.h"

#include "MspCodec.h"

namespace
{

// Within a quarter of the rate either way (ElrsRestore::noteWireBaud).
bool withinAQuarter(uint32_t pulseBaud, uint32_t rate)
{
    return pulseBaud * 4 >= rate * 3 && pulseBaud * 4 <= rate * 5;
}

} // namespace

void ElrsRestore::reset()
{
    state_ = S::Sync;
    size_ = 0;
    offset_ = 0;
    now_ = 0;
    inSetup_ = false;
    fcFrames_ = 0;
    lastFcFrameMs_ = 0;
    haveFcFrame_ = false;
    rateHeldUntilMs_ = 0;
    heldRate_ = mspBaud_;
    triggered_ = false;
    accepted_ = 0;
    rejected_ = 0;
    noise_ = 0;
    lastReject_ = Reject::None;
}

void ElrsRestore::pass(uint32_t now, bool inSetup, uint32_t fcFrames, uint32_t wireBaud)
{
    now_ = now;
    inSetup_ = inSetup;
    if (fcFrames != fcFrames_)
    {
        fcFrames_ = fcFrames;
        lastFcFrameMs_ = now;
        haveFcFrame_ = true;
    }
    noteWireBaud(wireBaud);
}

uint32_t ElrsRestore::listenRate() const
{
    // A working link never leaves the MSP rate; a silent one follows the
    // wire's measured rate. Before any reading the held rate is the MSP rate.
    if (silent() && (int32_t)(rateHeldUntilMs_ - now_) > 0)
    {
        return heldRate_;
    }
    return mspBaud_;
}

void ElrsRestore::noteWireBaud(uint32_t pulseBaud)
{
    if (withinAQuarter(pulseBaud, kElrsRxBaud))
    {
        holdRate(kElrsRxBaud);
    }
    else if (withinAQuarter(pulseBaud, mspBaud_))
    {
        holdRate(mspBaud_);
    }
}

void ElrsRestore::holdRate(uint32_t rate)
{
    heldRate_ = rate;
    rateHeldUntilMs_ = now_ + kRateHoldMs;
}

bool ElrsRestore::takeTrigger()
{
    const bool taken = triggered_;
    triggered_ = false;
    return taken;
}

void ElrsRestore::reject(Reject why)
{
    rejected_++;
    lastReject_ = why;
    state_ = S::Sync;
    offset_ = 0;
}

void ElrsRestore::feed(uint8_t b)
{
    switch (state_)
    {
    case S::Sync:
        if (b != kSync)
        {
            noise_++;
            return;
        }
        state_ = S::Size;
        return;

    case S::Size:
        // Upstream's bound: type, two payload bytes and the CRC at least.
        if (b < 4 || b > kMaxFrameSize)
        {
            reject(Reject::Length);
            return;
        }
        size_ = b;
        offset_ = 0;
        state_ = S::Body;
        return;

    case S::Body:
        body_[offset_++] = b;
        if (offset_ < size_)
        {
            return;
        }
        dispatch();
        return;
    }
}

void ElrsRestore::dispatch()
{
    // The CRC covers type and payload, not sync or size ([ELRS] bootloader.py's
    // calc_crc8(payload[2:])).
    const uint8_t crc = mspCrc8DvbS2Update(0, body_, (uint16_t)(size_ - 1));
    if (crc != body_[size_ - 1])
    {
        reject(Reject::Crc);
        return;
    }
    if (body_[0] != kTypeCommand)
    {
        reject(Reject::Type);
        return;
    }
    // 'b','l'; the key is deliberately not checked (see the header). Upstream's
    // 'b','d' and 'm','m' are rejected, not ignored, so a host aimed at the
    // wrong device leaves a countable trace.
    if (body_[1] != 'b' || body_[2] != 'l')
    {
        reject(Reject::Command);
        return;
    }
    // SETUP first: it is left only by a restart, so the host should learn the
    // trigger is refused until a power cycle, not that the link was busy.
    if (inSetup_)
    {
        reject(Reject::InSetup);
        return;
    }
    // A trigger on a link serving MSP does nothing.
    if (!silent())
    {
        reject(Reject::NotSilent);
        return;
    }

    accepted_++;
    lastReject_ = Reject::None;
    state_ = S::Sync;
    offset_ = 0;
    triggered_ = true;
}
