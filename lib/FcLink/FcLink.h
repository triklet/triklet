#pragma once

#include <stdint.h>

#include "ArmedReading.h"
#include "BetaflightControlPoll.h"
#include "FcDialect.h"
#include "FcExchange.h"
#include "FcSources.h"
#include "Identification.h"
#include "InavControlPoll.h"
#include "MspClient.h"
#include "OsdWriteOutcome.h"

class FcLink
{
public:
    static const uint8_t kContinuityTimeouts = 2;

    static const uint32_t kUnsupportedRecheckMs = 5000;

    static const uint8_t kRcCurrentPolls = 10;

    FcLink(MspClient &msp, uint32_t pollPeriodMs, const FcVersionFloors &floors,
           BetaflightControlPoll &bfPoll, InavControlPoll &inavPoll);

    FcLink(MspClient &msp, uint32_t samplePeriodMs, const FcVersionFloors &floors,
           ControlInput &input, ArmedAuthority &armed);

    void update(uint32_t now);

    void fcAbsent();

    bool takeSample(ControlSample &out);

    void requestArmedReading(uint32_t deadline);
    bool takeArmedReading(ArmedReading &out);

    bool submitOsdText(uint8_t slot, const char *text);
    bool takeOsdWriteOutcome(OsdWriteOutcome &out);

    void setRxMapWanted(bool wanted);

    bool rxMap(RxMap &out) const
    {
        const Backend *b = active();
        return b != nullptr && b->exchange.rxMap(out);
    }

    FcState state() const { return ident_.state(); }
    FcVariant variant() const { return ident_.variant(); }
    FcVersion version() const { return ident_.version(); }

    bool everIdentified() const { return everIdentified_; }

    uint8_t apiMajor() const { return ident_.apiMajor(); }
    uint8_t apiMinor() const { return ident_.apiMinor(); }

    bool osdCapable() const
    {
        const Backend *b = active();
        return b != nullptr && b->exchange.dialect().osdCapable();
    }

    bool osdBackendEnabled() const
    {
        return ident_.identificationPermitsControl() && osdCapable();
    }

    bool cameraControlPermitted() const
    {
        return ident_.identificationPermitsControl() && qualified();
    }

    bool qualified() const
    {
        const Backend *b = active();
        return b != nullptr && b->input.qualified();
    }

    bool rcCurrent(uint32_t now) const
    {
        return everValid_ && (now - lastValidMs_) < rcCurrentMs_;
    }

    FcLinkFacts facts(uint32_t now) const
    {
        FcLinkFacts f;
        f.state = state();
        f.variant = variant();
        f.version = version();
        f.apiMajor = apiMajor();
        f.apiMinor = apiMinor();
        f.osdCapable = osdCapable();
        f.rcCurrent = rcCurrent(now);
        f.floors = ident_.floors();
        return f;
    }

    uint32_t continuityLosses() const { return continuityLosses_; }

private:
    struct Backend
    {
        FcExchange exchange;
        ControlInput &input;
        ArmedAuthority &armed;
    };

    FcLink(MspClient &msp, uint32_t periodMs, const FcVersionFloors &floors, MspControlPoll *bfPoll,
           ControlInput &bfInput, ArmedAuthority &bfArmed, MspControlPoll *inavPoll, ControlInput &inavInput,
           ArmedAuthority &inavArmed);

    void onIdentifying(uint32_t now, const MspClient::Reply &r);
    void dropAssociation();

    Backend *active();
    const Backend *active() const { return const_cast<FcLink *>(this)->active(); }

    MspClient &msp_;
    Identification ident_;
    uint32_t recheckAt_;
    uint32_t continuityLosses_;
    bool everIdentified_;

    bool unidentifiedReadingPending_;

    const uint32_t rcCurrentMs_;
    uint32_t updateMs_;
    bool everValid_;
    uint32_t lastValidMs_;
    bool away_;
    const Backend *from_;
    uint32_t inputEpoch_;
    uint32_t epoch_;

    const bool continuityByMsp_;

    BetaflightDialect bfDialect_;
    InavDialect inavDialect_;
    Backend bf_;
    Backend inav_;
};
