#include "MspClient.h"
#include "msp_ids.h"

bool MspClient::request(uint16_t cmd, const uint8_t *payload, uint8_t len, uint32_t now)
{
    if (held_ || !retry_.tryStart(now))
    {
        return false;
    }

    uint8_t frame[kMspRequestLen + kMspMaxWritePayload];
    const uint8_t n = mspEncodeFrame(cmd, payload, len, frame, sizeof(frame));

    if (n == 0 || !mspPortWrite(frame, n))
    {
        retry_.terminated(now, false);
        replyCmd_ = cmd;
        replyLen_ = 0;
        outcome_ = Outcome::Unsendable;
        return false;
    }

    pending_ = cmd;
    startedAt_ = now;
    return true;
}

void MspClient::update(uint32_t now)
{
    for (uint8_t i = 0; i < kBytesPerUpdate; i++)
    {
        if (rxNext_ >= rxLen_)
        {
            rxLen_ = mspPortRead(rx_, sizeof(rx_));
            rxNext_ = 0;
            if (rxLen_ == 0)
            {
                break;
            }
        }
        const uint8_t b = rx_[rxNext_++];

        if (sink_ != nullptr && decoder_.idle() && b != '$')
        {
            sink_->feed(b);
            continue;
        }
        if (!decoder_.feed(b))
        {
            continue;
        }

        fcFrames_++;

        if (!retry_.outstanding() || decoder_.cmd() != pending_)
        {
            unmatched_++;
            continue;
        }

        replyCmd_ = decoder_.cmd();
        replyLen_ = decoder_.length();
        outcome_ = decoder_.errorReply() ? Outcome::Rejected : Outcome::Answered;
        retry_.terminated(now, outcome_ == Outcome::Answered);

        timeouts_ = 0;
        return;
    }

    if (retry_.outstanding() && (int32_t)(now - startedAt_) >= (int32_t)deadlineMs_)
    {
        replyCmd_ = pending_;
        replyLen_ = 0;
        outcome_ = Outcome::TimedOut;
        retry_.terminated(now, false);

        decoder_.abandon();

        if (timeouts_ < 255)
        {
            timeouts_++;
        }
    }
}

MspClient::Reply MspClient::take()
{
    const Reply r = {outcome_, replyCmd_, decoder_.payload(), replyLen_};
    outcome_ = Outcome::None;
    return r;
}
