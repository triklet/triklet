#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "ChannelIdentify.h"
#include "ConfigDefaults.h"
#include "ConfigRuntime.h"
#include "ControlPolicy.h"
#include "ControlSample.h"
#include "DiagDerive.h"
#include "Diagnostics.h"
#include "FcLink.h"
#include "MspClient.h"
#include "MspPayloads.h"
#include "MspCodec.h"
#include "MemoryBlobStore.h"
#include "OsdWriter.h"
#include "Qualification.h"
#include "SetupEntry.h"
#include "SetupRequest.h"
#include "SetupSnapshot.h"
#include "SnapshotGather.h"
#include "SitlStimulus.h"
#include "ScriptedKeyStore.h"
#include "SnapshotJson.h"
#include "StoreSeed.h"
#include "StickGesture.h"
#include "TcpMspPort.h"
#include "msp_ids.h"

namespace
{
const uint32_t kSitlDeadlineMs = 3000;

const uint32_t kDefaultSeconds = 60;

const uint32_t kArmSettleMs = 15000;

const uint32_t kArmObserveMs = 3000;

uint32_t hostMillis()
{
    static const auto t0 = std::chrono::steady_clock::now();
    const auto dt = std::chrono::steady_clock::now() - t0;
    return (uint32_t)std::chrono::duration_cast<std::chrono::milliseconds>(dt).count();
}

void yieldMs(uint32_t ms)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

std::string fmt(const char *f, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, f);
    vsnprintf(buf, sizeof(buf), f, ap);
    va_end(ap);
    return buf;
}

const char *variantName(FcVariant v)
{
    switch (v)
    {
    case FcVariant::Unknown:
        return "unknown";
    case FcVariant::Betaflight:
        return "BTFL";
    case FcVariant::Inav:
        return "INAV";
    case FcVariant::Other:
        return "other";
    }
    return "?";
}

class WirePolicy
{
public:
    WirePolicy()
        : violations_(0), sawSetRawRc_(false)
    {
        for (uint8_t i = 0; i < kMspReadCount; i++)
        {
            if (kMspReads[i].allowlisted)
            {
                allowed_.insert(kMspReads[i].id);
            }
        }
        allowed_.insert(MSP2_SET_TEXT);
        allowed_.insert(MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS);
    }

    uint16_t inspect(const uint8_t *d, uint8_t len)
    {
        if (len < 6 || d[0] != '$' || d[1] != 'X' || d[2] != '<')
        {
            return 0;
        }
        const uint16_t cmd = (uint16_t)(d[4] | ((uint16_t)d[5] << 8));
        observed_.insert(cmd);
        if (cmd == 200)
        {
            sawSetRawRc_ = true;
        }
        if (allowed_.find(cmd) == allowed_.end())
        {
            violations_++;
            offending_.push_back(cmd);
        }
        return cmd;
    }

    uint32_t violations() const { return violations_; }
    bool sawSetRawRc() const { return sawSetRawRc_; }

    const std::vector<uint16_t> &offending() const { return offending_; }
    const std::set<uint16_t> &observed() const { return observed_; }

private:
    std::set<uint16_t> allowed_;
    std::set<uint16_t> observed_;
    std::vector<uint16_t> offending_;
    uint32_t violations_;
    bool sawSetRawRc_;
};

enum class SubtestVerdict : uint8_t
{
    Passed,
    Rejected,
    NotApplicable,
    Limited,
};

struct Subtest
{
    std::string name;
    SubtestVerdict verdict;
    std::string detail;
};

std::vector<Subtest> gResults;

void push(const char *name, SubtestVerdict v, const std::string &detail, const char *label)
{
    Subtest s;
    s.name = name;
    s.verdict = v;
    s.detail = detail;
    gResults.push_back(s);
    printf("   %-28s %-9s %s\n", name, label, detail.c_str());
}

void record(const char *name, bool passed, const std::string &detail)
{
    push(name, passed ? SubtestVerdict::Passed : SubtestVerdict::Rejected, detail, passed ? "PASS" : "REJECTED");
}

void notApplicable(const char *name, const std::string &why)
{
    push(name, SubtestVerdict::NotApplicable, why, "n/a");
}

void notExercised(const char *name, const std::string &why)
{
    push(name, SubtestVerdict::Limited, why, "NOT RUN");
}

TcpMspPort gTcp;
WirePolicy gPolicy;

struct WireEvent
{
    uint32_t pump;
    uint16_t cmd;
};
uint32_t gPump = 0;
bool gWireLogOn = false;
std::vector<WireEvent> gWireLog;

struct Rig
{
    MspClient msp;
    BetaflightControlPoll bfPoll;
    InavControlPoll inavPoll;
    FcLink link;
    OsdWriter osd;
    SitlStimulus &rc;

    explicit Rig(SitlStimulus &stim)
        : msp(kSitlDeadlineMs), bfPoll(msp, kFcPollPeriodMs), inavPoll(msp, kFcPollPeriodMs),
          link(msp, kFcPollPeriodMs, kStandaloneFcFloors, bfPoll, inavPoll), osd(link), rc(stim)
    {
    }

    bool pump(uint32_t now)
    {
        if (!rc.pump(now))
        {
            return false;
        }
        gPump++;
        link.update(now);
        if (link.takeSample(last))
        {
            haveSample = true;
            fresh = true;
            samples++;
            page.noteSample(last, now);
        }
        if (showPending && !msp.outstanding())
        {
            osd.show(shown);
            showPending = false;
            shownInPump = gPump;
        }
        osd.update();
        return true;
    }

    void show(const OsdElements &e)
    {
        shown = e;
        showPending = true;
    }

    bool takeFresh(ControlSample &out)
    {
        if (!fresh)
        {
            return false;
        }
        out = last;
        fresh = false;
        return true;
    }

    OsdElements shown = {};
    bool showPending = false;
    uint32_t shownInPump = 0;

    ControlSample last;
    bool haveSample = false;
    bool fresh = false;
    uint32_t samples = 0;

    SnapshotGatherer page;
};

template <typename Pred>
bool runUntil(Rig &rig, uint32_t budgetMs, Pred pred)
{
    const uint32_t start = hostMillis();
    for (;;)
    {
        const uint32_t now = hostMillis();
        if (!rig.pump(now))
        {
            return false;
        }
        if (pred())
        {
            return true;
        }
        if (now - start > budgetMs)
        {
            return false;
        }
        yieldMs(2);
    }
}

bool takeArmedReadingWithin(Rig &rig, uint32_t budgetMs, ArmedReading &out)
{
    rig.link.requestArmedReading(hostMillis() + 2000);
    return runUntil(rig, budgetMs, [&] { return rig.link.takeArmedReading(out); });
}

const uint32_t kInavArmingSensorsCalibrating = 1UL << 9;
const uint32_t kInavArmingAccNotCalibrated = 1UL << 13;

const uint32_t kInavSensorProvisioningBits =
    kInavArmingSensorsCalibrating | kInavArmingAccNotCalibrated;

const uint32_t kInavDerivedArmingBits = 1UL << 14;

struct InavArmingBit
{
    uint32_t mask;
    const char *name;
};

const InavArmingBit kInavArmingBits[] = {
    {1UL << 6, "GEOZONE"},
    {1UL << 7, "FAILSAFE_SYSTEM"},
    {1UL << 8, "NOT_LEVEL"},
    {1UL << 9, "SENSORS_CALIBRATING"},
    {1UL << 10, "SYSTEM_OVERLOADED"},
    {1UL << 11, "NAVIGATION_UNSAFE"},
    {1UL << 12, "COMPASS_NOT_CALIBRATED"},
    {1UL << 13, "ACCELEROMETER_NOT_CALIBRATED"},
    {1UL << 14, "ARM_SWITCH"},
    {1UL << 15, "HARDWARE_FAILURE"},
    {1UL << 16, "BOXFAILSAFE"},
    {1UL << 18, "RC_LINK"},
    {1UL << 19, "THROTTLE"},
    {1UL << 20, "CLI"},
    {1UL << 21, "CMS_MENU"},
    {1UL << 22, "OSD_MENU"},
    {1UL << 23, "ROLLPITCH_NOT_CENTERED"},
    {1UL << 24, "SERVO_AUTOTRIM"},
    {1UL << 25, "OOM"},
    {1UL << 26, "INVALID_SETTING"},
    {1UL << 27, "PWM_OUTPUT_ERROR"},
    {1UL << 28, "NO_PREARM"},
    {1UL << 29, "DSHOT_BEEPER"},
    {1UL << 30, "LANDING_DETECTED"},
};

const uint32_t kBfArmingCalibrating = 1UL << 12;
const uint32_t kBfArmingAccCalibration = 1UL << 23;

const uint32_t kBfArmingAngle = 1UL << 8;

const uint32_t kBfSensorProvisioningBits =
    kBfArmingCalibrating | kBfArmingAccCalibration | kBfArmingAngle;

const uint32_t kBfDerivedArmingBits = 1UL << 28;

const InavArmingBit kBfArmingBits[] = {
    {1UL << 0, "NO_GYRO"},
    {1UL << 1, "FAILSAFE"},
    {1UL << 2, "RX_FAILSAFE"},
    {1UL << 3, "NOT_DISARMED"},
    {1UL << 4, "BOXFAILSAFE"},
    {1UL << 5, "RUNAWAY_TAKEOFF"},
    {1UL << 6, "CRASH_DETECTED"},
    {1UL << 7, "THROTTLE"},
    {1UL << 8, "ANGLE"},
    {1UL << 9, "BOOT_GRACE_TIME"},
    {1UL << 10, "NOPREARM"},
    {1UL << 11, "LOAD"},
    {1UL << 12, "CALIBRATING"},
    {1UL << 13, "CLI"},
    {1UL << 14, "CMS_MENU"},
    {1UL << 15, "BST"},
    {1UL << 16, "MSP"},
    {1UL << 17, "PARALYZE"},
    {1UL << 18, "GPS"},
    {1UL << 19, "RESC"},
    {1UL << 20, "DSHOT_TELEM"},
    {1UL << 21, "REBOOT_REQUIRED"},
    {1UL << 22, "DSHOT_BITBANG"},
    {1UL << 23, "ACC_CALIBRATION"},
    {1UL << 24, "MOTOR_PROTOCOL"},
    {1UL << 25, "CRASHFLIP"},
    {1UL << 26, "ALTHOLD"},
    {1UL << 27, "POSHOLD"},
    {1UL << 28, "ARM_SWITCH"},
};

std::string armingNames(uint32_t word, bool isInav)
{
    const InavArmingBit *bits = isInav ? kInavArmingBits : kBfArmingBits;
    const size_t count = isInav ? sizeof(kInavArmingBits) / sizeof(kInavArmingBits[0])
                                : sizeof(kBfArmingBits) / sizeof(kBfArmingBits[0]);
    std::string out;
    for (size_t i = 0; i < count; i++)
    {
        if (word & bits[i].mask)
        {
            out += (out.empty() ? "" : " ");
            out += bits[i].name;
        }
    }
    return out.empty() ? std::string("none") : out;
}

static const char *const kBfSensorBits[] = {
    "ACC", "BARO", "MAG", "GPS", "RANGEFINDER", "GYRO", "OPTICALFLOW"};
static const uint8_t kBfSensorBitCount = 7;
static const uint8_t kBfStatusSensorOffset = 4;
static const uint16_t kBfSensorAcc = 1u << 0;

std::string sensorNames(uint16_t mask)
{
    if (mask == 0)
    {
        return "none";
    }
    std::string out;
    for (uint8_t i = 0; i < kBfSensorBitCount; i++)
    {
        if ((mask & (uint16_t)(1u << i)) != 0)
        {
            out += out.empty() ? "" : " ";
            out += kBfSensorBits[i];
        }
    }
    return out;
}

static const uint8_t kBfFlagCountMirror = 15;

uint32_t u32leAt(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

struct StatusSample
{
    uint32_t atMs;
    bool read;
    uint32_t word;
    bool haveSensors;
    uint16_t sensors;

    bool haveReply;
    uint8_t len;
    bool haveSites;
    uint8_t extra;
    uint16_t flagsAt;
    bool haveMirror;
    uint32_t mirrorWord;
};

bool statusSample(Rig &rig, bool isInav, StatusSample &out)
{
    out.atMs = hostMillis();
    out.read = false;
    out.word = 0;
    out.haveSensors = false;
    out.sensors = 0;
    out.haveReply = false;
    out.len = 0;
    out.haveSites = false;
    out.extra = 0;
    out.flagsAt = 0;
    out.haveMirror = false;
    out.mirrorWord = 0;
    const uint16_t cmd = isInav ? MSP2_INAV_STATUS : MSP_STATUS;

    const uint32_t deadline = hostMillis() + 5000;
    bool sent = false;
    while (!sent && (int32_t)(hostMillis() - deadline) < 0)
    {
        const uint32_t now = hostMillis();
        if (!rig.msp.outstanding() && rig.msp.msUntilMayRequest(now) == 0)
        {
            sent = rig.msp.request(cmd, now);
        }
        if (!sent)
        {
            rig.pump(hostMillis());
            yieldMs(2);
        }
    }
    if (!sent)
    {
        return false;
    }

    const uint32_t started = hostMillis();
    for (;;)
    {
        const uint32_t now = hostMillis();
        rig.msp.update(now);
        const MspClient::Reply r = rig.msp.take();
        if (r.outcome == MspClient::Outcome::Answered)
        {
            out.atMs = hostMillis();
            out.haveReply = true;
            out.len = r.len;
            if (isInav)
            {
                InavStatus s;
                if (mspDecodeInavStatus(r.payload, r.len, s))
                {
                    out.read = true;
                    out.word = s.armingFlags;
                }
                return out.read;
            }
            if (r.len > kBfFlagCountMirror)
            {
                out.haveSites = true;
                out.extra = r.payload[kBfFlagCountMirror];
                out.flagsAt = (uint16_t)(kBfFlagCountMirror + 1 + out.extra + 1);
                if ((uint16_t)r.len >= (uint16_t)(out.flagsAt + 4))
                {
                    out.haveMirror = true;
                    out.mirrorWord = u32leAt(r.payload + out.flagsAt);
                }
            }

            BfStatus b;
            if (mspDecodeBfStatus(r.payload, r.len, b))
            {
                out.read = true;
                out.word = b.armingDisableFlags;

                if (r.len >= (uint8_t)(kBfStatusSensorOffset + 2))
                {
                    out.haveSensors = true;
                    out.sensors =
                        (uint16_t)((uint16_t)r.payload[kBfStatusSensorOffset] |
                                   ((uint16_t)r.payload[kBfStatusSensorOffset + 1] << 8));
                }
            }
            return out.read;
        }
        if (r.outcome != MspClient::Outcome::None || now - started > kSitlDeadlineMs + 1000)
        {
            return false;
        }
        yieldMs(2);
    }
}

uint32_t armingWord(Rig &rig, bool isInav, bool &ok)
{
    StatusSample s;
    (void)statusSample(rig, isInav, s);
    ok = s.read;
    return s.read ? s.word : 0;
}

void printArmingProbe(const std::vector<StatusSample> &probe, bool isInav,
                      uint32_t tProcess, uint32_t rcFirstMs)
{
    printf("\n== arming diagnostic (probe) -- decides nothing\n");
    printf("   %u sample(s) across the %lu ms settle window.\n",
           (unsigned)probe.size(), (unsigned long)kArmSettleMs);
    printf("   Baselines this harness HAS: process start, and the first RC frame.\n");
    printf("   Simulator start is NOT one -- the FC is launched and settled before\n");
    printf("   this program runs, so no time here is relative to FC boot.\n");
    printf("   Decode sites are printed too: `len` is the reply's own length and\n");
    printf("   `flagsAt` is the offset the SHIPPED decoder read the word from. A\n");
    printf("   word with no reply length beside it is an assumption about the FC.\n");
    printf("   %-3s %-11s %-9s %-12s %-4s %-5s %-7s %s\n", "#", "t+proc(ms)", "t+rc(ms)",
           "word", "len", "extra", "flagsAt", "sensors");

    bool anyRead = false, varies = false, accEverClear = false, anySensors = false;
    bool anySites = false, mirrorDisagreed = false;
    uint32_t firstWord = 0;
    for (size_t i = 0; i < probe.size(); i++)
    {
        const StatusSample &s = probe[i];
        const std::string rcCol =
            rcFirstMs != 0 ? fmt("%lu", (unsigned long)(s.atMs - rcFirstMs)) : std::string("-");
        const std::string lenCol =
            s.haveReply ? fmt("%u", (unsigned)s.len) : std::string("-");
        const std::string extraCol =
            s.haveSites ? fmt("%u", (unsigned)s.extra) : std::string("-");
        const std::string atCol =
            s.haveSites ? fmt("%u", (unsigned)s.flagsAt) : std::string("-");
        if (s.haveSites)
        {
            anySites = true;
        }
        if (s.read && s.haveMirror && s.mirrorWord != s.word)
        {
            mirrorDisagreed = true;
        }

        if (!s.read)
        {
            printf("   %-3u %-11lu %-9s %-12s %-4s %-5s %-7s %s\n", (unsigned)(i + 1),
                   (unsigned long)(s.atMs - tProcess), rcCol.c_str(), "NOT READ",
                   lenCol.c_str(), extraCol.c_str(), atCol.c_str(),
                   s.haveReply ? "a reply arrived; the shipped decoder rejected it"
                               : "the FC was not asked, or answered nothing at all");
            continue;
        }
        if (!anyRead)
        {
            firstWord = s.word;
            anyRead = true;
        }
        else if (s.word != firstWord)
        {
            varies = true;
        }

        std::string sens = "n/a -- MSP2_INAV_STATUS carries no sensor word";
        if (s.haveSensors)
        {
            anySensors = true;
            sens = fmt("0x%04x (%s)", (unsigned)s.sensors, sensorNames(s.sensors).c_str());
            if ((s.sensors & kBfSensorAcc) == 0)
            {
                accEverClear = true;
            }
        }
        printf("   %-3u %-11lu %-9s 0x%08lx   %-4s %-5s %-7s %s\n", (unsigned)(i + 1),
               (unsigned long)(s.atMs - tProcess), rcCol.c_str(), (unsigned long)s.word,
               lenCol.c_str(), extraCol.c_str(), atCol.c_str(), sens.c_str());
    }

    if (!anyRead)
    {
        printf("   NO sample was read, so this series says nothing about the FC.\n");
        return;
    }
    printf("   the word %s across the series.\n", varies ? "CHANGED" : "held steady");
    if (!isInav && anySites)
    {
        printf("   decode sites: this file's mirror of the shipped offset %s.\n",
               mirrorDisagreed ? "DISAGREES with the decoded word -- the column is untrustworthy"
                               : "agrees with the decoded word");
    }
    if (!isInav && anySensors)
    {
        printf("   hypothesis 1: SENSOR_ACC was %s in these samples.\n",
               accEverClear ? "CLEAR at least once" : "SET throughout");
    }
}

bool phaseIdentification(Rig &rig, const char *wantVariant, uint8_t wa, uint8_t wb, uint8_t wc)
{
    printf("\n== A: identification\n");

    const bool settled = runUntil(rig, 20000, [&] { return rig.link.state() != FcState::Identifying; });
    if (!settled)
    {
        record("identify.settles", false, "still Identifying after 20 s");
        return false;
    }

    const FcState st = rig.link.state();
    const FcVariant va = rig.link.variant();
    const FcVersion v = rig.link.version();

    const bool supported = st == FcState::Supported;
    record("identify.supported", supported,
           fmt("state %s, %s %u.%u.%u, API %u.%u", fcStateName(st), variantName(va), v.major, v.minor,
               v.patch, rig.link.apiMajor(), rig.link.apiMinor()));

    const bool variantOk = strcmp(variantName(va), wantVariant) == 0;
    record("identify.variant", variantOk, fmt("expected %s, decoded %s", wantVariant, variantName(va)));

    const bool tripleOk = v.major == wa && v.minor == wb && v.patch == wc;
    record("identify.triple", tripleOk,
           fmt("expected %u.%u.%u, decoded %u.%u.%u", wa, wb, wc, v.major, v.minor, v.patch));

    return supported && variantOk && tripleOk;
}

bool phaseQualification(Rig &rig, bool isInav, unsigned probeSamples, uint32_t tProcess)
{
    printf("\n== B: qualification and arming\n");

    const bool qual = runUntil(rig, 20000, [&] { return rig.link.qualified(); });
    record("qualify.reached", qual,
           qual ? fmt("qualified; camera control %s",
                      rig.link.cameraControlPermitted() ? "permitted" : "suppressed")
                : "never qualified within 20 s");
    if (!qual)
    {
        return false;
    }

    rig.rc.armSwitch(false);
    ArmedReading r = ArmedReading::Unknown;
    const bool gotLow = takeArmedReadingWithin(rig, 6000, r);
    const bool disarmed = gotLow && r == ArmedReading::Disarmed;
    record("arm.disarmed", disarmed,
           gotLow ? fmt("reading %d", (int)r) : "no reading returned within 6 s");
    if (!disarmed)
    {
        return false;
    }

    rig.rc.armSwitch(true);
    const uint32_t started = hostMillis();
    bool armed = false;
    std::vector<StatusSample> probe;
    while (hostMillis() - started < kArmSettleMs && !armed)
    {
        ArmedReading a = ArmedReading::Unknown;
        if (takeArmedReadingWithin(rig, kArmObserveMs, a))
        {
            armed = (a == ArmedReading::Armed);
        }

        if (probe.size() < (size_t)probeSamples)
        {
            StatusSample ps;
            (void)statusSample(rig, isInav, ps);
            probe.push_back(ps);
        }
    }

    if (armed)
    {
        record("arm.armed", true, fmt("armed after %lu ms", (unsigned long)(hostMillis() - started)));
    }
    else
    {
        bool readOk = false;
        const uint32_t word = armingWord(rig, isInav, readOk);
        const uint32_t derived = isInav ? kInavDerivedArmingBits : kBfDerivedArmingBits;
        const uint32_t real = word & ~derived;
        const uint32_t rest =
            real & ~(isInav ? kInavSensorProvisioningBits : kBfSensorProvisioningBits);

        const bool requestRegistered = (word & derived) != 0;

        if (!readOk)
        {
            record("arm.armed", false,
                   fmt("did not arm within %lu ms, AND the arming-disable word could not be "
                       "read -- so WHY it refused is unknown. This is a harness failure, not "
                       "a finding about the flight controller.",
                       (unsigned long)kArmSettleMs));
        }
        else if (real != 0 && !requestRegistered)
        {
            notExercised("arm.armed",
                         fmt("the arm request never registered -- blockers 0x%08lx (%s) stand, "
                             "but the derived ARM_SWITCH bit is CLEAR, which both firmwares set "
                             "whenever arming is disabled and the arm box is active. AUX1 was "
                             "raised before this read, so the arm box never went active: the "
                             "transition was never put to the flight controller. This is a "
                             "limitation of the harness's stimulus, NOT a refusal by the FC.",
                             (unsigned long)word, armingNames(word, isInav).c_str()));
        }
        else if (real != 0 && rest == 0)
        {
            notExercised("arm.armed",
                         fmt("SITL environment limitation -- blockers 0x%08lx (%s) with RC "
                             "flowing and no CLI open; configurator-only SITL cannot furnish "
                             "the sensor state the arming state machine requires, and clearing "
                             "it needs an accelerometer-calibration command this bridge is "
                             "forbidden to send or a flight simulator feed (out of "
                             "scope)",
                             (unsigned long)word, armingNames(word, isInav).c_str()));
        }
        else
        {
            record("arm.armed", false,
                   fmt("did not arm within %lu ms; blockers 0x%08lx (%s). The harness never "
                       "clears an arming guard.",
                       (unsigned long)kArmSettleMs, (unsigned long)word,
                       word ? armingNames(word, isInav).c_str() : "none reported"));
        }
    }

    if (probeSamples > 0)
    {
        printArmingProbe(probe, isInav, tProcess, rig.rc.firstFrameMs());
    }

    rig.rc.armSwitch(false);
    ArmedReading back = ArmedReading::Unknown;
    const bool gotBack = takeArmedReadingWithin(rig, 6000, back);
    record("arm.disarmed.again", gotBack && back == ArmedReading::Disarmed,
           gotBack ? fmt("reading %d", (int)back) : "no reading returned within 6 s");

    return true;
}

template <typename Fn>
uint32_t feedFor(Rig &rig, uint32_t ms, Fn fn)
{
    const uint32_t start = hostMillis();
    uint32_t fed = 0;
    while (hostMillis() - start < ms)
    {
        const uint32_t now = hostMillis();
        if (!rig.pump(now))
        {
            break;
        }
        ControlSample s;
        if (rig.takeFresh(s))
        {
            fn(s, now);
            fed++;
        }
        yieldMs(2);
    }
    return fed;
}

uint32_t feedFor(Rig &rig, uint32_t ms)
{
    return feedFor(rig, ms, [](const ControlSample &, uint32_t) {});
}

void sticksAtRest(Rig &rig)
{
    rig.rc.set(SitlStimulus::kRoll, SitlStimulus::kCentre);
    rig.rc.set(SitlStimulus::kPitch, SitlStimulus::kCentre);
    rig.rc.set(SitlStimulus::kYaw, SitlStimulus::kCentre);
    rig.rc.set(SitlStimulus::kThrottle, SitlStimulus::kThrottleLow);
}

bool phaseControl(Rig &rig)
{
    printf("\n== D: lib/Controls' control machines, fed by the FC's own RC stream\n");
    bool all = true;

    const uint16_t kRollProbe = 1300;
    const uint16_t kPitchProbe = 1400;
    const uint16_t kYawProbe = 1600;
    const uint16_t kThrottleProbe = 1100;
    rig.rc.set(SitlStimulus::kRoll, kRollProbe);
    rig.rc.set(SitlStimulus::kPitch, kPitchProbe);
    rig.rc.set(SitlStimulus::kYaw, kYawProbe);
    rig.rc.set(SitlStimulus::kThrottle, kThrottleProbe);
    rig.rc.set(SitlStimulus::kAux1, SitlStimulus::kSwitchLow);
    rig.rc.set(SitlStimulus::kAux2, SitlStimulus::kSwitchLow);
    rig.rc.set(SitlStimulus::kAux3, SitlStimulus::kSwitchLow);

    ControlSample mapped;
    bool haveMapped = false;
    (void)feedFor(rig, 2000, [&](const ControlSample &s, uint32_t) {
        if (s.valid && s.count >= 4)
        {
            mapped = s;
            haveMapped = true;
        }
    });

    if (!haveMapped)
    {
        notExercised("control.channelmap",
                     "no valid ControlSample carrying four stick channels arrived, so the two "
                     "frames could not be compared and nothing below could be trusted");
        notExercised("control.policy.press", "not run: no ControlSample stream");
        notExercised("control.gesture", "not run: no ControlSample stream");
        notExercised("control.identify", "not run: no ControlSample stream");
        return false;
    }

    const bool mapOk = mapped.values[0] == kRollProbe && mapped.values[1] == kPitchProbe &&
                       mapped.values[2] == kYawProbe && mapped.values[3] == kThrottleProbe;
    record("control.channelmap", mapOk,
           fmt("wrote raw A/E/T/R %u/%u/%u/%u; MSP_RC reported [0..3] %u/%u/%u/%u, count %u "
               "(ROLL PITCH YAW THROTTLE, so %u/%u/%u/%u)",
               kRollProbe, kPitchProbe, kThrottleProbe, kYawProbe,
               mapped.values[0], mapped.values[1], mapped.values[2], mapped.values[3],
               mapped.count,
               kRollProbe, kPitchProbe, kYawProbe, kThrottleProbe));
    all = mapOk && all;
    if (!mapOk)
    {
        notExercised("control.policy.press",
                     "not run: MSP_RC's channel order is not ROLL PITCH YAW THROTTLE");
        notExercised("control.gesture",
                     "not run: MSP_RC's channel order is not ROLL PITCH YAW THROTTLE");
        notExercised("control.identify",
                     "not run: MSP_RC's channel order is not ROLL PITCH YAW THROTTLE");
        return false;
    }

    sticksAtRest(rig);

    ControlPolicy::Config cfg;
    cfg.aux = 2;
    cfg.range = {1700, 2100};
    ControlPolicy policy(cfg);

    uint32_t presses = 0;
    const uint32_t restFed = feedFor(rig, 1500, [&](const ControlSample &s, uint32_t now) {
        if (policy.update(s, now).kind == ControlEventKind::Press)
            presses++;
    });
    const bool quietAtRest = presses == 0;
    const bool activeAtRest = policy.active();

    rig.rc.set(SitlStimulus::kAux2, 1900);
    const uint32_t highFed = feedFor(rig, 1500, [&](const ControlSample &s, uint32_t now) {
        if (policy.update(s, now).kind == ControlEventKind::Press)
            presses++;
    });

    const bool pressOk = quietAtRest && presses == 1 && restFed > 0 && highFed > 0;
    record("control.policy.press", pressOk,
           fmt("AUX2 at %u then 1900 against range 1700-2100: %lu press(es) over %lu rest and "
               "%lu raised samples; latch was %s at rest (expected exactly one press, "
               "and none while out of range)",
               SitlStimulus::kSwitchLow, (unsigned long)presses, (unsigned long)restFed,
               (unsigned long)highFed, activeAtRest ? "ACTIVE" : "inactive"));
    all = pressOk && all;

    rig.rc.set(SitlStimulus::kAux2, SitlStimulus::kSwitchLow);

    StickGesture gesture;
    sticksAtRest(rig);
    uint32_t gestureFed = feedFor(rig, 900, [&](const ControlSample &s, uint32_t now) {
        gesture.sample(s, now);
    });

    const uint32_t kDwellHoldMs = 500;
    const uint32_t kDwellCeilingMs = 850;
    const uint8_t kDwellMinSamples = 3;

    uint32_t worstSeenDwell = 0;
    uint32_t leastSeenDwell = 0xFFFFFFFFul;
    uint8_t leanestDwell = 0xFF;
    bool dwellsUsable = true;

    for (uint8_t pumpIndex = 0; pumpIndex < StickGesture::kPumps; pumpIndex++)
    {
        for (uint8_t half = 0; half < 2; half++)
        {
            rig.rc.set(SitlStimulus::kPitch,
                       half == 0 ? (uint16_t)1100 : SitlStimulus::kCentre);

            uint32_t firstAt = 0, lastAt = 0;
            uint8_t inDwell = 0;
            const uint32_t began = hostMillis();
            while (hostMillis() - began < kDwellCeilingMs)
            {
                const uint32_t now = hostMillis();
                if (!rig.pump(now))
                {
                    break;
                }
                ControlSample s;
                if (rig.takeFresh(s))
                {
                    gesture.sample(s, now);
                    if (inDwell == 0)
                        firstAt = now;
                    lastAt = now;
                    inDwell++;
                    gestureFed++;
                }
                if (inDwell >= kDwellMinSamples && hostMillis() - began >= kDwellHoldMs)
                {
                    break;
                }
                yieldMs(2);
            }

            const uint32_t seen = inDwell >= 2 ? lastAt - firstAt : 0;
            if (seen > worstSeenDwell)
                worstSeenDwell = seen;
            if (seen < leastSeenDwell)
                leastSeenDwell = seen;
            if (inDwell < leanestDwell)
                leanestDwell = inDwell;
            if (inDwell < 2 || seen > StickGesture::kDwellMaxMs)
            {
                dwellsUsable = false;
            }
        }
    }

    bool recognised = gesture.takeRecognised();
    if (!recognised)
    {
        (void)feedFor(rig, 600, [&](const ControlSample &s, uint32_t now) {
            gesture.sample(s, now);
            gestureFed++;
        });
        recognised = gesture.takeRecognised();
    }

    if (recognised)
    {
        record("control.gesture", true,
               fmt("three pitch-low pumps over %lu samples; dwells as the recogniser saw "
                   "them %lu-%lu ms between first and last sample, leanest %u samples "
                   "(a FLOOR on the dwell it judged, which is now - since_ on the arriving "
                   "sample, so a span just under the gesture's %lu ms minimum is expected and "
                   "not a bracket violation; the %lu ms ceiling is what this run bounds): "
                   "RECOGNISED",
                   (unsigned long)gestureFed, (unsigned long)leastSeenDwell,
                   (unsigned long)worstSeenDwell, leanestDwell,
                   (unsigned long)StickGesture::kDwellMinMs,
                   (unsigned long)StickGesture::kDwellMaxMs));
    }
    else if (!dwellsUsable)
    {
        notExercised("control.gesture",
                     fmt("the RC stream could not carry a well-formed gesture: dwells as the "
                         "recogniser saw them spanned %lu-%lu ms first sample to last with "
                         "as few as %u sample(s), "
                         "against the gesture's %lu-%lu ms bracket. ControlSample arrives at "
                         "about 5.5 Hz here because the adapter round-robins its poll, so a "
                         "dwell is only a few samples wide. A limitation of this tier, not a "
                         "finding about StickGesture. Progress reached %u/%u.",
                         (unsigned long)leastSeenDwell, (unsigned long)worstSeenDwell,
                         leanestDwell, (unsigned long)StickGesture::kDwellMinMs,
                         (unsigned long)StickGesture::kDwellMaxMs,
                         gesture.progress(), StickGesture::kPumps));
    }
    else
    {
        record("control.gesture", false,
               fmt("three pitch-low pumps over %lu samples, every dwell as the recogniser "
                   "saw it inside the gesture's %lu-%lu ms bracket (%lu-%lu ms, leanest %u "
                   "samples), yet NOT recognised; progress reached %u/%u",
                   (unsigned long)gestureFed, (unsigned long)StickGesture::kDwellMinMs,
                   (unsigned long)StickGesture::kDwellMaxMs, (unsigned long)leastSeenDwell,
                   (unsigned long)worstSeenDwell, leanestDwell,
                   gesture.progress(), StickGesture::kPumps));
        all = false;
    }

    sticksAtRest(rig);

    ChannelIdentify ident;
    ident.start(hostMillis());
    const uint32_t baseFed = feedFor(rig, 1500, [&](const ControlSample &s, uint32_t now) {
        ident.refreshLease(now);
        ident.update(s, now);
    });

    rig.rc.set(SitlStimulus::kAux3, 1900);
    const uint32_t moveFed = feedFor(rig, 1500, [&](const ControlSample &s, uint32_t now) {
        ident.refreshLease(now);
        ident.update(s, now);
    });

    const bool identified =
        ident.state() == ChannelIdentify::State::Identified && ident.aux() == 3;
    record("control.identify", identified,
           fmt("baselined %lu samples at rest, then moved AUX3 to 1900 over %lu samples: "
               "state %d, rejection %d, aux %u (expected Identified on aux 3)",
               (unsigned long)baseFed, (unsigned long)moveFed, (int)ident.state(),
               (int)ident.rejection(), ident.aux()));
    all = identified && all;

    ident.abandon();
    rig.rc.set(SitlStimulus::kAux3, SitlStimulus::kSwitchLow);
    sticksAtRest(rig);
    return all;
}

OsdElements sitlElements(const char *status, const char *media)
{
    OsdElements e;
    memset(&e, 0, sizeof(e));
    snprintf(e.status, sizeof(e.status), "%s", status);
    snprintf(e.media, sizeof(e.media), "%s", media);
    return e;
}

bool phaseOsd(Rig &rig, bool isInav)
{
    printf("\n== C: OSD writes\n");

    record("osd.backend", rig.link.osdBackendEnabled(),
           rig.link.osdCapable() ? "osdCapable, identification permits control"
                                 : "backend not enabled -- no write can leave");
    if (!rig.link.osdBackendEnabled())
    {
        return false;
    }

    rig.show(sitlElements("SITL OK", "REC 00:00"));

    const bool synced = runUntil(rig, 20000, [&] { return rig.osd.inSync(); });
    const OsdWriteDiag &w = rig.osd.writeDiag();
    record("osd.delivered", synced && w.delivered > 0,
           fmt("issued %lu, delivered %lu, refused %lu, unsettled %lu "
               "(timed out %lu, undeliverable %lu, aborted %lu)",
               (unsigned long)w.issued, (unsigned long)w.delivered,
               (unsigned long)w.refused, (unsigned long)w.unsettled(),
               (unsigned long)w.timedOut, (unsigned long)w.undeliverable,
               (unsigned long)w.aborted));

    if (!isInav)
    {
        notApplicable("osd.readback",
                      "Betaflight: MSP2_GET_TEXT is not established at 2025.12.5 and is not "
                      "in the allowlist; read-back is INAV's");
    }

    return synced;
}

bool isPollRequest(uint16_t cmd)
{
    return cmd == MSP_STATUS || cmd == MSP_RC || cmd == MSP2_INAV_STATUS;
}

bool phaseOsdOrder(Rig &rig, bool isInav)
{
    printf("\n== C2: OSD write order\n");

    const uint16_t write = isInav ? MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS : MSP2_SET_TEXT;
    const uint8_t kChanges = 40;
    uint32_t pumpsTo[5] = {};
    uint32_t pollFirst = 0;
    uint32_t measured = 0;
    const char *stoppedAt = "";
    const OsdWriteDiag w0 = rig.osd.writeDiag();

    auto firstWrite = [&](size_t from, bool &pollAhead) -> long {
        pollAhead = false;
        for (size_t k = from; k < gWireLog.size(); k++)
        {
            if (gWireLog[k].cmd == write)
            {
                return (long)k;
            }
            pollAhead = pollAhead || isPollRequest(gWireLog[k].cmd);
        }
        return -1;
    };

    gWireLog.clear();
    gWireLogOn = true;
    for (uint8_t i = 0; i < kChanges; i++)
    {
        if (!runUntil(rig, 5000, [&] { return rig.osd.inSync(); }))
        {
            stoppedAt = "; stopped waiting for the last change to settle";
            break;
        }
        const uint32_t settle = gPump + (i * 7u) % 50u;
        runUntil(rig, 5000, [&] { return gPump >= settle; });

        char media[kOsdElementChars + 1];
        snprintf(media, sizeof(media), "REC 00:%02u", i);
        rig.show(sitlElements((i & 1) ? "SITL OK" : "SITL ODD", media));
        if (!runUntil(rig, 1000, [&] { return !rig.showPending; }))
        {
            stoppedAt = "; stopped waiting for a free client to show";
            break;
        }
        const size_t from = gWireLog.size();
        bool pollAhead = false;
        if (!runUntil(rig, 5000, [&] { return firstWrite(from, pollAhead) >= 0; }))
        {
            stoppedAt = "; stopped waiting for the write";
            break;
        }
        const uint32_t pumps = gWireLog[firstWrite(from, pollAhead)].pump - rig.shownInPump;
        pumpsTo[pumps < 4 ? pumps : 4]++;
        pollFirst += pollAhead ? 1 : 0;
        measured++;
    }
    runUntil(rig, 5000, [&] { return rig.osd.inSync(); });
    gWireLogOn = false;

    uint32_t mostInOnePump = 0;
    uint32_t inPump = 0;
    uint32_t lastPump = UINT32_MAX;
    for (const WireEvent &w : gWireLog)
    {
        if (w.cmd == write)
        {
            inPump = w.pump == lastPump ? inPump + 1 : 1;
            lastPump = w.pump;
            mostInOnePump = inPump > mostInOnePump ? inPump : mostInOnePump;
        }
    }
    gWireLog.clear();

    const OsdWriteDiag &w = rig.osd.writeDiag();
    record("osd.order.writes", measured == kChanges && mostInOnePump <= 1,
           fmt("%lu of %u changes measured%s; at most %lu write(s) in one pump; issued %lu, delivered %lu, "
               "refused %lu, timed out %lu; link %s",
               (unsigned long)measured, kChanges, stoppedAt, (unsigned long)mostInOnePump,
               (unsigned long)(w.issued - w0.issued), (unsigned long)(w.delivered - w0.delivered),
               (unsigned long)(w.refused - w0.refused), (unsigned long)(w.timedOut - w0.timedOut),
               rig.link.qualified() ? "qualified" : "NOT qualified"));
    record("osd.order.pumps", measured == kChanges,
           fmt("pumps from show to the first write, shown with the client free -- 0:%lu 1:%lu 2:%lu 3:%lu "
               "4+:%lu; a poll left first in %lu",
               (unsigned long)pumpsTo[0], (unsigned long)pumpsTo[1], (unsigned long)pumpsTo[2],
               (unsigned long)pumpsTo[3], (unsigned long)pumpsTo[4], (unsigned long)pollFirst));

    rig.show(sitlElements("SITL OK", "REC 00:00"));
    runUntil(rig, 5000, [&] { return !rig.showPending && rig.osd.inSync(); });
    return measured == kChanges && mostInOnePump <= 1;
}

struct SetupSurface
{
    ConfigRuntime config;
    DiagDerive derive;
    Diagnostics set;

    SetupSurface()
    {
        blobs = MemoryBlobStore();
        keys = ScriptedKeyStore();
    }
};

DiagInputs diagInputsFrom(const Rig &rig, const SetupSurface &s, uint32_t now)
{
    DiagInputs in;
    in.fc = rig.link.state();
    in.osdCapable = rig.link.osdCapable();
    in.osdSend = s.config.document().bridge.osdSend;
    in.rcCurrent = rig.link.rcCurrent(now);
    in.configLoad = s.config.configResult();
    in.pairLoad = s.config.pairResult();
    in.pairingIntegrityLost = s.config.reconciliation().integrity;
    return in;
}

void deriveNow(const Rig &rig, SetupSurface &s)
{
    const DiagInputs in = diagInputsFrom(rig, s, hostMillis());
    s.derive.derive(in, s.set);
}

SetupSnapshot snapshotFrom(Rig &rig, const SetupSurface &s, const EntryRecord *entry)
{
    SnapshotSources src;
    src.now = hostMillis();
    src.mode = BridgeMode::Setup;
    src.link = rig.link.facts(src.now);
    src.entry = entry;
    src.apIp = nullptr;
    src.target = "host_fcsitl";
    return rig.page.gather(src, s.config.document(), s.config.pairs(), s.set);
}

const char *rcWord(const Rig &rig)
{
    return rig.link.rcCurrent(hostMillis()) ? "current" : "NOT current";
}

std::string describeSet(const Diagnostics &d)
{
    if (d.count() == 0)
    {
        return "{}";
    }
    std::string s = "{";
    for (uint8_t i = 0; i < d.count(); i++)
    {
        s += fmt("%s%s/%u", i ? ", " : "", conditionName(d.at(i).c), (unsigned)d.at(i).detail);
    }
    return s + "}";
}

bool setIsExactly(const Diagnostics &d, const Condition *expect, uint8_t n)
{
    if (d.count() != n)
    {
        return false;
    }
    for (uint8_t i = 0; i < n; i++)
    {
        if (!d.active(expect[i]))
        {
            return false;
        }
    }
    return true;
}

const char *loadResultName(LoadResult r)
{
    switch (r)
    {
    case LoadResult::Ok:
        return "Ok";
    case LoadResult::Degraded:
        return "Degraded";
    case LoadResult::Reset:
        return "Reset";
    case LoadResult::Blank:
        return "Blank";
    }
    return "?";
}

const char *authorityName(SetupAuthority a)
{
    switch (a)
    {
    case SetupAuthority::LocalButton:
        return "button";
    case SetupAuthority::HostCommand:
        return "host";
    case SetupAuthority::TransmitterGesture:
        return "gesture";
    }
    return "?";
}

const char *readingName(EntryReading r)
{
    switch (r)
    {
    case EntryReading::Disarmed:
        return "DISARMED";
    case EntryReading::NoFc:
        return "NoFc";
    case EntryReading::Silent:
        return "Silent";
    }
    return "?";
}

const char *rejectionName(SetupRejection r)
{
    switch (r)
    {
    case SetupRejection::Armed:
        return "SETUP:ARM";
    case SetupRejection::NoFc:
        return "SETUP:NOFC";
    case SetupRejection::Late:
        return "SETUP:LATE";
    }
    return "?";
}

bool requestByButton(Rig &rig, SetupEntry &entry, SetupOutcome &out)
{
    const uint32_t t0 = hostMillis();
    entry.begin(t0);
    if (!entry.capture(SetupAuthority::LocalButton, t0))
    {
        return false;
    }
    uint32_t deadline = 0;
    if (!entry.takeReadingRequest(deadline))
    {
        return false;
    }
    rig.link.requestArmedReading(deadline);

    bool haveOutcome = false;
    runUntil(rig, 6000, [&] {
        const uint32_t now = hostMillis();
        ArmedReading r;
        if (rig.link.takeArmedReading(r))
        {
            entry.reading(r, true, now);
        }
        entry.update(now, true, false);
        if (entry.takeOutcome(out))
        {
            haveOutcome = true;
        }
        return haveOutcome;
    });
    return haveOutcome;
}

bool phaseSetupSurface(Rig &rig, bool isInav)
{
    printf("\n== E: the Setup surface -- the condition set and Setup entry, fed by the FC\n");
    bool all = true;

    sticksAtRest(rig);
    rig.rc.armSwitch(false);
    rig.rc.hold(false);

    SetupSurface s;
    s.config.begin();
    (void)feedFor(rig, 1500);
    deriveNow(rig, s);
    {
        const bool ok = s.config.configResult() == LoadResult::Blank &&
                        s.config.pairResult() == LoadResult::Blank && s.set.count() == 0 &&
                        !s.set.attentionRequired();
        record("setup.diag.first_boot", ok,
               fmt("empty store, FC %s, RC %s: set = %s (Blank is not a loss)",
                   fcStateName(rig.link.state()),
                   rcWord(rig),
                   describeSet(s.set).c_str()));
        all = ok && all;
    }

    {
        SetupSurface lost;
        const uint8_t junk[16] = {0};
        for (uint8_t key : {kPairKeyA, kPairKeyB, kConfigKeyA, kConfigKeyB})
        {
            (void)blobWrite(key, junk, sizeof junk);
        }
        lost.config.begin();
        deriveNow(rig, lost);
        const Condition expect[] = {Condition::ConfigReset, Condition::PairingLost};
        const bool ok = setIsExactly(lost.set, expect, 2) && lost.set.attentionRequired();
        record("setup.diag.lost_store", ok,
               fmt("unusable store, FC %s, RC %s: set = %s (Reset is surfaced)",
                   fcStateName(rig.link.state()),
                   rcWord(rig),
                   describeSet(lost.set).c_str()));
        all = ok && all;
    }

    SetupSurface inService;
    {
        const PairSet none;
        if (!seedInService(none, ConfigDefaults::make(none)))
        {
            record("setup.diag.in_service", false, "HARNESS FAULT: the shipped commit refused the seed");
            return false;
        }
    }
    inService.config.begin();
    deriveNow(rig, inService);
    {
        const bool ok = inService.set.count() == 0 && !inService.set.attentionRequired();
        record("setup.diag.in_service", ok,
               fmt("both documents Ok, FC %s, OSD %s, RC %s: set = %s",
                   fcStateName(rig.link.state()), rig.link.osdCapable() ? "capable" : "NOT capable",
                   rcWord(rig),
                   describeSet(inService.set).c_str()));
        all = ok && all;
    }

    {
        blobs = MemoryBlobStore();
        ConfigDocument doc = s.config.document();
        doc.bridge.record.aux = 2;
        doc.bridge.record.range = Range{1600, 2100};
        const CommitResult r = s.config.commit(doc);
        deriveNow(rig, s);
        const bool ok = r.ok() && s.config.configResult() == LoadResult::Ok &&
                        s.config.pairResult() == LoadResult::Blank && s.set.count() == 0 &&
                        s.config.document().bridge.record.aux == 2;
        record("setup.diag.first_save", ok,
               fmt("commit %s; config %s, pairs %s; set = %s (a Blank store's first "
                   "commit fills both keys)",
                   r.ok() ? "Ok" : "FAILED", loadResultName(s.config.configResult()),
                   loadResultName(s.config.pairResult()),
                   describeSet(s.set).c_str()));
        all = ok && all;
    }

    {
        char json[kSnapshotJsonBytes];
        const uint16_t n = writeSnapshotJson(snapshotFrom(rig, s, nullptr), json, sizeof json);
        const std::string fcFrag = fmt("\"fc\":{\"state\":\"%s\",\"variant\":\"%s\",\"version\":\"%u.%u.%u\"",
                                       fcStateName(rig.link.state()), fcVariantName(rig.link.variant()),
                                       (unsigned)rig.link.version().major, (unsigned)rig.link.version().minor,
                                       (unsigned)rig.link.version().patch);
        const std::string rcFrag = fmt("\"rc\":{\"current\":%s,", rig.link.rcCurrent(hostMillis()) ? "true" : "false");
        const std::string ctlFrag = "\"record\":{\"kind\":\"Trigger\",\"aux\":2,\"range\":[1600,2100]";
        const bool ok = n > 0 && strstr(json, fcFrag.c_str()) && strstr(json, rcFrag.c_str()) &&
                        strstr(json, ctlFrag.c_str()) && strstr(json, "\"conditions\":[]") &&
                        strstr(json, "\"entry\":null") && strstr(json, "\"header\":\"Setup\"");
        record("setup.page.snapshot", ok,
               fmt("%u bytes; fc %s, rc %s, record saved, %u condition(s), header Setup",
                   (unsigned)n, ok ? "as decoded" : "MISMATCH", rcWord(rig),
                   (unsigned)s.set.count()));
        all = ok && all;
    }

    {
        SetupRequest req;
        req.kind = SetupRequest::Kind::SaveControls;
        req.controls = ControlsFields::of(s.config.document().bridge);
        req.controls.record.aux = 3;
        const SetupReply rep = applySetupRequest(s.config, req);
        deriveNow(rig, s);
        char json[kSnapshotJsonBytes];
        const uint16_t n = writeSnapshotJson(snapshotFrom(rig, s, nullptr), json, sizeof json);
        const bool ok = rep.ok() && s.config.document().bridge.record.aux == 3 && n > 0 &&
                        strstr(json, "\"record\":{\"kind\":\"Trigger\",\"aux\":3,") != nullptr;
        record("setup.page.save", ok,
               fmt("reply %s, document aux %u, snapshot %s", rep.ok() ? "Ok" : "not ok",
                   (unsigned)s.config.document().bridge.record.aux, ok ? "shows it" : "DOES NOT show it"));
        all = ok && all;
    }

    const uint32_t sentBefore = rig.rc.framesSent();
    rig.rc.hold(true);
    const uint32_t fedHeld = feedFor(rig, 3500);
    deriveNow(rig, inService);
    const bool rcWasCurrent = rig.link.rcCurrent(hostMillis());
    const uint32_t sentHeld = rig.rc.framesSent() - sentBefore;

    const Diagnostics::Active *raised = inService.set.find(Condition::NoRcData);
    const bool rose = !rcWasCurrent && raised != nullptr &&
                      raised->detail == (uint8_t)NoRcDataWhy::FcReportsNone &&
                      inService.set.count() == 1;
    if (sentHeld != 0)
    {
        record("setup.diag.rc_withheld", false,
               fmt("HARNESS FAULT: %lu stimulus frame(s) went out while RC was held",
                   (unsigned long)sentHeld));
        all = false;
    }
    else if (rose)
    {
        record("setup.diag.rc_withheld", true,
               fmt("RC held 3.5 s: %lu sample(s) arrived, RC read as NOT current, set = %s",
                   (unsigned long)fedHeld, describeSet(inService.set).c_str()));
    }
    else if (isInav)
    {
        notApplicable("setup.diag.rc_withheld",
                      fmt("INAV freezes values and the qualified adapter re-reads no link flag: "
                          "%lu sample(s) still arrived, RC read as %s, set = %s -- NO RC DATA's "
                          "INAV reason is unestablished by design",
                          (unsigned long)fedHeld, rcWasCurrent ? "current" : "NOT current",
                          describeSet(inService.set).c_str()));
    }
    else if (rcWasCurrent)
    {
        notExercised("setup.diag.rc_withheld",
                     fmt("SITL environment limitation -- 0 stimulus frames for 3.5 s, yet %lu "
                         "sample(s) arrived valid and the RX failsafe guard never asserted: "
                         "the simulator's UDP receiver reports RX_FRAME_COMPLETE on every call "
                         "(src/platform/SIMULATOR/sitl.c rxRCFrameStatus) and rx.c's "
                         "rxFrameCheck takes it as a packet each cycle, so failsafe never "
                         "learns the link is down. Betaflight's failsafe freeze is the bench's to show",
                         (unsigned long)fedHeld));
    }
    else
    {
        record("setup.diag.rc_withheld", false,
               fmt("RC held 3.5 s: %lu sample(s) arrived, RC read as NOT current, set = %s "
                   "(expected NoRcData/FcReportsNone alone)",
                   (unsigned long)fedHeld, describeSet(inService.set).c_str()));
        all = false;
    }
    rig.rc.hold(false);
    (void)feedFor(rig, 2500);
    deriveNow(rig, inService);
    {
        const bool ok = rig.link.rcCurrent(hostMillis()) &&
                        !inService.set.active(Condition::NoRcData);
        record("setup.diag.rc_resumes", ok,
               fmt("RC resumed: RC read as %s, set = %s (14.17: the condition ends by not being raised)",
                   rcWord(rig),
                   describeSet(inService.set).c_str()));
        all = ok && all;
    }

    {
        SetupEntry entry;
        SetupOutcome o;
        const bool came = requestByButton(rig, entry, o);
        EntryRecord rec;
        const bool haveRec = came && o.accepted && entry.record(rec);
        const bool ok = haveRec && rec.authority == SetupAuthority::LocalButton &&
                        rec.reading == EntryReading::Disarmed;
        record("setup.entry.button.disarmed", ok,
               !came         ? "no outcome inside 6 s: the reading never resolved"
               : !o.accepted ? fmt("REJECTED %s", rejectionName(o.reason))
                             : fmt("accepted; entry record: %s, reading %s, captured %lu ms after the window opened",
                                   authorityName(rec.authority), readingName(rec.reading),
                                   (unsigned long)rec.capturedMs));
        all = ok && all;

        if (haveRec)
        {
            char json[kSnapshotJsonBytes];
            const uint16_t n = writeSnapshotJson(snapshotFrom(rig, s, &rec), json, sizeof json);
            const std::string frag = fmt("\"entry\":{\"authority\":\"%s\",\"reading\":\"%s\",\"capturedMs\":%lu}",
                                         setupAuthorityName(rec.authority), entryReadingName(rec.reading),
                                         (unsigned long)rec.capturedMs);
            const bool pageOk = n > 0 && strstr(json, frag.c_str()) != nullptr;
            record("setup.page.entry", pageOk,
                   fmt("Bridge Status carries the entry record: %s", pageOk ? frag.c_str() : "MISSING"));
            all = pageOk && all;
        }
    }

    rig.rc.armSwitch(true);
    ArmedReading armedNow = ArmedReading::Unknown;
    bool armed = false;
    {
        const uint32_t started = hostMillis();
        while (!armed && hostMillis() - started < kArmObserveMs)
        {
            armed = takeArmedReadingWithin(rig, kArmObserveMs, armedNow) && armedNow == ArmedReading::Armed;
        }
    }
    if (!armed)
    {
        notExercised("setup.entry.button.armed",
                     fmt("the FC did not arm inside %lu ms (last reading %s); the qualification phase "
                         "records why. SETUP:ARM stays the native suite's row for this run",
                         (unsigned long)kArmObserveMs,
                         armedNow == ArmedReading::Disarmed ? "DISARMED" : "UNKNOWN"));
    }
    else
    {
        SetupEntry entry;
        SetupOutcome o;
        const bool came = requestByButton(rig, entry, o);
        const bool ok = came && !o.accepted && o.reason == SetupRejection::Armed;
        record("setup.entry.button.armed", ok,
               !came        ? "no outcome inside 6 s: the reading never resolved"
               : o.accepted ? "ACCEPTED with the FC armed"
                            : fmt("rejected %s, as the arming rule requires", rejectionName(o.reason)));
        all = ok && all;
    }
    rig.rc.armSwitch(false);
    {
        ArmedReading back = ArmedReading::Unknown;
        (void)takeArmedReadingWithin(rig, 6000, back);
    }
    sticksAtRest(rig);

    return all;
}

int usage()
{
    printf("usage: host_fcsitl --fc <bf|inav> --port N [--stimulus-port N] [--rc-port N]\n"
           "                   [--host H] --expect a.b.c [--seconds N]\n"
           "  --fc             which adapter the FC should identify as\n"
           "  --port           the BRIDGE socket: the discovered MSP UART1 port\n"
           "  --stimulus-port  INAV only: the discovered MSP UART2 port for RC\n"
           "  --rc-port        Betaflight only: the simulator's UDP RC port (9004)\n"
           "  --expect         the version triple this pin must report, e.g. 8.0.0\n"
           "  --arm-probe N    DIAGNOSTIC: sample the arming-disable word\n"
           "                   N times across the settle window and print the series\n"
           "                   with the raw sensor bitmask, the reply's own length and\n"
           "                   the offset the shipped decoder took the word from --\n"
           "                   so an anomalous word can be told apart from an\n"
           "                   anomalous decode. Decides nothing, and is absent by\n"
           "                   default -- absent means no behaviour change.\n"
           "\n"
           "  Phase D drives lib/Controls' SHIPPED control machines -- StickGesture,\n"
           "  ControlPolicy and ChannelIdentify -- with the ControlSample stream the\n"
           "  shipped adapters publish from real MSP_RC frames. No flag, no new MSP\n"
           "  command, and it closes no validation case.\n"
           "  Phase E feeds the Setup surface -- the diagnostics derivation\n"
           "  and Setup entry -- from the same link, with the store over memory: the\n"
           "  condition set on a first boot, in service, after a first Save and with\n"
           "  RC withheld, and an entry admitted by the FC's own DISARMED reading.\n"
           "\n"
           "  Ports are read from the simulator's startup banner and passed in.\n"
           "  This program has no default port and hard-codes none.\n"
           "  Running it by hand produces NO evidence record.\n");
    return 2;
}

} // namespace

bool mspPortWrite(const uint8_t *data, uint8_t len)
{
    const uint16_t cmd = gPolicy.inspect(data, len);
    if (gWireLogOn && cmd != 0)
    {
        gWireLog.push_back({gPump, cmd});
    }
    return gTcp.write(data, len);
}

uint8_t mspPortRead(uint8_t *dst, uint8_t max)
{
    return gTcp.read(dst, max);
}

int main(int argc, char **argv)
{
    const char *fc = nullptr;
    const char *host = "127.0.0.1";
    const char *expect = nullptr;
    uint16_t port = 0;
    uint16_t stimulusPort = 0;
    uint16_t rcPort = 0;
    uint32_t seconds = kDefaultSeconds;
    unsigned probeSamples = 0;
    const uint32_t tProcess = hostMillis();

    for (int i = 1; i < argc; i++)
    {
        const bool more = i + 1 < argc;
        if (strcmp(argv[i], "--fc") == 0 && more)
            fc = argv[++i];
        else if (strcmp(argv[i], "--host") == 0 && more)
            host = argv[++i];
        else if (strcmp(argv[i], "--expect") == 0 && more)
            expect = argv[++i];
        else if (strcmp(argv[i], "--port") == 0 && more)
            port = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--stimulus-port") == 0 && more)
            stimulusPort = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--rc-port") == 0 && more)
            rcPort = (uint16_t)atoi(argv[++i]);
        else if (strcmp(argv[i], "--seconds") == 0 && more)
            seconds = (uint32_t)strtoul(argv[++i], nullptr, 10);
        else if (strcmp(argv[i], "--arm-probe") == 0 && more)
            probeSamples = (unsigned)strtoul(argv[++i], nullptr, 10);
        else
            return usage();
    }

    if (fc == nullptr || port == 0)
    {
        return usage();
    }
    const bool isInav = strcmp(fc, "inav") == 0;
    if (!isInav && strcmp(fc, "bf") != 0)
    {
        return usage();
    }

    unsigned wa = 0, wb = 0, wc = 0;
    if (expect == nullptr || sscanf(expect, "%u.%u.%u", &wa, &wb, &wc) != 3)
    {
        printf("--expect a.b.c is required: the pin's triple is what this asserts\n");
        return usage();
    }

    printf("host_fcsitl -- the SITL tier\n");
    printf("Exercises the real %s protocol and state-machine code AS COMPILED FOR SITL.\n",
           isInav ? "INAV" : "Betaflight");
    printf("Measures nothing: a simulator's timing is its own. No record is written here.\n");
    printf("bridge socket %s:%u", host, port);
    if (isInav)
    {
        printf(", stimulus MSP %s:%u", host, stimulusPort);
    }
    else
    {
        printf(", stimulus RC UDP %s:%u", host, rcPort);
    }
    printf("\n");

    SitlStimulus stim;
    const bool stimUp = isInav ? stim.openInavMsp(host, stimulusPort)
                               : stim.openBetaflightUdp(host, rcPort);
    if (!stimUp)
    {
        printf("cannot open the stimulus transport\n");
        return 2;
    }
    stim.neutral();

    Rig rig(stim);
    if (!gTcp.connect(host, port))
    {
        printf("cannot connect the bridge socket to %s:%u\n", host, port);
        return 2;
    }

    printf("\n%-28s %-9s %s\n", "subtest", "verdict", "detail");

    bool ok = phaseIdentification(rig, isInav ? "INAV" : "BTFL", (uint8_t)wa, (uint8_t)wb, (uint8_t)wc);
    if (ok)
    {
        ok = phaseQualification(rig, isInav, probeSamples, tProcess) && ok;
    }
    if (ok)
    {
        ok = phaseOsd(rig, isInav) && ok;
    }
    if (ok)
    {
        ok = phaseOsdOrder(rig, isInav) && ok;
    }
    if (ok)
    {
        ok = phaseControl(rig) && ok;
    }
    if (ok)
    {
        ok = phaseSetupSurface(rig, isInav) && ok;
    }

    const uint32_t until = hostMillis() + seconds * 1000;
    while ((int32_t)(hostMillis() - until) < 0 && !gTcp.peerClosed() && !gTcp.poisoned())
    {
        if (!rig.pump(hostMillis()))
        {
            break;
        }
        yieldMs(2);
    }

    printf("\n== the wire\n");
    std::string seen;
    for (std::set<uint16_t>::const_iterator it = gPolicy.observed().begin();
         it != gPolicy.observed().end(); ++it)
    {
        seen += fmt("%s0x%04x", seen.empty() ? "" : " ", *it);
    }
    printf("   bridge socket sent: %s\n", seen.c_str());

    printf("   stimulus sent:      %lu RC frame(s) on its own socket\n",
           (unsigned long)rig.rc.framesSent());
    record("stimulus.flowed", rig.rc.framesSent() > 0,
           rig.rc.framesSent() > 0
               ? "RC reached the FC, so an arming refusal is the FC's answer"
               : "NO RC was sent -- an arming refusal here says nothing about the FC");
    record("wire.allowlist", gPolicy.violations() == 0,
           gPolicy.violations() == 0
               ? "every outbound command is an allowlisted kMspReads[] read or one of the two OSD writes"
               : fmt("%lu command(s) outside the allowlist", (unsigned long)gPolicy.violations()));
    record("wire.no.set.raw.rc", !gPolicy.sawSetRawRc(),
           gPolicy.sawSetRawRc() ? "command 200 appeared on the BRIDGE socket"
                                 : "command 200 never appeared on the bridge socket");
    record("wire.framing", rig.msp.decoder().discarded() == 0 && rig.msp.unmatched() == 0,
           fmt("discarded %lu, unmatched %lu", (unsigned long)rig.msp.decoder().discarded(),
               (unsigned long)rig.msp.unmatched()));

    printf("\n== not exercised by this tier\n");
    printf("   Undeliverable   the LOCAL port refusing write() is Serial's\n");
    printf("                   availableForWrite() check; a socket cannot stand in for it\n");
    printf("   Aborted         needs a redetection this tier does not drive\n");
    printf("   anything timed  a simulator's timing is its own; latency is the bench's\n");
    printf("   FC dies         the stopped-answering condition needs the simulator killed mid-run,\n");
    printf("                   which only the orchestrator could do; the native suite's row\n");
    printf("   Setup transport the AP, the server, SSE, NVS and the LED are the bench's;\n");
    printf("                   the snapshot and Save Changes are exercised here without them\n");
    printf("   RC loss (BF)    the simulator's UDP receiver never reports a lost frame, so\n");
    printf("                   Betaflight's failsafe freeze and NO RC DATA are the bench's to show\n");

    if (gTcp.poisoned())
    {
        printf("\nVERDICT: VOID -- a frame went out in part; this is a HARNESS fault and says\n"
               "         nothing about the flight controller. Re-run.\n");
        return 3;
    }
    if (gTcp.peerClosed())
    {
        printf("\nVERDICT: VOID -- the simulator closed the connection mid-run.\n");
        return 3;
    }

    uint32_t passed = 0, failed = 0, limited = 0, na = 0;
    for (size_t i = 0; i < gResults.size(); i++)
    {
        switch (gResults[i].verdict)
        {
        case SubtestVerdict::Passed:
            passed++;
            break;
        case SubtestVerdict::Rejected:
            failed++;
            break;
        case SubtestVerdict::Limited:
            limited++;
            break;
        case SubtestVerdict::NotApplicable:
            na++;
            break;
        }
    }

    if (limited != 0)
    {
        printf("\n== could not be exercised (%lu)\n", (unsigned long)limited);
        for (size_t i = 0; i < gResults.size(); i++)
        {
            if (gResults[i].verdict == SubtestVerdict::Limited)
            {
                printf("   %s: %s\n", gResults[i].name.c_str(), gResults[i].detail.c_str());
            }
        }
    }

    const char *verdict = failed != 0    ? "REJECTED"
                          : limited != 0 ? "INCOMPLETE"
                                         : "clean";
    printf("\nVERDICT: %s -- %lu passed, %lu rejected, %lu not exercised, %lu n/a\n",
           verdict, (unsigned long)passed, (unsigned long)failed, (unsigned long)limited,
           (unsigned long)na);

    return failed != 0 ? 1 : (limited != 0 ? 4 : 0);
}
