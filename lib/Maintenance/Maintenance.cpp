#include "Maintenance.h"

void MaintenanceProtocol::reset()
{
    state_ = S::Magic;
    magicIdx_ = 0;
    len_ = 0;
    verb_ = 0;
    offset_ = 0;
    crc_ = 0;
    accepted_ = 0;
    rejected_ = 0;
    noise_ = 0;
    unsent_ = 0;
    lastReject_ = Reject::None;
}

int MaintenanceProtocol::expectedLength(uint8_t verb)
{
    switch ((MaintVerb)verb)
    {
#if defined(CB_MAINT_BENCH)
    case MaintVerb::CameraCommand:
        return 1;
    case MaintVerb::Reboot:
    case MaintVerb::BootOther:
    case MaintVerb::NvsSeed:
    case MaintVerb::NvsCorrupt:
    case MaintVerb::NvsUnreachable:
    case MaintVerb::NvsVerify:
    case MaintVerb::BleTxPower:
    case MaintVerb::ApBandwidth:
    case MaintVerb::CpuClock:
    case MaintVerb::LoopStats:
    case MaintVerb::BondStore:
    case MaintVerb::CameraState:
#endif
    case MaintVerb::Ping:
    case MaintVerb::GetInfo:
    case MaintVerb::BootSetup:
        return 0;
    }
    return -1;
}

void MaintenanceProtocol::reject(Reject why)
{
    rejected_++;
    lastReject_ = why;
    state_ = S::Magic;
    magicIdx_ = 0;
}

void MaintenanceProtocol::feed(uint8_t b)
{
    switch (state_)
    {
    case S::Magic:
        if (b == kMaintMagic[magicIdx_])
        {
            if (++magicIdx_ == 4)
            {
                crc_ = mspCrc8DvbS2Update(0, kMaintMagic, 4);
                state_ = S::Version;
            }
            return;
        }
        // The bytes taken for magic were noise after all; this one may be a
        // fresh start, which is the only overlap the lead byte allows.
        noise_ += magicIdx_ + (b == kMaintMagic[0] ? 0 : 1);
        magicIdx_ = (b == kMaintMagic[0]) ? 1 : 0;
        return;

    case S::Version:
        crc_ = mspCrc8DvbS2(crc_, b);
        if (b != kMaintVersion)
        {
            reject(Reject::Version);
            return;
        }
        state_ = S::Length;
        return;

    case S::Length:
        crc_ = mspCrc8DvbS2(crc_, b);
        if (b > kMaintMaxPayload)
        {
            reject(Reject::Length);
            return;
        }
        len_ = b;
        state_ = S::Verb;
        return;

    case S::Verb: {
        crc_ = mspCrc8DvbS2(crc_, b);
        const int expected = expectedLength(b);
        if (expected < 0)
        {
            reject(Reject::Verb);
            return;
        }
        if (len_ != (uint8_t)expected)
        {
            reject(Reject::Length);
            return;
        }
        verb_ = b;
        offset_ = 0;
        state_ = len_ ? S::Payload : S::Crc;
        return;
    }

    case S::Payload:
        crc_ = mspCrc8DvbS2(crc_, b);
        buf_[offset_] = b;
        if (++offset_ == len_)
            state_ = S::Crc;
        return;

    case S::Crc:
        if (b != crc_)
        {
            reject(Reject::Crc);
            return;
        }
        accepted_++;
        state_ = S::Magic;
        magicIdx_ = 0;
        dispatch();
        return;
    }

    state_ = S::Magic;
    magicIdx_ = 0;
}

void MaintenanceProtocol::reply(uint8_t verb, const uint8_t *payload, uint8_t len)
{
    uint8_t frame[kMaintFrameMax];
    const uint8_t n = maintEncode((uint8_t)(verb | kMaintReplyBit), payload, len, frame, sizeof(frame));
    if (n == 0 || !write_(frame, n))
    {
        unsent_++;
    }
}

// The reply is written before the action, so the host hears the outcome of a
// boot request from the image that took it rather than from whatever boots.
void MaintenanceProtocol::dispatch()
{
    uint8_t payload[kMaintMaxPayload];
    uint8_t n = 0;
    bool restart = false;

    switch ((MaintVerb)verb_)
    {
    case MaintVerb::Ping:
        break;

    case MaintVerb::GetInfo: {
        payload[n++] = kMaintVersion;
        payload[n++] = kMaintInfoFlags;
        const MaintHealth h = maintHealth();
        payload[n++] = h.resetReason;
        payload[n++] = (uint8_t)(h.freeKb & 0xFF);
        payload[n++] = (uint8_t)(h.freeKb >> 8);
        payload[n++] = (uint8_t)(h.minFreeKb & 0xFF);
        payload[n++] = (uint8_t)(h.minFreeKb >> 8);
        n = (uint8_t)(n + maintInfo(payload + n, (uint8_t)(kMaintMaxPayload - n)));
        break;
    }

    case MaintVerb::BootSetup:
        // A request like every other authority's, not a restart.
        payload[n++] = maintRequestSetup();
        break;

#if defined(CB_MAINT_BENCH)
    case MaintVerb::Reboot:
        restart = true;
        break;

    case MaintVerb::BootOther:
        payload[n++] = maintPrepareBootOther();
        restart = payload[0] == kMaintOk;
        break;

    // Neither of these restarts. The seed is followed by the operator's own
    // power cycle, which is the state under test, and a restart from here
    // would replace it with one this image chose.
    case MaintVerb::NvsSeed:
        payload[n++] = maintSeedNvs();
        break;

    case MaintVerb::NvsCorrupt:
        payload[n++] = maintCorruptNvs();
        break;

    case MaintVerb::NvsUnreachable:
        payload[n++] = maintUnreachableNvs();
        break;

    case MaintVerb::NvsVerify:
        n = (uint8_t)(n + maintVerifyNvs(payload + n, kMaintMaxPayload));
        break;

    // Read-backs. Nothing is changed and nothing restarts.
    case MaintVerb::BleTxPower:
        n = (uint8_t)(n + maintBleTxPower(payload + n, kMaintMaxPayload));
        break;

    case MaintVerb::ApBandwidth:
        n = (uint8_t)(n + maintApBandwidth(payload + n, kMaintMaxPayload));
        break;

    case MaintVerb::CpuClock:
        n = (uint8_t)(n + maintCpuClock(payload + n, kMaintMaxPayload));
        break;
    case MaintVerb::LoopStats:
        n = (uint8_t)(n + maintLoopStats(payload + n, kMaintMaxPayload));
        break;
    case MaintVerb::BondStore:
        n = (uint8_t)(n + maintBondStore(payload + n, kMaintMaxPayload));
        break;

    // A bench camera probe: the command is sent on this pass and its outcome
    // read back by CAMERA_STATE, as the camera confirms it.
    case MaintVerb::CameraCommand:
        payload[n++] = maintCameraCommand(buf_[0]);
        break;
    case MaintVerb::CameraState:
        n = (uint8_t)(n + maintCameraState(payload + n, kMaintMaxPayload));
        break;
#endif
    }

    reply(verb_, payload, n);
    if (restart)
    {
        maintRestart();
    }
}
