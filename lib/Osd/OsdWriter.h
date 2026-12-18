#pragma once

#include <stdint.h>

#include "FcLink.h"
#include "OsdFormatter.h"

struct OsdWriteDiag
{
    uint32_t issued;
    uint32_t delivered;
    uint32_t refused;
    uint32_t timedOut;
    uint32_t undeliverable;
    uint32_t aborted;

    OsdWriteDiag()
        : issued(0), delivered(0), refused(0), timedOut(0), undeliverable(0), aborted(0) {}

    void note(OsdWriteOutcome o)
    {
        switch (o)
        {
        case OsdWriteOutcome::Delivered:
            delivered++;
            return;
        case OsdWriteOutcome::Refused:
            refused++;
            return;
        case OsdWriteOutcome::TimedOut:
            timedOut++;
            return;
        case OsdWriteOutcome::Undeliverable:
            undeliverable++;
            return;
        case OsdWriteOutcome::Aborted:
            aborted++;
            return;
        }
    }

    uint32_t unsettled() const { return timedOut + undeliverable + aborted; }
};

class OsdWriter
{
public:
    static const uint8_t kElements = 2;

    struct Config
    {
        uint8_t slot[kElements];

        bool sendEnabled;

        Config()
            : slot(), sendEnabled(true)
        {
            slot[0] = 0;
            slot[1] = 1;
        }
    };

    explicit OsdWriter(FcLink &link, const Config &cfg = Config());

    void show(const OsdElements &e);

    void startWith(bool on);

    void setSendPreference(bool on);

    void update();

    bool inSync() const;

    bool relinquished() const { return relinquished_; }

    const OsdWriteDiag &writeDiag() const { return diag_; }

private:
    const char *target(uint8_t element) const;
    bool due(uint8_t element) const;
    void forgetShown();

    FcLink &link_;
    uint8_t slot_[kElements];

    char desired_[kElements][kOsdElementChars + 1];
    char shown_[kElements][kOsdElementChars + 1];
    bool shownKnown_[kElements];

    bool sendEnabled_;
    bool relinquished_;

    int8_t inFlight_;
    char inFlightText_[kOsdElementChars + 1];

    OsdWriteDiag diag_;
};
