#include "FcDialect.h"

#include "MspPayloads.h"
#include "msp_ids.h"

FcDialect::FcDialect(MspClient &msp, uint16_t probe, uint16_t write, OsdOutbound::Encoder encode)
    : msp_(msp), probe_(probe), write_(write), encode_(encode), probeState_(initialProbeState()), osd_()
{
}

void FcDialect::redetected()
{
    probeState_ = initialProbeState();
    osd_.redetected();
}

bool FcDialect::probeEnded(MspClient::Outcome o)
{
    if (o == MspClient::Outcome::Answered)
    {
        probeState_ = ProbeState::Capable;
    }
    else if (o == MspClient::Outcome::Rejected)
    {
        probeState_ = ProbeState::Incapable;
    }
    return probeState_ != ProbeState::Pending;
}

void FcDialect::sendOsdText(uint32_t now)
{
    if (msp_.request(write_, osd_.payload, osd_.len, now))
    {
        osd_.sent();
    }
}

BetaflightDialect::BetaflightDialect(MspClient &msp)
    : FcDialect(msp, kNoProbe, MSP2_SET_TEXT, mspEncodeBfCustomMessage)
{
}

InavDialect::InavDialect(MspClient &msp)
    : FcDialect(msp, MSP2_INAV_CUSTOM_OSD_ELEMENTS, MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS, mspEncodeInavCustomElement)
{
}
