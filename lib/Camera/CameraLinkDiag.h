#pragma once

#include <stdint.h>

struct CameraLinkDiag
{
    uint16_t attempts;
    uint16_t linkFailed;
    uint16_t noSecurity;
    uint16_t noService;
    uint16_t noSubscribe;
    uint16_t lost;
    int lastErr;
    uint16_t writes;
    uint16_t writeFailed;

    enum class Refusal : uint8_t
    {
        None = 0,
        NotSent = 1,
        Transport = 2,
        Protocol = 3,
        Refused = 4,
        Unanswered = 5,
    };
    uint16_t notSent;
    uint16_t transportFailed;
    uint16_t protocolFailed;
    uint16_t refusedFailed;
    uint16_t unansweredFailed;

    Refusal lastRefusal;
    uint8_t lastRefusalId;
    uint8_t lastRefusalStatus;
    uint32_t lastRefusalMs;
    uint16_t notifications;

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
