#include "OsdWriter.h"

#include "TextCopy.h"

namespace
{

void copyText(char *dst, const char *src)
{
    copyBounded(dst, src, kOsdElementChars);
}

bool sameText(const char *a, const char *b)
{
    for (uint8_t i = 0; i <= kOsdElementChars; i++)
    {
        if (a[i] != b[i])
            return false;
        if (a[i] == 0)
            return true;
    }
    return true;
}

const char kBlank[] = "";

bool settlesSlot(OsdWriteOutcome o)
{
    switch (o)
    {
    case OsdWriteOutcome::Delivered:
    case OsdWriteOutcome::Refused:
        return true;

    case OsdWriteOutcome::TimedOut:
    case OsdWriteOutcome::Undeliverable:
    case OsdWriteOutcome::Aborted:
        return false;
    }
    return false;
}

} // namespace

OsdWriter::OsdWriter(FcLink &link, const Config &cfg)
    : link_(link), slot_(), desired_(), shown_(), shownKnown_(),
      sendEnabled_(cfg.sendEnabled),
      relinquished_(!cfg.sendEnabled),
      inFlight_(-1), inFlightText_(), diag_()
{
    for (uint8_t i = 0; i < kElements; i++)
        slot_[i] = cfg.slot[i];
}

void OsdWriter::show(const OsdElements &e)
{
    copyText(desired_[0], e.status);
    copyText(desired_[1], e.media);
}

void OsdWriter::startWith(bool on)
{
    sendEnabled_ = on;
    relinquished_ = !on;
}

void OsdWriter::setSendPreference(bool on)
{
    if (on == sendEnabled_)
    {
        return;
    }
    sendEnabled_ = on;
    relinquished_ = false;
    if (on)
    {
        forgetShown();
    }
}

void OsdWriter::forgetShown()
{
    for (uint8_t i = 0; i < kElements; i++)
        shownKnown_[i] = false;
}

const char *OsdWriter::target(uint8_t element) const
{
    return sendEnabled_ ? desired_[element] : kBlank;
}

bool OsdWriter::due(uint8_t element) const
{
    return !shownKnown_[element] || !sameText(shown_[element], target(element));
}

bool OsdWriter::inSync() const
{
    if (!link_.osdBackendEnabled() || inFlight_ >= 0)
    {
        return false;
    }
    for (uint8_t i = 0; i < kElements; i++)
    {
        if (due(i))
            return false;
    }
    return true;
}

void OsdWriter::update()
{
    OsdWriteOutcome o;
    while (link_.takeOsdWriteOutcome(o))
    {
        if (inFlight_ < 0)
        {
            continue;
        }
        diag_.note(o);
        if (settlesSlot(o))
        {
            copyText(shown_[inFlight_], inFlightText_);
            shownKnown_[inFlight_] = true;
        }

        inFlight_ = -1;
    }

    if (!link_.osdBackendEnabled())
    {
        forgetShown();
        return;
    }
    if (inFlight_ >= 0 || relinquished_)
    {
        return;
    }

    for (uint8_t i = 0; i < kElements; i++)
    {
        if (!due(i))
        {
            continue;
        }
        const char *t = target(i);
        if (link_.submitOsdText(slot_[i], t))
        {
            inFlight_ = (int8_t)i;
            copyText(inFlightText_, t);

            diag_.issued++;
        }
        return;
    }

    if (!sendEnabled_)
    {
        relinquished_ = true;
    }
}
