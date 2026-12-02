#include "FcDialect.h"

#include "MspPayloads.h"
#include "msp_ids.h"

FcDialect::FcDialect(MspClient &msp, uint16_t probe, uint16_t write, OsdOutbound::Encoder encode)
    : msp_(msp), probe_(probe), write_(write), encode_(encode), probed_(probe == kNoProbe), osdCapable_(probed_), osd_()
{
}

void FcDialect::redetected()
{
    probed_ = (probe_ == kNoProbe);
    osdCapable_ = probed_;
    osd_.redetected();
}

void FcDialect::probeEnded(MspClient::Outcome o)
{
    osdCapable_ = (o == MspClient::Outcome::Answered);
    probed_ = true;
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
