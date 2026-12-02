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

// Which endings mean the FC saw the bytes. Delivered and Refused settle the
// slot (the same bytes again get the same answer); the other three never
// reached it and leave the slot unknown.
//
// Aborted's arm is belt-and-braces: the outcome is produced only by
// redetected(), so osdBackendEnabled() is false and update() reaches
// forgetShown() on the same pass, clearing the flag a settle would set. No test
// pins it.
//
// A switch so -Werror=switch fails the build for a terminal cause added
// without deciding whether it settles.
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
      // A boot with the preference off writes nothing, the owned-slot
      // initialisation included, so it starts relinquished.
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
        // The owned-slot initialisation runs again: nothing the slots show
        // is trusted.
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
    // An unchanged slot is not rewritten. A slot of unknown content
    // (backend just up, or the last write did not land) is due: the owned-slot
    // initialisation.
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

        // Every outcome is terminal; leaving inFlight_ set would stop the
        // writer.
        inFlight_ = -1;
    }

    // While the backend is down nothing about the slots is known (an FC
    // that restarted shows whatever it persisted), so every owned slot
    // is rewritten when it comes up. Not while the preference is off.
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

            // The one counter no terminal outcome moves: writes accepted into
            // the outbound queue, which can still be aborted before the
            // wire. Outcomes with inFlight_ < 0 are dropped above, so issued is
            // not the sum of the other five.
            diag_.issued++;
        }
        // Refused by the link (busy): tried again next pass, same element.
        return;
    }

    // Nothing due. With the preference off, the blanks have been written
    // once and the slots are the FC's until the preference comes back.
    if (!sendEnabled_)
    {
        relinquished_ = true;
    }
}
