#include "ConfigValidate.h"

#include "ControlCatalogue.h"
#include "ControlSample.h"
#include "ControlSet.h"
#include "ControlEvaluator.h"

namespace
{

Verdict refuse(ConfigField field, ConfigReason reason, uint8_t slot = 0, uint8_t holder = 0)
{
    Verdict v;
    v.ok = false;
    v.field = field;
    v.reason = reason;
    v.slot = slot;
    v.holder = holder;
    return v;
}

// The field a refusal names, per action.
const ConfigField kControlFields[] = {ConfigField::RecordControl, ConfigField::ModeControl,
                                      ConfigField::SwitchCameraControl};
static_assert(sizeof kControlFields / sizeof kControlFields[0] == kControlActions, "one field per action");

bool knownKind(ControlKind k)
{
    return k == ControlKind::Trigger || k == ControlKind::Switch || k == ControlKind::Selector;
}

uint8_t textLength(const char *s, uint8_t cap)
{
    uint8_t n = 0;
    while (n < cap && s[n] != 0)
        n++;
    return n;
}

// The OSD name's alphabet for the four characters that reach the wire.
bool osdNameChar(char c)
{
    return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

// Printable ASCII, which is what an SSID may carry here.
bool ssidChar(char c)
{
    return c >= 0x20 && c <= 0x7E;
}

// One control, against the action it drives. An Unassigned control carries
// geometry nobody reads, so only its kind is checked (Reset leaves three
// defaulted controls). A Selector's regions depend on the enabled set;
// `enabledModes` is read for nothing else.
Verdict checkControl(const ControlConfig &c, ControlAction action, ConfigField field,
                     uint16_t enabledModes)
{
    if (!knownKind(c.kind))
    {
        return refuse(field, ConfigReason::UnknownEnumValue);
    }
    if (!c.assigned())
    {
        return Verdict();
    }
    if (!kindPermittedFor(c.kind, action))
    {
        return refuse(field, ConfigReason::KindNotPermittedForAction);
    }
    if (c.aux > ControlSample::kMaxAux)
    {
        return refuse(field, ConfigReason::AuxOutOfRange);
    }
    if (c.kind == ControlKind::Trigger || c.kind == ControlKind::Switch)
    {
        if (c.range.max <= c.range.min)
        {
            return refuse(field, ConfigReason::RangeNotOrdered);
        }
        if (!RangeEvaluator::widthIsAcceptable(c.range))
        {
            return refuse(field, ConfigReason::RangeTooNarrow);
        }
    }
    // With three regions the middle region must be as wide as a range may be
    // (four hysteresis widths): narrower, and a switch resting in it would sit
    // inside both bands and the latches would not be monotone. The document
    // contradicts itself, so load asks too. The second boundary is read only
    // with three regions.
    if (c.kind == ControlKind::Selector &&
        selectorLayout(enabledModes, c.cycleLow).regions == 3 &&
        !RangeEvaluator::widthIsAcceptable(Range{c.boundaryUs, c.boundary2Us}))
    {
        return refuse(field, ConfigReason::BoundariesTooClose);
    }
    return Verdict();
}

// Reachability on the fixed 900-2100 us axis: commit's gate, never load's. A
// document stored before the axis was fixed may carry unreachable geometry,
// and refusing it at load would reset the whole configuration over a usability
// question. Load takes it intact, the evaluator runs it with its hysteresis,
// and the bound applies when the pilot next edits it.
Verdict checkReachable(const ControlConfig &c, ConfigField field, uint16_t enabledModes)
{
    if (!c.assigned())
    {
        return Verdict();
    }
    if (c.kind == ControlKind::Trigger || c.kind == ControlKind::Switch)
    {
        // The question is enterability, not mere intersection with the axis: a
        // range within one hysteresis of a limit intersects yet is dead,
        // because the limit it rests against is not the side that evaluating a
        // reported value beyond the axis at the limit opens. {800, 900} opens
        // its low side on the floor but keeps `max - h` = 890 above it;
        // {2100, 2400} is the mirror. "Either limit" means the outward-facing
        // side only, exactly as RangeEvaluator::update runs it, so this is that
        // machine's own canEnter. Every range on the axis with a legal width
        // still passes.
        if (!RangeEvaluator::canEnter(c.range))
        {
            return refuse(field, ConfigReason::RangeUnreachable);
        }
    }
    // A Selector's boundary must leave both regions reachable; on the fixed
    // axis that is decidable here with no channel span.
    //
    // The high region is the evaluator's one-sided edge, so the question is put
    // to the evaluator: entering it is the high region, leaving it the low one.
    // The bound is asymmetric (911..2090 at the shipped hysteresis), which is
    // the hysteresis's own asymmetry. With three regions the same question is
    // put to the second boundary.
    if (c.kind == ControlKind::Selector)
    {
        const bool three = selectorLayout(enabledModes, c.cycleLow).regions == 3;
        const uint16_t boundaries[] = {c.boundaryUs, c.boundary2Us};
        for (uint8_t i = 0; i < (three ? 2 : 1); i++)
        {
            const Range above = {boundaries[i], RangeEvaluator::kAxisMaxUs};
            if (!RangeEvaluator::canEnter(above) || !RangeEvaluator::canLeave(above))
            {
                return refuse(field, ConfigReason::BoundaryOutOfRange);
            }
        }
    }
    return Verdict();
}

// The three controls' reachability, each skipped where `stored` holds it
// unchanged (sameControl). A null `stored` asks it of all three.
Verdict checkControlsReachable(const ConfigDocument &doc, const ConfigDocument *stored)
{
    const uint16_t modes = doc.bridge.enabledModes;
    for (uint8_t i = 0; i < kControlActions; i++)
    {
        const ControlAction a = (ControlAction)i;
        const ControlConfig &c = controlOf(doc.bridge, a);
        if (stored != nullptr &&
            sameControl(c, modes, controlOf(stored->bridge, a), stored->bridge.enabledModes))
        {
            continue;
        }
        const Verdict v = checkReachable(c, kControlFields[i], modes);
        if (!v.ok)
            return v;
    }
    return Verdict();
}

} // namespace

Verdict ConfigValidate::checkDocument(const ConfigDocument &doc)
{
    if (doc.bridge.enabledModes == 0)
    {
        return refuse(ConfigField::EnabledModes, ConfigReason::NoModeEnabled);
    }
    if ((doc.bridge.enabledModes & (uint16_t)~kEnableableModes) != 0)
    {
        return refuse(ConfigField::EnabledModes, ConfigReason::NotAPilotMode);
    }

    const uint16_t modes = doc.bridge.enabledModes;
    for (uint8_t i = 0; i < kControlActions; i++)
    {
        const ControlAction a = (ControlAction)i;
        const Verdict v = checkControl(controlOf(doc.bridge, a), a, kControlFields[i], modes);
        if (!v.ok)
            return v;
    }

    const uint8_t ssidLen = textLength(doc.bridge.setupSsid, kSetupSsidChars);
    if (ssidLen == 0 || ssidLen > kSetupSsidChars)
    {
        return refuse(ConfigField::SetupSsid, ConfigReason::SsidLength);
    }
    for (uint8_t i = 0; i < ssidLen; i++)
    {
        if (!ssidChar(doc.bridge.setupSsid[i]))
        {
            return refuse(ConfigField::SetupSsid, ConfigReason::SsidCharset);
        }
    }

    uint8_t used = 0;
    uint8_t rankSeen = 0; // a bit per rank: uniqueness and contiguity in one pass
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        const CameraConfig &c = doc.cameras[i];
        if (!c.used())
        {
            continue;
        }
        used++;

        // Keyed by slot: an entry that disagrees with its index is not
        // recoverable.
        if (c.slot != (uint8_t)(i + 1))
        {
            return refuse(ConfigField::CameraSlot, ConfigReason::SlotOutOfRange, c.slot);
        }
        const uint8_t nameLen = textLength(c.osdName, kCameraOsdNameChars);
        if (nameLen == 0 || nameLen > kCameraOsdNameChars)
        {
            return refuse(ConfigField::CameraOsdName, ConfigReason::OsdNameLength, c.slot);
        }
        for (uint8_t n = 0; n < nameLen; n++)
        {
            if (!osdNameChar(c.osdName[n]))
            {
                return refuse(ConfigField::CameraOsdName, ConfigReason::OsdNameCharset, c.slot);
            }
        }
        for (uint8_t j = 0; j < i; j++)
        {
            const CameraConfig &other = doc.cameras[j];
            if (!other.used())
            {
                continue;
            }
            uint8_t k = 0;
            while (k < kCameraOsdNameChars && c.osdName[k] != 0 && c.osdName[k] == other.osdName[k])
            {
                k++;
            }
            if (c.osdName[k] == other.osdName[k])
            {
                return refuse(ConfigField::CameraOsdName, ConfigReason::OsdNameNotUnique, c.slot,
                              other.slot);
            }
        }

        if (c.priorityRank == 0 || c.priorityRank > kCameraSlots)
        {
            return refuse(ConfigField::CameraPriority, ConfigReason::PriorityNotContiguous, c.slot);
        }
        const uint8_t bit = (uint8_t)(1u << (c.priorityRank - 1));
        if ((rankSeen & bit) != 0)
        {
            return refuse(ConfigField::CameraPriority, ConfigReason::PriorityNotUnique, c.slot);
        }
        rankSeen = (uint8_t)(rankSeen | bit);
    }

    // With uniqueness established, ranks are 1..used when the low `used` bits
    // are set.
    const uint8_t wanted = (uint8_t)((used >= 8) ? 0xFFu : ((1u << used) - 1u));
    if (rankSeen != wanted)
    {
        return refuse(ConfigField::CameraPriority, ConfigReason::PriorityNotContiguous);
    }
    return Verdict();
}

Verdict ConfigValidate::check(const ConfigDocument &doc, const PairSet &paired,
                              const ConfigDocument *stored)
{
    Verdict v = checkDocument(doc);
    if (!v.ok)
    {
        return v;
    }
    v = checkControlsReachable(doc, stored);
    if (!v.ok)
    {
        return v;
    }

    // The one rule about a document other than this one, hence not in
    // checkDocument: load must take a configuration naming a lost slot and let
    // Reconcile drop the entry. Refusing is right only on the way into storage.
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        const CameraConfig &c = doc.cameras[i];
        if (!c.used())
        {
            continue;
        }
        const PairRecord &r = paired.records[i];
        if (!r.used() || r.slot != c.slot)
        {
            return refuse(ConfigField::CameraSlot, ConfigReason::SlotNotPaired, c.slot);
        }
    }
    return Verdict();
}

Verdict PairValidate::check(const PairSet &paired)
{
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        const PairRecord &r = paired.records[i];
        if (!r.used())
        {
            continue;
        }
        if (r.slot != (uint8_t)(i + 1))
        {
            return refuse(ConfigField::PairSlot, ConfigReason::SlotOutOfRange, r.slot);
        }
        if (r.bondLen == 0 || r.bondLen > kCameraBondBytes)
        {
            return refuse(ConfigField::PairBond, ConfigReason::BondLength, r.slot);
        }
    }
    return Verdict();
}
