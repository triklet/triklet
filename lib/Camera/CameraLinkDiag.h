#pragma once

#include <stdint.h>

// Counters on a BLE camera driver's link, for the bench report; nothing in RUN
// reads them, so they are not on the driver interface. Shared by every driver
// so the reports line up.
struct CameraLinkDiag
{
    uint16_t attempts;    // connect() calls that reached the radio
    uint16_t linkFailed;  // NimBLE's connect() returned false (no link, or timed out)
    uint16_t noSecurity;  // linked, but the link did not come out encrypted and bonded
    uint16_t noService;   // linked, but the vendor service or a characteristic was missing
    uint16_t noSubscribe; // linked, but a CCCD write was refused
    uint16_t lost;        // an established link went away
    int lastErr;          // NimBLE's last error code after a failed connect()
    uint16_t writes;      // GATT writes attempted on the vendor characteristics...
    uint16_t writeFailed; // ...and how many the camera refused or the stack failed

    // Which layer refused it: each has a different owner.
    enum class Refusal : uint8_t
    {
        None = 0,
        NotSent = 1,    // never reached the radio: the camera task's queue was full
        Transport = 2,  // the GATT write itself did not complete -- the link's
        Protocol = 3,   // answered "invalid parameter": the frame was wrong -- the codec's
        Refused = 4,    // answered and did not succeed: understood, and declined
        Unanswered = 5, // never answered at all: timed out, or the link dropped
    };
    uint16_t notSent;
    uint16_t transportFailed;
    uint16_t protocolFailed;
    uint16_t refusedFailed;
    uint16_t unansweredFailed;

    // The last refusal in full, so a single failure in a long run can be
    // traced.
    Refusal lastRefusal;
    uint8_t lastRefusalId; // driver-specific: a GoPro TLV id, a DUML command id
    uint8_t lastRefusalStatus;
    uint32_t lastRefusalMs;
    uint16_t notifications; // packets queued from the notify characteristics

    // The one mapping onto the counters, so drivers cannot miscount.
    void noteRefusal(Refusal why, uint8_t id, uint8_t status, uint32_t nowMs)
    {
        switch (why)
        {
        case Refusal::NotSent:
            notSent++;
            break;
        case Refusal::Transport:
            transportFailed++;
            break;
        case Refusal::Protocol:
            protocolFailed++;
            break;
        case Refusal::Refused:
            refusedFailed++;
            break;
        case Refusal::Unanswered:
            unansweredFailed++;
            break;
        case Refusal::None:
            return;
        }
        lastRefusal = why;
        lastRefusalId = id;
        lastRefusalStatus = status;
        lastRefusalMs = nowMs;
    }

    void failedWrite(Refusal why, uint8_t id, uint8_t status, uint32_t nowMs)
    {
        writeFailed++;
        noteRefusal(why, id, status, nowMs);
    }
};
