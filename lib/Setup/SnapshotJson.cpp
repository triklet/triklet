#include "SnapshotJson.h"

#include <stdio.h>

#include "CameraProfile.h"
#include "ControlCatalogue.h"
#include "JsonOut.h"
#include "SetupRequest.h"

namespace
{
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

template <typename T>
void tracked(JsonOut &j, const char *name, const Tracked<T> &t)
{
    j.key(name);
    if (t.valid)
        j.unsignedInteger(t.value);
    else
        j.null();
}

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
    j.key("approving");
    j.boolean(s.awaitingApproval);
    j.endObject();
}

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

void threshold(JsonOut &j, uint32_t v)
{
    if (RangeEvaluator::Thresholds::isOpen(v))
        j.null();
    else
        j.unsignedInteger(v);
}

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
        j.key("region");
        j.integer(m.reading.region);
        j.key("baselined");
        j.boolean(m.reading.baselined);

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
            if (m.event.kind == ControlEventKind::Region)
            {
                j.key("region");
                j.str(cameraModeName(m.event.region));
            }
            j.key("ageMs");
            j.clock(m.eventAgeMs, s.uptimeMs - m.eventAgeMs);
            j.key("sent");
            j.boolean(m.pressSent);
            j.endObject();
        }
        j.endObject();
    }
    j.endObject();
}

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
    j.key("baud");
    j.unsignedInteger(s.fcBaud);
    j.endObject();
}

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

void render(JsonOut &j, const SetupSnapshot &s, uint16_t sections)
{
    const auto wants = [&j, sections](uint16_t section) { return !j.past() && (sections & section) != 0; };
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
    if (j.past())
    {
        return;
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

    latched(j, "cameraFunction", s.bridge.cameraFunction, s.cameraFunctionAtBoot);
    latched(j, "lazyStart", s.bridge.lazyStart, s.lazyStartAtBoot);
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
    if (j.past())
    {
        return;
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
    if (j.past())
    {
        return;
    }

    pairSheet(j, s);
    if (j.past())
    {
        return;
    }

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
}

} // namespace

uint16_t measureSnapshotJson(const SetupSnapshot &s, uint16_t sections, uint32_t &digest)
{
    JsonOut j = JsonOut::measure();
    render(j, s, sections);
    digest = j.digest();
    return j.ok() ? j.length() : 0;
}

uint16_t snapshotJsonWindow(const SetupSnapshot &s, uint16_t sections, uint16_t from, char *out, uint16_t cap)
{
    JsonOut j = JsonOut::window(out, cap, from);
    render(j, s, sections);
    return j.ok() && j.length() > from ? (uint16_t)(j.length() - from) : 0;
}

uint16_t writeSnapshotJson(const SetupSnapshot &s, char *buf, uint16_t cap, uint32_t *digest, uint16_t sections)
{
    JsonOut j(buf, cap);
    render(j, s, sections);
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
