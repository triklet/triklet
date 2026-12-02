#pragma once

#include <stdint.h>

#include "FcLink.h"
#include "OsdFormatter.h"

// The owned OSD slots, what each shows and should show. One write in flight,
// element 1 before element 2, nothing rewritten that a slot already shows.
// FcLink::submitOsdText refuses while the OSD backend is disabled.

// One counter per terminal write outcome.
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

    // Not all failures: Aborted is the association changing under a write.
    uint32_t unsettled() const { return timedOut + undeliverable + aborted; }
};

class OsdWriter
{
public:
    static const uint8_t kElements = 2;

    struct Config
    {
        uint8_t slot[kElements]; // zero-based custom message / element slots

        // The stored value arrives later through startWith().
        bool sendEnabled;

        Config()
            : slot(), sendEnabled(true)
        {
            slot[0] = 0;
            slot[1] = 1;
        }
    };

    explicit OsdWriter(FcLink &link, const Config &cfg = Config());

    // Blank until first called.
    void show(const OsdElements &e);

    // The send preference at start-up, before the first update() only; off
    // writes nothing at all.
    void startWith(bool on);

    // Off: both owned slots blank once, then relinquished. On: every slot is
    // unknown again and rewritten. Idempotent, so it may be called every pass.
    void setSendPreference(bool on);

    // Takes the last write's outcome and submits the next due one. Unpaced:
    // FcLink sends a write at a poll boundary, or with no poll once MSP is free.
    void update();

    // False while a write is due or in flight, and while the backend is
    // disabled.
    bool inSync() const;

    // Preference off and both blanks delivered: no write until turned on.
    bool relinquished() const { return relinquished_; }

    // The writer is the single consumer of FcLink's write outcomes.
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

    // The element in flight (-1 for none) and the text it carries.
    int8_t inFlight_;
    char inFlightText_[kOsdElementChars + 1];

    OsdWriteDiag diag_;
};
