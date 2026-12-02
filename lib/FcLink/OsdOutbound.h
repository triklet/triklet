#pragma once

#include <stdint.h>

#include "MspClient.h"
#include "MspCodec.h"
#include "OsdWriteOutcome.h"

// One OSD text write: queued, in flight, then resolved. A second is refused
// until the first is taken, keeping one outstanding MSP transaction.
struct OsdOutbound
{
    // MspPayloads' OSD encoders: slot, text, out, cap.
    typedef uint8_t (*Encoder)(uint8_t, const char *, uint8_t *, uint8_t);

    uint8_t payload[kMspMaxWritePayload];
    uint8_t len;
    bool queued;
    bool inFlight;
    bool ready;
    OsdWriteOutcome outcome;

    OsdOutbound()
        : payload(), len(0), queued(false), inFlight(false), ready(false),
          outcome(OsdWriteOutcome::Aborted) {}

    bool idle() const { return !queued && !inFlight; }

    // Also refused when the encoder refuses (unknown slot, text too long).
    bool submit(Encoder encode, uint8_t slot, const char *text)
    {
        if (!idle())
        {
            return false;
        }
        len = encode(slot, text, payload, sizeof payload);
        queued = (len != 0);
        return queued;
    }

    void sent()
    {
        queued = false;
        inFlight = true;
    }

    // No default case, so -Werror=switch catches a new MspClient outcome.
    void resolve(MspClient::Outcome o)
    {
        switch (o)
        {
        case MspClient::Outcome::Answered:
            resolve(OsdWriteOutcome::Delivered);
            return;

        case MspClient::Outcome::Rejected:
            resolve(OsdWriteOutcome::Refused);
            return;

        case MspClient::Outcome::TimedOut:
            resolve(OsdWriteOutcome::TimedOut);
            return;

        case MspClient::Outcome::Unsendable:
            resolve(OsdWriteOutcome::Undeliverable);
            return;

        case MspClient::Outcome::None:
            // Nothing terminated; the transaction is still running.
            return;
        }
    }

    // A pending write is aborted, not dropped silently: OsdWriter clears its
    // `inFlight_` only on taking an outcome.
    void redetected()
    {
        if (!idle())
        {
            resolve(OsdWriteOutcome::Aborted);
        }
    }

    bool take(OsdWriteOutcome &o)
    {
        if (!ready)
        {
            return false;
        }
        o = outcome;
        ready = false;
        return true;
    }

private:
    void resolve(OsdWriteOutcome o)
    {
        queued = false;
        inFlight = false;
        ready = true;
        outcome = o;
    }
};
