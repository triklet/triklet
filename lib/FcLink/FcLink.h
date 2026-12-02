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

// Identify -> variant -> version floor -> capability probe -> qualification;
// camera control waits for all of it. Each pass is a function of
// ident_.state().

class FcLink
{
public:
    // Consecutive deadlines: 2 detects a reboot ~1.6 s into silence, inside the
    // 2.0 s identification window; Betaflight is back within 2.6 s, which 3
    // misses.
    static const uint8_t kContinuityTimeouts = 2;

    // Independent of the MSP retry, so retuning MSP timing does not move it.
    static const uint32_t kUnsupportedRecheckMs = 5000;

    // Poll periods a valid sample stays current, for NO RC DATA. Not a
    // control-path gate: controls act on each sample's `valid` bit.
    static const uint8_t kRcCurrentPolls = 10;

    // The control input and the armed reading come from the FC over MSP, from
    // the poll of whichever firmware identified.
    FcLink(MspClient &msp, uint32_t pollPeriodMs, const FcVersionFloors &floors,
           BetaflightControlPoll &bfPoll, InavControlPoll &inavPoll);

    // For a product with its own control input and armed reading. No poll
    // runs, so the MSP left is identification, the capability probe and the OSD
    // writes. samplePeriodMs is the input's, for rcCurrent(). The product
    // reports a quiet FC through fcAbsent().
    FcLink(MspClient &msp, uint32_t samplePeriodMs, const FcVersionFloors &floors,
           ControlInput &input, ArmedAuthority &armed);

    void update(uint32_t now);

    // From a product that hears the FC some other way, on each update while
    // the FC is quiet: a supported association drops. This takes the place of
    // the consecutive MSP timeouts that drop it while a poll runs.
    void fcAbsent();

    // Samples carry the link's own epoch. It is new after a pass with no FC to
    // take a sample from, when the sample comes from the other FC's input, and
    // when the input starts one, so a control moved while the FC was away is
    // not a press and no epoch repeats an earlier one.
    bool takeSample(ControlSample &out);

    // Unidentified FC, or association dropped: Unknown at once. A request
    // retires every earlier one in both firmwares.
    void requestArmedReading(uint32_t deadline);
    bool takeArmedReading(ArmedReading &out);

    // Refused while osdBackendEnabled() is false. Outcomes are taken from both
    // dialects: a write failed by redetection belongs to the deselected one.
    bool submitOsdText(uint8_t slot, const char *text);
    bool takeOsdWriteOutcome(OsdWriteOutcome &out);

    FcState state() const { return ident_.state(); }
    FcVariant variant() const { return ident_.variant(); }
    FcVersion version() const { return ident_.version(); }

    // An FC that identified and went quiet (e.g. passthrough) reads Silent, not
    // NoFc. An unsupported build counts.
    bool everIdentified() const { return everIdentified_; }

    uint8_t apiMajor() const { return ident_.apiMajor(); }
    uint8_t apiMinor() const { return ident_.apiMinor(); }

    // False until positively established; INAV's is false until its probe
    // returns.
    bool osdCapable() const
    {
        const Backend *b = active();
        return b != nullptr && b->exchange.dialect().osdCapable();
    }

    // Variant supported, version floor passed and OSD capability present.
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

    // Unlike qualified(), drops again once valid samples stop.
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
    // One firmware's transactions, and where its answers come from.
    struct Backend
    {
        FcExchange exchange;
        ControlInput &input;
        ArmedAuthority &armed;
    };

    // What both public constructors share. A null poll runs no poll.
    FcLink(MspClient &msp, uint32_t periodMs, const FcVersionFloors &floors, MspControlPoll *bfPoll,
           ControlInput &bfInput, ArmedAuthority &bfArmed, MspControlPoll *inavPoll, ControlInput &inavInput,
           ArmedAuthority &inavArmed);

    void onIdentifying(uint32_t now, const MspClient::Reply &r);
    void dropAssociation();

    // Null until identification permits control.
    Backend *active();
    const Backend *active() const { return const_cast<FcLink *>(this)->active(); }

    MspClient &msp_;
    Identification ident_;
    uint32_t recheckAt_;
    uint32_t continuityLosses_;
    bool everIdentified_;

    // Requested with no FC to ask; taken as Unknown.
    bool unidentifiedReadingPending_;

    const uint32_t rcCurrentMs_;
    uint32_t updateMs_;
    bool everValid_;
    uint32_t lastValidMs_;
    bool away_;
    const Backend *from_; // the backend the last sample came from
    uint32_t inputEpoch_;
    uint32_t epoch_;

    // Consecutive MSP timeouts drop the association: only while a poll runs.
    const bool continuityByMsp_;

    BetaflightDialect bfDialect_;
    InavDialect inavDialect_;
    Backend bf_;
    Backend inav_;
};
