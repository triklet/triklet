#include "OsdFormatter.h"

namespace
{

// Every token is at most ten characters; the tests walk the table with a
// four-character name to show name, space and token fit.
// The three canonical modes idle as READY; OTH carries NO READY,
// because the bridge is not ready to do anything in a mode it will not operate.
const char *const kModeIdle[] = {"VID READY", "PHO READY", "BST READY", "OTH"};
// state() indexes that table by the enum, so a mode added without a token
// would read off the end.
static_assert(sizeof kModeIdle / sizeof kModeIdle[0] == kCameraModes,
              "every CameraMode needs an element 1 token");
const char *const kWarning[] = {"REC STOP", "CAM ERR", "CARD FULL", "BAT LOW", "CARD LOW"};
const char *const kRejection[] = {"SETUP:ARM", "SETUP:NOFC", "SETUP:LATE"};
const char kOffline[] = "OFFLINE";
const char kStandby[] = "STBY";
const char kWaking[] = "WAKE";
const char kCapture[] = "PHO SHOT";
const char kBurstCapture[] = "BST SHOT";
const char kGesture[] = "SETUP "; // then n/3

// Never writes past cap and always terminates: a grown token table truncates
// rather than overruns.
struct Out
{
    char *p;
    uint8_t cap;
    uint8_t n;

    Out(char *buf, uint8_t c)
        : p(buf), cap(c), n(0) { p[0] = 0; }

    void ch(char c)
    {
        if (n < cap)
        {
            p[n++] = c;
            p[n] = 0;
        }
    }

    void str(const char *s)
    {
        while (*s)
            ch(*s++);
    }

    // Unsigned, no padding, at least one digit.
    void num(uint32_t v)
    {
        char tmp[10];
        uint8_t k = 0;
        do
        {
            tmp[k++] = (char)('0' + v % 10);
            v /= 10;
        } while (v != 0 && k < sizeof tmp);
        while (k > 0)
            ch(tmp[--k]);
    }

    void num2(uint32_t v)
    {
        ch((char)('0' + (v / 10) % 10));
        ch((char)('0' + v % 10));
    }
};

char upper(char c)
{
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

// Whole hours with an H, capped where the field would overflow.
void hours(Out &o, uint32_t h)
{
    if (h > 999)
        h = 999;
    o.num(h);
    o.ch('H');
}

// REC mm:ss under an hour, REC hHmm from then on.
void recording(Out &o, uint32_t seconds)
{
    o.str("REC ");
    if (seconds < 3600)
    {
        o.num2(seconds / 60);
        o.ch(':');
        o.num2(seconds % 60);
        return;
    }
    hours(o, seconds / 3600);
    o.num2((seconds / 60) % 60);
}

// The warning arbitration: the first active warning in the table's order.
bool firstWarning(uint8_t mask, const char *&token)
{
    for (uint8_t i = 0; i < sizeof kWarning / sizeof kWarning[0]; i++)
    {
        if (mask & (1u << i))
        {
            token = kWarning[i];
            return true;
        }
    }
    return false;
}

void name(Out &o, const OsdView &v)
{
    for (uint8_t i = 0; i < kOsdNameChars && v.name[i] != 0; i++)
    {
        o.ch(upper(v.name[i]));
    }
    // A shorter name leaves the remainder blank; no name, no space.
    if (o.n > 0)
        o.ch(' ');
}

// What element 1 carries after the name.
void state(Out &o, const OsdView &v)
{
    // A camera the lazy start holds back has no telemetry, so the truth
    // reads it offline; these say why, and only the bridge can.
    if (v.lazy == CameraLazy::Waking)
    {
        o.str(kWaking);
        return;
    }
    if (v.lazy == CameraLazy::Standby)
    {
        o.str(kStandby);
        return;
    }
    // The OFFLINE collapse, then the warnings: OFFLINE outranks every
    // warning, a warning outranks the state.
    if (v.offline)
    {
        o.str(kOffline);
        return;
    }
    // The capture transient, the one exception to the line above: it
    // outranks a warning for its 1.5 s. The acknowledgement is the pilot's only
    // confirmation that a press landed, and under the plain order a sticky
    // BAT LOW or CARD LOW would hide it for most of a flight. It stays below
    // offline: a camera that went away has no capture to report.
    //
    // One token per photo mode, 1.5 s for both; a burst's width is the camera's
    // setting, not a display width.
    if (v.capturing)
    {
        o.str(v.mode == CameraMode::Burst ? kBurstCapture : kCapture);
        return;
    }
    const char *w = nullptr;
    if (firstWarning(v.warnings, w))
    {
        o.str(w);
        return;
    }
    if (v.recording)
    {
        recording(o, v.recordingSeconds);
        return;
    }
    o.str(kModeIdle[(uint8_t)v.mode]);
}

// Element 2.
void media(Out &m, const OsdView &v)
{
    // No stale media is presented as current.
    if (v.offline || v.lazy == CameraLazy::Standby || v.lazy == CameraLazy::Waking)
    {
        return;
    }

    // A field the camera did not report is omitted, not estimated.
    if (v.batteryValid)
    {
        m.str("BAT ");
        m.num(v.batteryPercent > 100 ? 100 : v.batteryPercent);
        m.ch('%');
    }
    const CameraCapacity &c = v.capacity;
    if (c.valid)
    {
        if (m.n > 0)
            m.ch(' ');
        if (c.unit == CameraCapacityUnit::Minutes)
        {
            // From 1000 minutes, whole hours: a truncation, not an estimate.
            if (c.value < 1000)
            {
                m.num(c.value);
                m.str("MIN");
            }
            else
            {
                hours(m, c.value / 60);
            }
        }
        else
        {
            if (c.value < 10000)
            {
                m.num(c.value);
                m.str("PH");
            }
            else
            {
                uint32_t k = c.value / 1000;
                if (k > 99)
                    k = 99;
                m.num(k);
                m.str("KPH");
            }
        }
    }
}

} // namespace

OsdView::OsdView()
    : name(), offline(false), lazy(CameraLazy::None), mode(CameraMode::Video), recording(false),
      capturing(false), recordingSeconds(0), warnings(0), batteryValid(false), batteryPercent(0),
      capacity()
{
}

void osdFormat(const OsdView &v, OsdElements &out)
{
    Out o(out.status, kOsdElementChars);
    name(o, v);
    state(o, v);

    Out m(out.media, kOsdElementChars);
    media(m, v);
}

// The bridge's texts, so no camera name and
// element 2 is blank.
void osdFormatSetupRejection(OsdSetupRejection r, OsdElements &out)
{
    Out o(out.status, kOsdElementChars);
    o.str(kRejection[(uint8_t)r]);
    out.media[0] = 0;
}

void osdFormatGestureProgress(uint8_t pumps, OsdElements &out)
{
    Out o(out.status, kOsdElementChars);
    o.str(kGesture);
    o.num(pumps > 9 ? 9 : pumps);
    o.str("/3");
    out.media[0] = 0;
}
