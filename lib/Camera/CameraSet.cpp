#include "CameraSet.h"

#include <string.h>

#include "CameraProfile.h" // readinessNeedsActiveScan
#include "CameraScan.h"
#include "TextCopy.h"

CameraSet::CameraSet(CameraScan &scan, uint32_t windowMs)
    : scan_(scan), windowMs_(windowMs), windowStartMs_(0), window_(Window::Unopened),
      detected_(0), woken_(0), wokenAtMs_(), records_(), priority_(), priorityCount_(0), unusable_(0)
{
}

void CameraSet::publishAddresses()
{
    // The detected set's scan is filtered to the stored set's addresses, so
    // only a membership change can change the filter. Sent as the whole slot
    // array; the source takes the used records.
    //
    // Every path that changes membership must end here: restore() (add() goes
    // through it) and removeSlot(). A bulk write into records_ would leave
    // every restored camera out of the filter and never detected.
    scan_.watch(records_, kCameraSlots);
}

int8_t CameraSet::priorityIndexOfSlot(uint8_t slot) const
{
    for (uint8_t i = 0; i < priorityCount_; i++)
    {
        if (priority_[i] == slot)
            return (int8_t)i;
    }
    return -1;
}

uint8_t CameraSet::add(CameraModel model, const uint8_t *bond, uint8_t bondLen,
                       const char *cameraName, const char *osdName)
{
    // Eight cameras fill slots 1..8, the lowest free first; the ninth
    // is SET_FULL.
    const uint8_t slot = freeSlot();
    if (slot == 0 || bond == nullptr || bondLen == 0 || bondLen > kCameraBondBytes)
    {
        return 0;
    }

    CameraRecord r;
    r.slot = slot;
    r.model = model;
    r.bondLen = bondLen;
    memcpy(r.bond, bond, bondLen);
    copyBounded(r.cameraName, cameraName, kCameraNameChars);
    copyBounded(r.osdName, osdName, kCameraOsdNameChars);
    if (restore(r) == 0)
    {
        return 0;
    }
    // The bind that put it here is the proof it is present.
    detected_ = (uint8_t)(detected_ | (uint8_t)(1u << (slot - 1)));
    return slot;
}

uint8_t CameraSet::restore(const CameraRecord &record)
{
    const uint8_t slot = record.slot;
    if (slot < 1 || slot > kCameraSlots || records_[slot - 1].used() || record.bondLen == 0 ||
        record.bondLen > kCameraBondBytes)
    {
        return 0;
    }

    CameraRecord &r = records_[slot - 1];
    r = record;
    r.cameraName[kCameraNameChars] = 0;
    r.osdName[kCameraOsdNameChars] = 0;

    priority_[priorityCount_++] = slot; // lowest priority: the end of the order
    publishAddresses();
    return slot;
}

uint8_t CameraSet::freeSlot() const
{
    for (uint8_t s = 1; s <= kCameraSlots; s++)
    {
        if (!records_[s - 1].used())
            return s;
    }
    return 0;
}

bool CameraSet::removeSlot(uint8_t slot)
{
    if (bySlot(slot) == nullptr)
    {
        return false;
    }

    // Zeroing the record destroys the names and the bond material together, so
    // the next camera in the slot inherits nothing.
    records_[slot - 1] = CameraRecord();
    unusable_ = (uint8_t)(unusable_ & (uint8_t)~(1u << (slot - 1))); // and its lost bond with it
    detected_ = (uint8_t)(detected_ & (uint8_t)~(1u << (slot - 1))); // the slot's next camera was not heard
    woken_ = (uint8_t)(woken_ & (uint8_t)~(1u << (slot - 1)));

    const int8_t idx = priorityIndexOfSlot(slot);
    for (uint8_t i = (uint8_t)idx; i + 1 < priorityCount_; i++)
    {
        priority_[i] = priority_[i + 1];
    }
    priorityCount_--;
    publishAddresses();
    return true;
}

const CameraRecord *CameraSet::byPriority(uint8_t index) const
{
    return index < priorityCount_ ? &records_[priority_[index] - 1] : nullptr;
}

const CameraRecord *CameraSet::bySlot(uint8_t slot) const
{
    if (slot < 1 || slot > kCameraSlots || !records_[slot - 1].used())
    {
        return nullptr;
    }
    return &records_[slot - 1];
}

bool CameraSet::rename(uint8_t slot, const char *cameraName, const char *osdName)
{
    if (bySlot(slot) == nullptr)
    {
        return false;
    }
    CameraRecord &r = records_[slot - 1];
    copyBounded(r.cameraName, cameraName, kCameraNameChars);
    copyBounded(r.osdName, osdName, kCameraOsdNameChars);
    return true;
}

bool CameraSet::setOrder(const uint8_t *slotsByPriority, uint8_t count)
{
    if (slotsByPriority == nullptr || count != priorityCount_)
    {
        return false;
    }
    uint8_t seen = 0;
    for (uint8_t i = 0; i < count; i++)
    {
        const uint8_t s = slotsByPriority[i];
        if (bySlot(s) == nullptr || (seen & (uint8_t)(1u << (s - 1))) != 0)
        {
            return false;
        }
        seen = (uint8_t)(seen | (uint8_t)(1u << (s - 1)));
    }
    for (uint8_t i = 0; i < count; i++)
    {
        priority_[i] = slotsByPriority[i];
    }
    return true;
}

void CameraSet::raisePriority(uint8_t index)
{
    if (index == 0 || index >= priorityCount_)
    {
        return;
    }
    const uint8_t tmp = priority_[index - 1];
    priority_[index - 1] = priority_[index];
    priority_[index] = tmp;
}

void CameraSet::lowerPriority(uint8_t index)
{
    if (index + 1 >= priorityCount_)
    {
        return;
    }
    const uint8_t tmp = priority_[index + 1];
    priority_[index + 1] = priority_[index];
    priority_[index] = tmp;
}

void CameraSet::observe(uint32_t now)
{
    if (window_ == Window::Closed)
    {
        return;
    }
    if (window_ == Window::Unopened)
    {
        window_ = Window::Open;
        windowStartMs_ = now;
    }
    // Heard since the window opened, so a reading older than that is
    // not counted; or connected, because a held peripheral stops advertising.
    // Nor is one from after the window's end, however late the pass that
    // closes it arrives: what counts is when the camera was heard.
    const uint32_t elapsed = now - windowStartMs_;
    const bool inside = elapsed <= windowMs_;
    for (uint8_t i = 0; i < priorityCount_; i++)
    {
        const CameraRecord *r = byPriority(i);
        if (detected(*r))
        {
            continue; // never cleared here, so nothing left to ask every pass
        }
        const uint32_t since = scan_.msSinceAdvertised(*r, now);
        if ((since <= elapsed && elapsed - since <= windowMs_) || (inside && scan_.connected(*r)))
        {
            detected_ = (uint8_t)(detected_ | (uint8_t)(1u << (r->slot - 1)));
        }
    }
    // Closed after the walk, so the pass that ends the window still counts
    // what was heard up to its end.
    if (elapsed >= windowMs_)
    {
        window_ = Window::Closed;
    }
}

bool CameraSet::windowOpen(uint32_t now) const
{
    return window_ == Window::Unopened || windowLeftMs(now) > 0;
}

uint32_t CameraSet::windowLeftMs(uint32_t now) const
{
    const uint32_t elapsed = now - windowStartMs_;
    return window_ == Window::Open && elapsed < windowMs_ ? windowMs_ - elapsed : 0;
}

bool CameraSet::wakeCandidate(const CameraRecord &record, const CameraServing *serviceableBy) const
{
    // A model whose wake is the connection is no candidate: unheard, it is
    // off or out of range.
    return !detected(record) && wakesByBroadcast(record.model) && selectable(record, serviceableBy);
}

void CameraSet::markWoken(const CameraRecord &record, uint32_t now)
{
    if (record.slot >= 1 && record.slot <= kCameraSlots)
    {
        woken_ = (uint8_t)(woken_ | (uint8_t)(1u << (record.slot - 1)));
        wokenAtMs_[record.slot - 1] = now;
    }
}

bool CameraSet::wokenByBridge(const CameraRecord &record) const
{
    return record.slot >= 1 && record.slot <= kCameraSlots &&
           (woken_ & (uint8_t)(1u << (record.slot - 1))) != 0;
}

bool CameraSet::wokenWithin(const CameraRecord &record, uint32_t withinMs, uint32_t now) const
{
    return wokenByBridge(record) && now - wokenAtMs_[record.slot - 1] < withinMs;
}

bool CameraSet::rankedAwake(const CameraRecord &record) const
{
    return detected(record) && !wokenByBridge(record) && scan_.readiness(record) != CameraReadiness::Asleep;
}

bool CameraSet::detected(const CameraRecord &record) const
{
    return record.slot >= 1 && record.slot <= kCameraSlots &&
           (detected_ & (uint8_t)(1u << (record.slot - 1))) != 0;
}

bool CameraSet::usable(const CameraRecord &record) const
{
    return record.slot >= 1 && record.slot <= kCameraSlots &&
           (unusable_ & (uint8_t)(1u << (record.slot - 1))) == 0;
}

bool CameraSet::selectable(const CameraRecord &record, const CameraServing *serviceableBy) const
{
    return usable(record) && (serviceableBy == nullptr || serviceableBy->canServe(record));
}

CameraPresence CameraSet::presence(const CameraRecord &record) const
{
    if (scan_.connected(record))
    {
        return CameraPresence::Connected;
    }
    if (!detected(record))
    {
        return CameraPresence::NotDetected;
    }
    // With the status scan in force the row is live: offline once
    // unheard, and the last reading that said something, since an
    // advertisement and its scan response arrive apart.
    CameraReadiness readiness;
    if (scan_.statusScanning())
    {
        const SeenTable::Reading seen = scan_.seenReading(record, scan_.lastPass());
        if (unheard(seen))
        {
            return CameraPresence::DetectedOffline;
        }
        readiness = seen.known;
    }
    else
    {
        readiness = scan_.readiness(record);
    }
    switch (readiness)
    {
    case CameraReadiness::Awake:
        return CameraPresence::DetectedAwake;
    case CameraReadiness::Asleep:
        return CameraPresence::DetectedAsleep;
    case CameraReadiness::Unknown:
        break;
    }
    return CameraPresence::Detected;
}

CameraSet::Choice CameraSet::choose(const CameraServing *serviceableBy) const
{
    // One walk, highest priority first: the first eligible camera ranked awake
    // wins at once, and the first of the rest is kept in case none is.
    Choice asleep = {nullptr, priorityCount_, false};
    for (uint8_t i = 0; i < priorityCount_; i++)
    {
        const CameraRecord *r = byPriority(i);
        if (!detected(*r) || !selectable(*r, serviceableBy))
        {
            continue;
        }
        if (rankedAwake(*r))
        {
            return Choice{r, i, true};
        }
        if (asleep.record == nullptr)
        {
            asleep = Choice{r, i, false};
        }
    }
    return asleep;
}

bool CameraSet::needsActiveReadiness(const CameraServing *serviceableBy) const
{
    for (uint8_t i = 0; i < priorityCount_; i++)
    {
        const CameraRecord *r = byPriority(i);
        if (selectable(*r, serviceableBy) && readinessNeedsActiveScan(r->model))
        {
            return true;
        }
    }
    return false;
}

bool CameraSet::choiceSettledWithin(uint32_t withinMs, uint32_t now, const CameraServing *serviceableBy) const
{
    for (uint8_t i = 0; i < priorityCount_; i++)
    {
        const CameraRecord *r = byPriority(i);
        if (!selectable(*r, serviceableBy))
        {
            continue; // a camera never selected is not waited for either
        }
        if (scan_.connected(*r))
        {
            return true; // a held camera is awake, and wins the walk it heads
        }
        if (scan_.msSinceAdvertised(*r, now) > withinMs)
        {
            return false; // unheard, and it ranks above every camera after it
        }
        const bool awake = !advertisesReadiness(r->model) || scan_.readiness(*r) == CameraReadiness::Awake;
        if (awake && !wokenByBridge(*r))
        {
            return true;
        }
    }
    return true;
}

const CameraRecord *CameraSet::nextDetectedAfter(uint8_t afterSlot,
                                                 const CameraServing *serviceableBy) const
{
    if (priorityCount_ == 0)
    {
        return nullptr;
    }
    // Start one before the head when the slot is not in the order (or is 0), so
    // the walk below visits the highest priority first and wraps the whole set.
    const int8_t idx = priorityIndexOfSlot(afterSlot);
    const uint8_t from = idx >= 0 ? (uint8_t)idx : (uint8_t)(priorityCount_ - 1);

    for (uint8_t step = 1; step <= priorityCount_; step++)
    {
        const CameraRecord *r = byPriority((uint8_t)((from + step) % priorityCount_));
        if (r->slot == afterSlot || !detected(*r) || !selectable(*r, serviceableBy)) // Never the one named
        {
            continue;
        }
        return r;
    }
    return nullptr;
}

SeenTable::Reading CameraSet::seenReading(const CameraRecord &record, uint32_t now) const
{
    return scan_.seenReading(record, now);
}
