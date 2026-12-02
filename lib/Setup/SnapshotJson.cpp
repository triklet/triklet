#include "SnapshotJson.h"

#include <stdio.h>

#include "CameraProfile.h"
#include "ControlCatalogue.h"
#include "JsonOut.h"
#include "SetupRequest.h"

namespace
{

// The update's state, and what its outcome carries. The reason is
// a failure's and the candidate a warning's; each is empty otherwise. The last
// two are the ExpressLRS restore's: the image is ExpressLRS's, and this
// hardware takes one.
void update(JsonOut &j, const UpdateStatus &u)
{
    j.beginObject();
    j.key("state");
    j.str(updateStateName(u.state));
    j.key("reason");
    j.str(u.reason);
    j.key("candidate");
    j.str(u.candidate);
    j.key("elrs");
    j.boolean(u.expressLrs);
    j.key("restore");
    j.boolean(u.restore);
    j.endObject();
}

// One control as stored: aux 0 is Unassigned, and the half the kind
// does not read travels as it stands, because the editor shows both halves.
void control(JsonOut &j, const char *name, const ControlConfig &c)
{
    j.key(name);
    j.beginObject();
    j.key("kind");
    j.str(controlKindName(c.kind));
    j.key("aux");
    j.integer(c.aux);
    j.key("range");
    j.beginArray();
    j.integer(c.range.min);
    j.integer(c.range.max);
    j.endArray();
    j.key("boundary");
    j.integer(c.boundaryUs);
    j.key("boundary2");
    j.integer(c.boundary2Us);
    j.key("cycleLow");
    j.boolean(c.cycleLow);
    j.endObject();
}

// A Bridge card preference: as stored, and as this boot latched it, so the
// page can say a saved change waits for a restart.
void latched(JsonOut &j, const char *name, bool on, bool atBoot)
{
    j.key(name);
    j.beginObject();
    j.key("on");
    j.boolean(on);
    j.key("atBoot");
    j.boolean(atBoot);
    j.endObject();
}

// The composer's two strings, whether or not they are written.
void osdElements(JsonOut &j, const char *name, const OsdElements &e)
{
    j.key(name);
    j.beginObject();
    j.key("status");
    j.str(e.status);
    j.key("media");
    j.str(e.media);
    j.endObject();
}

// A camera-reported figure, or null where the camera has not reported it:
// nothing on the card is inferred.
template <typename T>
void tracked(JsonOut &j, const char *name, const Tracked<T> &t)
{
    j.key(name);
    if (t.valid)
        j.unsignedInteger(t.value);
    else
        j.null();
}

// The Pair sheet: the scan, its rows, the bind and its outcome. A row names its
// model's compatibility tier, so the page can refuse an Unsupported one.
void pairSheet(JsonOut &j, const SetupSnapshot &s)
{
    j.key("pair");
    j.beginObject();
    j.key("scan");
    j.str(discoveryStateName(s.scan));
    j.key("elapsedMs");
    j.unsignedInteger(s.scanElapsedMs);
    j.key("dwellMs");
    j.unsignedInteger(Discovery::kDwellMs);
    j.key("truncated");
    j.boolean(s.scanTruncated);
    j.key("candidates");
    j.beginArray();
    for (uint8_t i = 0; i < s.candidateCount && i < Discovery::kCandidates; i++)
    {
        const DiscoveryCandidate &c = s.candidates[i];
        char id[kBondIdChars + 1];
        writeBondId(c.bond, id);
        j.beginObject();
        j.key("id");
        j.str(id);
        j.key("model");
        j.str(cameraShownName(c.identity));
        j.key("name");
        j.str(c.name);
        j.key("rssi");
        j.integer(c.rssi);
        j.key("awake");
        if (c.awakeKnown)
            j.boolean(c.awake);
        else
            j.null();
        j.key("support");
        j.str(cameraSupportName(cameraSupportFor(c.identity.model)));
        j.endObject();
    }
    j.endArray();
    j.key("outcome");
    j.str(pairingOutcomeName(s.pairOutcome));
    j.key("slot");
    j.integer(s.pairedSlot);
    j.key("released");
    j.integer(s.releasedSlot);
    // The bind is waiting on a person, and the sheet says so.
    j.key("approving");
    j.boolean(s.awaitingApproval);
    j.endObject();
}

// The Identify Channel operation, or null with none open. The two bounds (15 s,
// and a refresh inside 3.0 s) travel with it so the page holds no second copy.
// `rejection` is sent whatever the state, so the page need not infer one from a
// timeout.
void identifySheet(JsonOut &j, const SetupSnapshot &s)
{
    j.key("identify");
    if (s.identifyState == ChannelIdentify::State::Idle)
    {
        j.null();
        return;
    }
    j.beginObject();
    j.key("action");
    j.str(controlActionName(s.identifyAction));
    j.key("state");
    j.str(channelIdentifyStateName(s.identifyState));
    j.key("rejection");
    j.str(channelIdentifyRejectionName(s.identifyRejection));
    j.key("aux");
    j.integer(s.identifyAux);
    // The AUX numbers exercised, so an Ambiguous rejection can name them.
    j.key("moved");
    j.beginArray();
    for (uint8_t ch = 0; ch < ChannelIdentify::kMaxAux; ch++)
    {
        if (s.identifyMoved & ((uint32_t)1 << ch))
            j.integer(ch + 1);
    }
    j.endArray();
    j.key("elapsedMs");
    j.unsignedInteger(s.identifyElapsedMs);
    j.key("timeoutMs");
    j.unsignedInteger(ChannelIdentify::kAcquisitionMs);
    j.key("leaseMs");
    j.unsignedInteger(ChannelIdentify::kLeaseMs);
    j.endObject();
}

// A side that is not a test at all travels as null, never as the
// sentinel that makes its comparison vacuous. The geometry says which sentinel
// a side takes; pairing the wrong one here would put four billion microseconds
// on the page.
void threshold(JsonOut &j, uint32_t v)
{
    if (RangeEvaluator::Thresholds::isOpen(v))
        j.null();
    else
        j.unsignedInteger(v);
}

// The Setup monitor, one member per action (Record, Switch Camera, Change
// Mode), keyed by the same spelling the stored `controls` object uses. An
// action with no live control is null, which is a different thing from one
// that is configured and inactive.
//
// The stored geometry (range, AUX number) is not repeated: the page has it on
// `controls` and the set is configured from the same document in the same pass.
// This carries only what the evaluator decides: the thresholds the range
// hysteresis is applying, the latch, and the last event.
void monitorSheet(JsonOut &j, const SetupSnapshot &s)
{
    j.key("monitor");
    j.beginObject();
    for (uint8_t a = 0; a < kControlActions; a++)
    {
        const ControlMonitor &m = s.controls[a];
        j.key(controlActionName((ControlAction)a));
        if (!m.live)
        {
            j.null();
            continue;
        }
        j.beginObject();

        // Enter while enter[0] <= v <= enter[1]; leave below leave[0] or above
        // leave[1]. Two pairs because the page draws two bands.
        j.key("enter");
        j.beginArray();
        threshold(j, m.reading.thresholds.enterFrom);
        threshold(j, m.reading.thresholds.enterTo);
        j.endArray();
        j.key("leave");
        j.beginArray();
        threshold(j, m.reading.thresholds.leaveUnder);
        threshold(j, m.reading.thresholds.leaveOver);
        j.endArray();

        // A three-region Selector's second boundary, in the same two pairs.
        // Present only where the evaluator runs one, so the page learns
        // the boundary count from the machine, not by recomputing the layout.
        if (m.reading.edges > 1)
        {
            j.key("enter2");
            j.beginArray();
            threshold(j, m.reading.thresholds2.enterFrom);
            threshold(j, m.reading.thresholds2.enterTo);
            j.endArray();
            j.key("leave2");
            j.beginArray();
            threshold(j, m.reading.thresholds2.leaveUnder);
            threshold(j, m.reading.thresholds2.leaveOver);
            j.endArray();
        }

        j.key("active");
        j.boolean(m.reading.active);
        // The region the latches hold, low to high: which of a Selector's
        // regions the channel is in, and 0 or 1 for the others.
        j.key("region");
        j.integer(m.reading.region);
        j.key("baselined");
        j.boolean(m.reading.baselined);

        // Null until this control has produced one in this session; the page
        // decides how long a press stays on screen, from the age.
        j.key("event");
        if (!m.haveEvent())
        {
            j.null();
        }
        else
        {
            j.beginObject();
            j.key("kind");
            j.str(controlEventKindName(m.event.kind));
            // Only a Selector names one (ControlEvent's rule).
            if (m.event.kind == ControlEventKind::Region)
            {
                j.key("region");
                j.str(cameraModeName(m.event.region));
            }
            j.key("ageMs");
            j.clock(m.eventAgeMs, s.uptimeMs - m.eventAgeMs);
            // The page's `sent:` or `would send:`: a fact about this event,
            // routed to the camera or only observed. Not derived on the page
            // from the active camera, which can differ: a press in the pass an
            // Identify started was not delivered.
            j.key("sent");
            j.boolean(m.pressSent);
            j.endObject();
        }
        j.endObject();
    }
    j.endObject();
}

// The paired-camera list, in priority order. A row names its model's
// compatibility tier like a candidate row; presence is null while availability
// is not current.
void cameraList(JsonOut &j, const SetupSnapshot &s)
{
    j.key("list");
    j.beginArray();
    for (uint8_t i = 0; i < s.cameraRowCount && i < kCameraSlots; i++)
    {
        const CameraRecord &r = s.cameraRows[i];
        j.beginObject();
        j.key("slot");
        j.integer(r.slot);
        j.key("name");
        j.str(r.cameraName);
        j.key("osdName");
        j.str(r.osdName);
        j.key("model");
        j.str(cameraModelName(r.model));
        j.key("support");
        j.str(cameraSupportName(cameraSupportFor(r.model)));
        // In cameraModeBit()'s layout, the page's MODES order.
        j.key("lacks");
        j.integer(cameraModesLacked(r.model));
        j.key("presence");
        if (s.presenceCurrent)
            j.str(cameraPresenceName(s.cameraPresence[i]));
        else
            j.null();
        j.endObject();
    }
    j.endArray();
}

// The Status tab's Active Camera card, or null with no camera held. The OFFLINE
// collapse and the remaining figure are the OSD's, from the producers its view
// reads: cameraFactsValid() and cameraCapacity().
void activeCamera(JsonOut &j, const SetupSnapshot &s)
{
    j.key("active");
    if (!s.haveActive)
    {
        j.null();
        return;
    }
    const CameraTruth &t = s.truth;
    const CameraCapacity capacity = cameraCapacity(t);
    j.beginObject();
    j.key("slot");
    j.integer(s.active.slot);
    j.key("priority");
    j.integer(s.activePriority);
    j.key("name");
    j.str(s.active.cameraName);
    j.key("osdName");
    j.str(s.active.osdName);
    j.key("model");
    j.str(cameraModelName(s.active.model));
    j.key("support");
    j.str(cameraSupportName(cameraSupportFor(s.active.model)));
    j.key("state");
    j.str(cameraTruthStateName(t.state()));
    j.key("offline");
    j.boolean(!cameraFactsValid(t.state()));
    // Beside the collapse, never inside it: what the radio holds. A camera held
    // but reporting nothing reads Connected here and OFFLINE above.
    j.key("link");
    j.str(cameraLinkStateName(s.activeLink));
    j.key("mode");
    if (t.mode().valid)
        j.str(cameraModeName(t.mode().value));
    else
        j.null();
    tracked(j, "battery", t.batteryPercent());
    j.key("capacity");
    if (capacity.valid)
        j.unsignedInteger(capacity.value);
    else
        j.null();
    j.key("unit");
    if (capacity.valid)
        j.str(cameraCapacityUnitName(capacity.unit));
    else
        j.null();
    tracked(j, "recordingS", t.recordingSeconds());
    j.endObject();
}

// What an unsupported family is told it needs. The families the product has a
// floor for, in fcVariantName()'s spelling, so a supported line names itself; the
// page joins the list in its own language.
void supportedFamilies(JsonOut &j, const FcVersionFloors &floors)
{
    j.key("fcSupported");
    j.beginArray();
    for (uint8_t i = 0; i <= static_cast<uint8_t>(FcVariant::Other); ++i)
    {
        FcVersion floor;
        if (floors.floor(static_cast<FcVariant>(i), floor))
            j.str(fcVariantName(static_cast<FcVariant>(i)));
    }
    j.endArray();
}

void fcLink(JsonOut &j, const SetupSnapshot &s)
{
    j.key("fc");
    j.beginObject();
    j.key("state");
    j.str(fcStateName(s.fc));
    j.key("variant");
    j.str(fcVariantName(s.variant));
    char text[24];
    snprintf(text, sizeof text, "%u.%u.%u", (unsigned)s.version.major, (unsigned)s.version.minor,
             (unsigned)s.version.patch);
    j.key("version");
    j.str(text);
    // An unsupported version is told the version it needs. Empty
    // where the variant has no supported line.
    FcVersion floor;
    const bool haveFloor = s.floors.floor(s.variant, floor);
    if (haveFloor)
    {
        snprintf(text, sizeof text, "%u.%u.%u", (unsigned)floor.major, (unsigned)floor.minor,
                 (unsigned)floor.patch);
    }
    j.key("minVersion");
    j.str(haveFloor ? text : "");
    snprintf(text, sizeof text, "%u.%u", (unsigned)s.apiMajor, (unsigned)s.apiMinor);
    j.key("api");
    j.str(text);
    j.key("osdCapable");
    j.boolean(s.osdCapable);
    // The bridge's own UART rate. Which FC UART it is wired to is not here,
    // because the bridge cannot observe it.
    j.key("baud");
    j.unsignedInteger(s.fcBaud);
    j.endObject();
}

// The values as the FC gave them, their age, and whether they are current. A
// page marks them not current from `current` and never from the age alone --
// the bound is the link's (FcLink).
void rcSample(JsonOut &j, const SetupSnapshot &s)
{
    j.key("rc");
    j.beginObject();
    j.key("current");
    j.boolean(s.rcCurrent);
    j.key("ageMs");
    j.clock(s.sampleAgeMs);
    j.key("values");
    j.beginArray();
    if (s.haveSample)
    {
        for (uint8_t i = 0; i < s.sample.count && i < ControlSample::kMaxChannels; i++)
        {
            j.integer(s.sample.values[i]);
        }
    }
    j.endArray();
    j.endObject();
}

void entryReading(JsonOut &j, const SetupSnapshot &s)
{
    j.key("entry");
    if (s.haveEntry)
    {
        j.beginObject();
        j.key("authority");
        j.str(setupAuthorityName(s.entry.authority));
        j.key("reading");
        j.str(entryReadingName(s.entry.reading));
        j.key("capturedMs");
        j.unsignedInteger(s.entry.capturedMs);
        j.endObject();
    }
    else
    {
        j.null();
    }
}

} // namespace

uint16_t writeSnapshotJson(const SetupSnapshot &s, char *buf, uint16_t cap, uint32_t *digest, uint16_t sections)
{
    const auto wants = [sections](uint16_t section) { return (sections & section) != 0; };
    JsonOut j(buf, cap);
    j.beginObject();

    j.key("uptimeMs");
    j.clock(s.uptimeMs);
    j.key("mode");
    j.str(bridgeModeName(s.mode));
    j.key("substate");
    j.str(setupSubstateName(s.substate));
    j.key("header");
    j.str(headerSummaryName(headerSummaryFor(s.conditions)));

    if (wants(SnapshotSection::Fc))
    {
        fcLink(j, s);
    }

    if (wants(SnapshotSection::Rc))
    {
        rcSample(j, s);
    }

    if (wants(SnapshotSection::Entry))
    {
        entryReading(j, s);
    }
    j.key("controls");
    j.beginObject();
    j.key("modes");
    j.integer(s.bridge.enabledModes);
    for (uint8_t i = 0; i < kControlActions; i++)
    {
        const ControlAction a = (ControlAction)i;
        control(j, controlActionName(a), controlOf(s.bridge, a));
    }
    j.endObject();

    if (wants(SnapshotSection::Identify))
    {
        identifySheet(j, s);
    }
    if (wants(SnapshotSection::Monitor))
    {
        monitorSheet(j, s);
    }

    if (wants(SnapshotSection::FcSupported))
    {
        supportedFamilies(j, s.floors);
    }
    j.key("osdSend");
    j.boolean(s.bridge.osdSend);
    if (wants(SnapshotSection::Osd))
    {
        osdElements(j, "osd", s.osd);
    }

    // The Bridge card's two preferences.
    latched(j, "cameraFunction", s.bridge.cameraFunction, s.cameraFunctionAtBoot);
    latched(j, "lazyStart", s.bridge.lazyStart, s.lazyStartAtBoot);
    // What the lazy start makes of the active camera, beside the
    // preference rather than inside the active camera's object, whose shape
    // the page and its suite hold: "Standby", "Waking", or null.
    j.key("activeLazy");
    const char *lazy = cameraLazyName(s.activeLazy);
    if (lazy != nullptr)
    {
        j.str(lazy);
    }
    else
    {
        j.null();
    }

    if (wants(SnapshotSection::Network))
    {
        j.key("network");
        j.beginObject();
        j.key("ssid");
        j.str(s.bridge.setupSsid);
        // The name in force, which a change on the Config tab does not move until
        // the next Setup entry.
        j.key("raised");
        j.str(s.apSsid);
        j.key("ip");
        j.str(s.ip);
        j.key("apUp");
        j.boolean(s.apUp);
        j.endObject();
    }

    j.key("target");
    j.str(s.target != nullptr ? s.target : "");
    j.key("firmware");
    j.str(s.firmware != nullptr ? s.firmware : "");
    if (wants(SnapshotSection::Update))
    {
        j.key("update");
        update(j, s.update);
    }

    j.key("cameras");
    j.beginObject();
    j.key("paired");
    j.integer(s.pairedCount);
    j.key("bonds");
    j.integer(s.bondCount);
    activeCamera(j, s);
    cameraList(j, s);
    j.endObject();

    pairSheet(j, s);

    // Conditions, not fields. Each names itself, its state, the detail its row
    // defines and the user guidance attached to it; the page shows it where it
    // is relevant and nowhere is a capability field.
    j.key("conditions");
    j.beginArray();
    for (uint8_t i = 0; i < s.conditions.count(); i++)
    {
        const Diagnostics::Active &a = s.conditions.at(i);
        j.beginObject();
        j.key("c");
        j.str(conditionName(a.c));
        j.key("state");
        j.str(capabilityStateName(a.s));
        j.key("detail");
        j.integer(a.detail);
        j.key("guidance");
        j.str(guidanceName(Diagnostics::guidanceFor(a.c)));
        j.endObject();
    }
    j.endArray();

    j.endObject();
    if (digest != nullptr)
    {
        *digest = j.digest();
    }
    return j.ok() ? j.length() : 0;
}

uint16_t writeUpdateJson(const UpdateStatus &u, char *buf, uint16_t cap)
{
    JsonOut j(buf, cap);
    update(j, u);
    return j.ok() ? j.length() : 0;
}
