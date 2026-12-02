// The SITL tier: the bridge's own MSP client, identification, adapters and OSD
// writer, run on a host against a flight controller built as SITL.
//
// It exercises the real Betaflight/INAV protocol and state-machine code AS
// COMPILED FOR THE SITL TARGET. That qualification is the whole claim: a SITL
// target selects its own compile-time features -- INAV's names MSP and OSD
// explicitly -- so a pass here is not evidence that every hardware target is
// built the same way. And, inheriting host_fclink's limit and strengthening it,
// it answers NO question about time: a simulator has its own rate handling and
// loopback TCP has its own, so latency stays the bench's to measure.
//
// THIS BINARY PRODUCES NO EVIDENCE RECORD. It expects a simulator that is
// already running from fresh, provisioned FC state, and it takes its ports from
// that simulator's startup banner. Run on its own it is a low-level diagnostic
// and nothing more -- which is why there is no --record option here.
//
//     program --fc inav --port 5760 --stimulus-port 5761 [--seconds N]
//
// Two outcomes are structurally unreachable from this tier and are reported as
// "not exercised" rather than as zeros: Undeliverable needs the LOCAL port to
// refuse write() -- Serial's availableForWrite() check, which is the product's
// path and not a socket's -- and Aborted needs a redetection this tier does not
// drive. Both stay native-suite cases.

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

// The harness's own deadline, and deliberately not the product's. A simulator
// hosted in a VM can stall for hundreds of milliseconds under load, and
// borrowing kMspDeadlineMs (250 ms) here would make a scheduling artefact look
// like an FC that failed to answer.
const uint32_t kSitlDeadlineMs = 3000;

// Long enough for identification (kCompletionMs is 2000) plus qualification
// plus an arming transition, on a simulator that may be calibrating.
const uint32_t kDefaultSeconds = 60;

// A bounded wait for TRANSIENT simulator state -- sensor calibration, an
// INAV navigation health check -- to settle before the arming subtest gives
// up. Persistent refusal stays REJECTED: the harness configures the fixture
// and never touches arming-disable state to manufacture an armable FC.
const uint32_t kArmSettleMs = 15000;

// How long to hold the switch before believing the answer.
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

// ---- the wire policy ---------------------------------------------------------

// Every frame the BRIDGE stack sends, read off its own socket on the way out,
// and checked against the runtime allowlist. This is the safety property the
// tier rests on, and it is deliberately a property of what the wire carried
// rather than of what a grep found in the source: kMspReads[]'s allowlisted
// reads union the two permitted writes, both OSD text injection, and nothing
// else, ever. MSP_SET_RAW_RC (200) lives on the stimulus socket and must never
// appear here.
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
        // The two writes are not in kMspReads[] by design -- that table is the
        // sweep's, and a harness that writes the FC's OSD is not sweeping its
        // parser. These two are the only writes the bridge may send.
        allowed_.insert(MSP2_SET_TEXT);
        allowed_.insert(MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS);
    }

    // $X< flags(1) cmd(2,LE) size(2,LE): the command is at offset 4. Returns
    // it, or 0 for bytes that are not a request.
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

// ---- verdicts ----------------------------------------------------------------

// A subtest ends one of four ways, and the fourth is why this is not a bool.
//
// REJECTED and LIMITED are different findings and must never be collapsed.
// REJECTED says the flight controller was put to a valid test and answered no
// -- a fact about the FC. LIMITED says this tier could not construct the test
// at all -- a fact about the harness's reach. Reporting the second as the first
// would libel the firmware; reporting it as a pass would hide a hole.
enum class SubtestVerdict : uint8_t
{
    Passed,
    Rejected,
    NotApplicable, // cannot apply to this pin at all (a platform's absent feature)
    Limited,       // applies, but this tier cannot furnish what it needs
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

// Counted and named in the verdict line, never folded into "clean": a run that
// could not exercise something is not the same as a run that exercised
// everything and found nothing wrong, and a reader must not have to infer which
// one they are holding.
void notExercised(const char *name, const std::string &why)
{
    push(name, SubtestVerdict::Limited, why, "NOT RUN");
}

// ---- the rig -----------------------------------------------------------------

// The bridge's socket, and the policy every frame on it passes: Msp's port
// functions below write through the one and read the other.
TcpMspPort gTcp;
WirePolicy gPolicy;

// The requests the bridge sends while phase C2 logs, each with the pump it
// left in.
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

    // One pass of everything, in the product's order as far as this tier
    // reaches. Nothing here reimplements a decision the product makes: the
    // adapters, the identification and the writer are the shipped ones, and
    // this is scheduling and nothing else.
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

    // Handed to the writer in the first pump whose link update leaves the client
    // free, after that update and before the writer runs, as the product's pass
    // orders them; a busy client would hold any write for its reply.
    void show(const OsdElements &e)
    {
        shown = e;
        showPending = true;
    }

    // The most recent ControlSample the SHIPPED adapters published, kept rather
    // than discarded so the control phase can feed the real control machines
    // the real stream. `fresh` is taken, not read: a machine must see each
    // sample once, and pumping faster than the link's 10 Hz poll would
    // otherwise feed the same sample repeatedly and fabricate dwells that
    // never happened.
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

    // The Setup snapshot's gatherer, noted each sample as setupService notes
    // it each pass.
    SnapshotGatherer page;
};

// Pumps until pred() or the budget runs out. Returns whether pred() came true.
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

// One arming reading of its own per Setup request, through the shipped link:
// request it with the 2 s validation bound and pump until the link answers or
// the budget runs out. Returns whether a reading came; what it said is in
// `out`.
bool takeArmedReadingWithin(Rig &rig, uint32_t budgetMs, ArmedReading &out)
{
    rig.link.requestArmedReading(hostMillis() + 2000);
    return runUntil(rig, budgetMs, [&] { return rig.link.takeArmedReading(out); });
}

// ---- INAV's arming-disable word ----------------------------------------------
//
// Read as a BITFIELD, never as the CLI's prose: INAV 8 has shipped bugs in the
// textual reporting of these flags, and a subtest that turns on which words the
// firmware chose to print is not measuring the firmware.
//
// Bit positions are inav/src/main/fc/runtime_config.h at 8.0.0 (ec2106af).
const uint32_t kInavArmingSensorsCalibrating = 1UL << 9;
const uint32_t kInavArmingAccNotCalibrated = 1UL << 13;

// The two guards a configurator-only SITL cannot clear. Both are satisfied only
// by STATE(ACCELEROMETER_CALIBRATED), which INAV sets from its multi-position
// calibration routine -- driven over MSP_ACC_CALIBRATION, which is not on this
// bridge's allowlist and so is forbidden to it -- or from sensor state a
// flight simulator feeds in.
// Neither is available here, and neither is worth acquiring: attaching a
// simulator to make a test pass would change what the tier is.
const uint32_t kInavSensorProvisioningBits =
    kInavArmingSensorsCalibrating | kInavArmingAccNotCalibrated;

// ARM_SWITCH is a CONSEQUENCE, not a cause, and must be masked out before any
// judgement about why the FC would not arm. inav/src/main/fc/fc_core.c at 8.0.0
// sets it only when arming is ALREADY disabled and the switch is high:
//
//     /* CHECK: Arming switch */
//     // Note that this should be last check so all other blockers could be
//     // cleared correctly if blocking modes are linked to the same RC channel
//     if (isArmingDisabled() && IS_RC_MODE_ACTIVE(BOXARM)) {
//         ENABLE_ARMING_FLAG(ARMING_DISABLED_ARM_SWITCH);
//
// The arming subtest reads the word with AUX1 deliberately raised, so this bit
// is present in every refusal this harness will ever see. Counting it as an
// independent blocker would make the limitation case unreachable. It is kept
// OUT of the sensor-provisioning set rather than folded into it: a run blocked
// by ARM_SWITCH alone would be a real finding, and this must not hide one.
const uint32_t kInavDerivedArmingBits = 1UL << 14; // ARMING_DISABLED_ARM_SWITCH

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

// ---- Betaflight's arming-disable word -----------------------------------------
//
// The same fact for the other platform, and it is NOT the same bitfield: the
// two firmwares number these independently, so reading INAV's names over a
// Betaflight word would produce confident nonsense. Bit positions are
// betaflight/src/main/fc/runtime_config.h at 2025.12.5 (7348054f), transcribed
// against the git blob rather than from a reading of it. That file has no
// ARMING_DISABLED_AUTOPILOT entry; one would displace ARM_SWITCH by one bit and
// make the derived-bit mask match nothing. Betaflight's list ends at ARM_SWITCH
// (1 << 28) and has 29 entries, not 30.
const uint32_t kBfArmingCalibrating = 1UL << 12;    // ARMING_DISABLED_CALIBRATING
const uint32_t kBfArmingAccCalibration = 1UL << 23; // ARMING_DISABLED_ACC_CALIBRATION

// ARMING_DISABLED_ANGLE belongs with them, and the pinned source is what puts
// it there. core.c:372-376 sets it from !isUpright() and unsets it otherwise --
// it is evaluated every pass, not latched -- and imu.c:890-897 reads:
//
//     return !sensors(SENSOR_ACC)
//            || (attitudeIsEstablished && getCosTiltAngle() > smallAngleCosZ);
//
// attitudeIsEstablished has THREE assignment sites, not one, and each was
// followed at 7348054f rather than named from memory:
//
//   imu.c:296  imuMahonyAHRSupdate()          called ONLY from imu.c:716
//   imu.c:593  imuComputeQuaternionFromRPY()  called ONLY from imu.c:702
//   imu.c:822  imuSetAttitudeQuat()           called from sitl.c:191
//
// Both of the first two callers sit inside the real imuCalculateEstimatedAttitude
// at imu.c:639 -- the #else of `#if defined(SIMULATOR_BUILD) && !defined(USE_IMU_CALC)`
// (imu.c:597). The SITL target does `#undef USE_IMU_CALC` (target/SITL/target.h:49),
// so that #else is NOT COMPILED and the stub at imu.c:598 takes its place; the
// mentions at imu.c:601 and :609 are UNUSED() references, not calls. Note also
// that imuSetAttitudeRPY() (imu.c:800) does NOT set the flag -- it writes the
// euler values only.
//
// So exactly one reachable path establishes attitude: imuSetAttitudeQuat(), from
// updateState() (sitl.c:127), called only on an fdm_packet read from UDP
// PORT_STATE 9003 (sitl.c:240-246). A configurator-only SITL never receives one,
// so this guard stands, and clearing it needs the flight-simulator feed this
// tier will not attach -- the same disposition as INAV's calibration pair, for a
// reason read out of the firmware rather than inferred from one run.
//
// It is not, however, the whole story: one run reported this word WITHOUT ANGLE
// while another reported it with. That is filed as an open question against the
// tier, not resolved by this mask.
const uint32_t kBfArmingAngle = 1UL << 8; // ARMING_DISABLED_ANGLE

// Betaflight's counterpart to INAV's pair: the guards that stand because no
// real accelerometer was ever calibrated. Same disposition, same reason.
const uint32_t kBfSensorProvisioningBits =
    kBfArmingCalibrating | kBfArmingAccCalibration | kBfArmingAngle;

// ARM_SWITCH is derived here too, and Betaflight says so itself in the
// enumeration: "Needs to be the last element, since it's always activated if
// one of the others is active when arming".
const uint32_t kBfDerivedArmingBits = 1UL << 28; // ARMING_DISABLED_ARM_SWITCH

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

// One name for both, so a caller cannot reach for the wrong table by accident.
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

// One status transaction on the BRIDGE socket, decoded by the product's own
// decoder: MSP2_INAV_STATUS on INAV, MSP_STATUS on Betaflight. Both are
// allowlisted (both are in kMspReads[]) and read-only, so
// asking it does not disturb the wire assertion this run also makes. Zero if
// the FC did not answer, which the caller reports as "none reported" rather
// than as "no blockers".
// `ok` says whether the word was actually READ. It is not a formality: this
// shares one MspClient with FcLink, which polls continuously and holds the
// single outstanding transaction most of the time, so request() routinely
// refuses. Returning 0 on that refusal would have the caller print "none
// reported" -- claiming the flight controller listed no blockers when in truth
// nothing had asked it. A diagnostic that invents an answer when it fails is
// worse than one that stays silent, so failure is reportable.
// ---- the arming diagnostic ---------------------------------------------------
//
// Betaflight 2025.12.5's arming-disable word is not reproducible between runs:
// one reported 0x00000200 (BOOT_GRACE_TIME, ARM_SWITCH clear), another
// 0x10000100 (ANGLE + ARM_SWITCH). The pinned source says ANGLE should stand for
// the life of a configurator-only SITL, which makes the ANGLE-CLEAR run the
// anomaly rather than the other way round.
//
// This material is OFF unless --arm-probe is given, and it never calls record().
// A diagnostic that could move a verdict would be a second way to pass.
//
// The sensor word is decoded HERE rather than in BfStatus. MSP_STATUS carries it
// at a fixed offset, but that struct serves the product, and the product has no
// use for a sensor bitmask (camera control never consults the armed state).
// Adding a field there to serve a diagnostic would put unused state on the
// product's path.
//
// Offsets read at 7348054f in msp.c:1095-1108, not recalled: u16 cycle time (0),
// u16 i2c errors (2), u16 SENSORS (4), u32 flight modes (6). The bit order is
// the order that source ORs them.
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

// Where the SHIPPED decoder looks for Betaflight's arming word, mirrored here
// so the diagnostic can SHOW it. MspPayloads.cpp keeps this in an anonymous
// namespace, so the value is duplicated rather than included -- and a duplicate
// that drifted would make the diagnostic lie about the code it is describing.
// It cannot drift unnoticed: the mirror reads the same four bytes and the probe
// prints whether that read AGREES with what the shipped decoder returned.
static const uint8_t kBfFlagCountMirror = 15;

uint32_t u32leAt(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

struct StatusSample
{
    uint32_t atMs;    // when the reply was taken
    bool read;        // false = never asked, or answered nothing decodable
    uint32_t word;    // decoded by the SHIPPED decoder, not by this file
    bool haveSensors; // Betaflight only: MSP2_INAV_STATUS carries no such word
    uint16_t sensors;

    // What the reply itself was, and where in it the decoder looked. Without
    // these, `word` is an assumption about the FC: 0x00000200 could be what
    // Betaflight reported, or it could be four bytes the decoder selected from
    // a differently shaped reply. flagsAt is derived from extra and is printed
    // anyway, because it is the offset actually read and the point is to make
    // the decoder's choice visible rather than recomputable.
    bool haveReply;      // a reply arrived, decodable or not
    uint8_t len;         // its payload length
    bool haveSites;      // the reply was long enough to carry the count byte
    uint8_t extra;       // payload[15]: how far the reply says the rest moved
    uint16_t flagsAt;    // 15 + 1 + extra + 1
    bool haveMirror;     // flagsAt + 4 fell inside the reply
    uint32_t mirrorWord; // the four bytes at flagsAt, read by this file
};

// One status transaction, with everything the reply carried that this harness
// can honestly read. armingWord() is a thin wrapper on it so there is ONE copy
// of the transaction discipline: the slot-waiting, the do-not-pump-while-
// awaiting rule and the never-invent-an-answer contract are subtle enough that
// a second copy would drift out of step with this one.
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

    // Wait for the transaction slot, pumping meanwhile so the link keeps its
    // association and RC keeps flowing. The client's backoff after a failed
    // transaction is waited out here too, rather than read as the FC refusing.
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

    // From here the link must NOT be pumped: FcLink::update() would take the
    // reply to this request and count it against its own step machine.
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
            // Read BEFORE the decode attempt, so a reply the shipped decoder
            // REJECTS still says how long it was and where it would have
            // looked. A rejected reply is the loudest version of the question
            // this probe exists to answer.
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

                // r.payload is the DECODER'S buffer and is valid only until the
                // next update(), so the sensor word is taken now or not at all.
                // Guarded on len rather than assumed: a short reply is still a
                // reply, and reading past it would be inventing the very datum
                // this probe exists to observe.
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

// Prints the series. Decides nothing, counts nothing, returns nothing.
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
        // The mirror is not a second opinion about the FC -- it reads the same
        // bytes the shipped decoder read. Agreement means the word above is
        // the reply's content at the offset the product selected; disagreement
        // would mean this file and MspPayloads.cpp no longer describe the same
        // decode, which invalidates the column rather than the firmware.
        printf("   decode sites: this file's mirror of the shipped offset %s.\n",
               mirrorDisagreed ? "DISAGREES with the decoded word -- the column is untrustworthy"
                               : "agrees with the decoded word");
    }
    if (!isInav && anySensors)
    {
        // Hypothesis 1: isUpright() short-circuits true when
        // sensors(SENSOR_ACC) is false (imu.c:890-897), which would settle the
        // ANGLE question without involving attitude at all.
        printf("   hypothesis 1: SENSOR_ACC was %s in these samples.\n",
               accEverClear ? "CLEAR at least once" : "SET throughout");
    }
}

// ---- phases ------------------------------------------------------------------

// A: identification and version acceptance. The floors' supports() is
// checked against fixtures natively; this is the first time the real
// firmware's own reported triple is shown crossing the floor -- and on the
// inav-8.0.0 pin, the floor itself is what is being crossed.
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

    // Betaflight's MSP_FC_VERSION carries the YEAR as a single byte: 2025.12.5
    // reports major 25, which is what bfFloor = {25,12,5} is written against.
    const bool tripleOk = v.major == wa && v.minor == wb && v.patch == wc;
    record("identify.triple", tripleOk,
           fmt("expected %u.%u.%u, decoded %u.%u.%u", wa, wb, wc, v.major, v.minor, v.patch));

    return supported && variantOk && tripleOk;
}

// B: status, qualification and the arming transition.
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

    // DISARMED first. A subtest that only ever sees one state proves nothing,
    // so the transition is asserted in both directions or not at all.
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

    // ARMED. Transient state -- calibration settling -- may be waited out
    // inside kArmSettleMs. What happens after that depends on WHY the FC says
    // no, so the raw word is read rather than guessed at: INAV 8 has had bugs
    // in the TEXTUAL reporting of these flags, and the bitfield is the fact.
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

        // Diagnostic only, and only when asked for: ONE extra read per settle
        // iteration. MSP_STATUS and MSP2_INAV_STATUS are both in kMspReads[], so
        // this cannot breach the wire assertion the run also makes. With
        // --arm-probe absent the branch is dead and the run is identical to the
        // one the committed records were produced by.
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
        // The raw word is what the record carries; `rest` is what the decision
        // turns on. ARM_SWITCH is masked out because it is set BY the refusal
        // (see kInavDerivedArmingBits) and is present in every refusal this
        // subtest can produce, having just raised AUX1 to provoke one.
        bool readOk = false;
        const uint32_t word = armingWord(rig, isInav, readOk);
        const uint32_t derived = isInav ? kInavDerivedArmingBits : kBfDerivedArmingBits;
        const uint32_t real = word & ~derived;
        const uint32_t rest =
            real & ~(isInav ? kInavSensorProvisioningBits : kBfSensorProvisioningBits);

        // Did the flight controller ever SEE the arm request? Both firmwares
        // set the derived ARM_SWITCH bit only when arming is already disabled
        // AND the arm box is active (Betaflight core.c:469-474, INAV
        // fc_core.c:361). AUX1 was raised before this read, so if other
        // blockers stand and that bit is still clear, the arm box never went
        // active and the request never reached the arming state machine.
        const bool requestRegistered = (word & derived) != 0;

        if (!readOk)
        {
            // Never classify on a word that was not read. An unread blocker
            // word is a harness failure, and calling it either a limitation or
            // a clean refusal would be inventing the FC's answer.
            record("arm.armed", false,
                   fmt("did not arm within %lu ms, AND the arming-disable word could not be "
                       "read -- so WHY it refused is unknown. This is a harness failure, not "
                       "a finding about the flight controller.",
                       (unsigned long)kArmSettleMs));
        }
        else if (real != 0 && !requestRegistered)
        {
            // The FC was never asked, so it cannot have refused. Reporting this
            // as REJECTED would put a false finding against the firmware -- the
            // mirror of calling INAV's sensor limitation a rejection. What went
            // wrong is on this side of the wire: the stimulus did not put the
            // arm box into an active state the FC recognised.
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
            // ONLY the sensor-provisioning guards stand. Those clear from
            // STATE(ACCELEROMETER_CALIBRATED), which INAV sets from its
            // multi-position calibration routine, reached over
            // MSP_ACC_CALIBRATION -- a command this bridge's allowlist forbids
            // it to send -- or from sensor state a flight simulator feeds in. A
            // configurator-only SITL has neither, so the transition was never
            // put to the flight controller at all.
            //
            // This is NOT a rejection. Calling it one would say the FC refused
            // a valid arming scenario; what actually happened is that this tier
            // cannot construct one. The distinction is the difference between a
            // finding about INAV and a finding about the harness's reach.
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
            // Something else is standing in the way -- or nothing is, and the
            // FC still would not arm. Either way that is the FC answering.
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

    // Back to DISARMED, so the run ends in the state it started in.
    rig.rc.armSwitch(false);
    ArmedReading back = ArmedReading::Unknown;
    const bool gotBack = takeArmedReadingWithin(rig, 6000, back);
    record("arm.disarmed.again", gotBack && back == ArmedReading::Disarmed,
           gotBack ? fmt("reading %d", (int)back) : "no reading returned within 6 s");

    // Phase C is about OSD writes, which have nothing to do with arming. A
    // sensor guard must not cost the run its remaining subtests.
    return true;
}

// ---- phase D: the control machines, against a real FC's RC stream -------------
//
// lib/Controls' control machines are the SHIPPED ones. Nothing here reimplements a
// decision any of them makes: this drives the stimulus, takes the ControlSample
// the shipped adapters published from real MSP_RC frames, and feeds it in. A
// tier that copied the behaviour could pass while the product diverged.
//
// What this adds over the native suites, which already walk all three against
// synthetic streams: the samples are a real flight controller's, decoded by the
// real MspPayloads at the FC's own rate, so a frame shape, a channel-order
// mistake or a channel count the fakes never produce is caught here.
//
// TIMING. The tier answers nothing about time, and no subtest here asserts a
// duration. StickGesture is the one machine whose inputs ARE timed -- its dwells
// must fall inside 300-900 ms -- so the phase measures the dwells it actually
// achieved and, when host scheduling pushed one outside the bracket, reports
// NOT RUN rather than a failure. A stretched dwell is this harness's limitation;
// calling it a defect would libel the recogniser.

// Drives the stimulus for `ms`, feeding every FRESH sample to fn. Returns how
// many were fed: zero means the FC published nothing, which is a harness
// finding and not a finding about any machine.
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

// Drives the stimulus for `ms` with nothing reading the samples: time passing
// with the FC fed.
uint32_t feedFor(Rig &rig, uint32_t ms)
{
    return feedFor(rig, ms, [](const ControlSample &, uint32_t) {});
}

// The rest posture, in the RAW write frame (see SitlStimulus::Channel).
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

    // --- D1: the two channel frames correspond -----------------------------
    //
    // Asserted, not derived. The stimulus writes RAW transmitter order and
    // MSP_RC reports INTERNAL order; every subtest below depends on the
    // correspondence. Four distinct values make the mapping readable from one
    // sample. Without this, a channel-order error would surface as a gesture
    // that silently never recognises, and the finding would be filed against
    // the wrong thing.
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
        // Everything below indexes channels. Running them against a disproved
        // mapping would report machine failures that are really this one.
        notExercised("control.policy.press",
                     "not run: MSP_RC's channel order is not ROLL PITCH YAW THROTTLE");
        notExercised("control.gesture",
                     "not run: MSP_RC's channel order is not ROLL PITCH YAW THROTTLE");
        notExercised("control.identify",
                     "not run: MSP_RC's channel order is not ROLL PITCH YAW THROTTLE");
        return false;
    }

    sticksAtRest(rig);

    // --- D2: ControlPolicy, the Trigger's virtual button --------------------
    //
    // One assigned control on AUX2 with an active range of 1700-2100 us. The
    // press is the shipped RangeEvaluator and PushButton pair's decision.
    //
    // The minimum interval between presses on one control (default 400 ms) is
    // deliberately NOT asserted here: it is a duration, the native suite walks
    // it with exact synthetic timing, and this tier makes no claim about time.
    ControlPolicy::Config cfg;
    cfg.aux = 2; // AUX2 is MSP_RC index 5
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

    // --- D3: StickGesture, authority 5's recogniser -------------------------
    //
    // Three pitch-low pumps with throttle low and roll and yaw centred at
    // every sample, each dwell inside 300-900 ms.
    //
    // The dwells are driven by SAMPLES, not by wall clock, and that distinction
    // is the whole difficulty. StickGesture measures a dwell from `since_` --
    // the timestamp of the first sample of that dwell -- and recognises on a
    // sample that arrives while centred with three pumps counted and the dwell
    // already past its minimum. ControlSample arrives here at about 5.5 Hz,
    // because BetaflightControlPoll round-robins Status -> Rc at a 100 ms poll and
    // RC therefore lands every other poll at best, so a 500 ms wall-clock dwell
    // can carry as few as two samples and the recogniser's view of it is
    // shorter than the harness's. Moving the stick on wall time and reading
    // the verdict the instant the last dwell ends counts 3/3 pumps, never
    // feeds the sample recognition needs, and reports REJECTED against correct
    // product code. Hence: hold each dwell until enough samples have been fed
    // AND enough time has passed, and keep feeding afterwards.
    StickGesture gesture;
    sticksAtRest(rig);
    uint32_t gestureFed = feedFor(rig, 900, [&](const ControlSample &s, uint32_t now) {
        gesture.sample(s, now);
    });

    // Mid-bracket, and comfortably above the minimum even when samples are
    // sparse. kDwellMinSamples is what stops a dwell being two samples wide.
    const uint32_t kDwellHoldMs = 500;
    const uint32_t kDwellCeilingMs = 850; // still inside kDwellMaxMs (900)
    const uint8_t kDwellMinSamples = 3;

    // Measured from what the RECOGNISER saw: first and last sample of
    // each dwell, which is the quantity the 300-900 ms dwell bracket is
    // actually about.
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
                // Enough of both: the recogniser has seen a dwell it can judge.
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

    // Recognition fires on a sample taken while still centred, so the final
    // centred dwell must keep being fed after the third pump is counted. This
    // is the step whose absence produced the false rejection.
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
        // The tier could not present a well-formed gesture: too few samples in
        // a dwell, or one stretched past the ceiling by host scheduling. That
        // is this harness's reach, NOT a defect in the recogniser, and saying
        // otherwise would put a false finding against shipped product code.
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
        // Every dwell the recogniser saw was well formed and it still declined:
        // a finding about the product, and only now may it be called one.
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

    // --- D4: ChannelIdentify, exactly one AUX channel moved ----------------
    //
    // Baseline at rest, then move exactly one aux. kMovedUs is 100, so 1900
    // against a 1000 baseline is unambiguous. The lease is refreshed on every
    // sample, as a live Setup page would.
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

    // AUX3 is MSP_RC index 6, which ControlSample::aux() numbers 3.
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
    // The three unsettled causes are printed APART rather than as one total.
    // This tier declares two of them structurally unreachable -- Undeliverable
    // is the LOCAL port refusing write(), and Aborted is a redetection the
    // harness never drives -- so a record that showed only a lumped "failed 0"
    // would assert that in prose while hiding the one number that could refute
    // it. OsdWriteDiag keeps them apart for the same reason (OsdWriter.h).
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
    // INAV read-back is issued by the orchestrator through the stimulus
    // channel, not from here: MSP2_INAV_CUSTOM_OSD_ELEMENTS is a read the
    // BRIDGE owns, and having the harness ask it on the bridge socket would put
    // a harness-authored request into the very capture that proves what the
    // bridge sent. The record carries the orchestrator's read-back.

    return synced;
}

// ---- phase C2: when a shown change reaches the wire --------------------------
//
// Forty changes to both elements, each after the last has settled and after a
// different number of pumps, so they land at every point of the poll period,
// each shown with the client free. Counted in pumps, not time: from the pump
// that shows a change to the pump whose link update sends its first write, and
// whether a poll left between.

bool isPollRequest(uint16_t cmd)
{
    return cmd == MSP_STATUS || cmd == MSP_RC || cmd == MSP2_INAV_STATUS;
}

bool phaseOsdOrder(Rig &rig, bool isInav)
{
    printf("\n== C2: OSD write order\n");

    const uint16_t write = isInav ? MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS : MSP2_SET_TEXT;
    const uint8_t kChanges = 40;
    uint32_t pumpsTo[5] = {}; // 0, 1, 2, 3, 4+ pumps
    uint32_t pollFirst = 0;
    uint32_t measured = 0;
    const char *stoppedAt = "";
    const OsdWriteDiag w0 = rig.osd.writeDiag();

    // The first write logged from `from`, or -1, and whether a poll left first.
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

    // Phase C's text again, which the orchestrator's INAV read-back expects.
    rig.show(sitlElements("SITL OK", "REC 00:00"));
    runUntil(rig, 5000, [&] { return !rig.showPending && rig.osd.inSync(); });
    return measured == kChanges && mostInOnePump <= 1;
}

// ---- phase E: the Setup surface, against a real FC ----------------------------
//
// The diagnostics derivation and Setup entry are lib/Diag's and lib/Setup's
// SHIPPED machines, and the configuration composition is lib/Config's shipped
// ConfigRuntime. Nothing here reimplements a decision any of them makes: this
// feeds them what the product feeds them -- the FC link's state as the product
// reads it, the reading the link takes for a request, the store's load results
// -- and reads what the Status tab will show. What it adds over the native
// suites: the DISARMED reading is a real flight controller's, the link state is
// a real link's, and the RC stream that goes quiet is a real receiver going
// quiet as the FC sees it.
//
// Not reached from here: the AP, the page, NVS, the LED, and every duration
// (the 60 s window, the 2.0 s silence bound and FcLink's RC bound are the
// bench's). An FC that DIES mid-run cannot be constructed from inside the
// harness -- the orchestrator owns the simulator -- so the "Flight controller
// stopped answering" condition (two consecutive 250 ms transactions timed out
// after the FC was identified as supported) stays the native suite's row and
// is named below as not exercised.

// The runtime as the product holds it at BOOT, over the memory stores. Each
// surface starts them empty; there is one of each, so a surface built later
// takes them from one built earlier.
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

// Exactly what src/'s diagService gathers, from the harness's own link.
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

// One pass of the derivation, now, as the pass's step would run it.
void deriveNow(const Rig &rig, SetupSurface &s)
{
    const DiagInputs in = diagInputsFrom(rig, s, hostMillis());
    s.derive.derive(in, s.set);
}

// The snapshot through the product's own gatherer, from the
// harness's link and surface where setupService hands it the services: the
// shipped writer then serialises it, so the document the page would read is
// produced here from a real FC's state.
SetupSnapshot snapshotFrom(Rig &rig, const SetupSurface &s, const EntryRecord *entry)
{
    SnapshotSources src;
    src.now = hostMillis();
    src.mode = BridgeMode::Setup;
    src.link = rig.link.facts(src.now);
    src.entry = entry;
    src.apIp = nullptr; // no radio on this tier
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

// The set holds exactly these conditions and no other.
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

// One Setup request by the local button, resolved through the SHIPPED path:
// SetupEntry asks for one reading, the link takes it from the FC, SetupEntry
// judges it. Returns whether an outcome came at all.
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

    // --- E1: first boot ------------------------------------------------------
    //
    // Nothing in flash: both documents load as Blank, a new bridge that lost
    // nothing. With the FC supported and RC current, the
    // set is empty.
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

    // --- E1b: a store that lost what it held --------------------------------
    //
    // Both keys of both documents hold bytes no image can use: that is a
    // loss, and the diagnostics surface it as a reset of stored
    // configuration. With the FC supported and RC current, the set is
    // exactly the two store rows.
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

    // --- E2: a bridge in service ------------------------------------------------
    //
    // Both documents committed twice, as a bridge that has saved holds them,
    // then loaded by a fresh runtime: the set is empty and the LED would be
    // Normal.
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

    // --- E3: the first Save on a first boot ----------------------------------
    //
    // The page saves a Record Trigger. Out of a Blank store the shipped commit
    // fills both keys, so the configuration is Ok at once; the paired set
    // stays Blank because no camera has been paired. The set is empty.
    {
        // The stores E1b and E2 used are this surface's again, Blank as it
        // loaded them.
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

    // --- E3b: the page's snapshot ------------------------------------------------
    //
    // The document GET /api/status and every SSE frame carry,
    // written by the shipped writer from what this real FC established: its
    // family and version as decoded, RC current or not by the link's own
    // bound, the set as derived, the control just saved. What the page shows
    // is a function of this document and of nothing else it can reach.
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

    // --- E3c: Save Changes ------------------------------------------------------
    //
    // A Save Changes request, built as the form decodes one, is applied through
    // the shipped runtime, and the next snapshot shows the saved control. The hop
    // from the server's task to the loop's is the Setup stage's, which its native
    // suite covers.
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

    // --- E4: RC withheld ---------------------------------------------------------
    //
    // The transmitter goes quiet. What the FC then does is the platform's:
    // Betaflight asserts its RX failsafe flag and the shipped adapter publishes
    // every sample invalid, so the stream is no longer current and NO RC DATA
    // rises with the reason "the FC reports no current receiver data". INAV
    // FREEZES values and the adapter, once qualified, does not read the link
    // flag again, so no per-sample signal exists for it: which NO RC DATA
    // reason INAV shows is an open design question, recorded as such and not
    // as a pass.
    //
    // Betaflight's SITL cannot be put to this either, and its own source says
    // why: src/platform/SIMULATOR/sitl.c's rxRCFrameStatus() returns
    // RX_FRAME_COMPLETE on every call, and src/main/rx/rx.c's rxFrameCheck()
    // takes that word for RX_PROVIDER_UDP, so rxSignalReceived is set true on
    // every cycle whether or not a packet arrived; failsafeOnValidDataFailed()
    // never runs and ARMING_DISABLED_RX_FAILSAFE is never set. The stimulus
    // is still withheld and the FC still asked, because a guard that DID
    // assert would falsify that reading and must not be hidden behind it.
    const uint32_t sentBefore = rig.rc.framesSent();
    rig.rc.hold(true);
    const uint32_t fedHeld = feedFor(rig, 3500);
    deriveNow(rig, inService);
    const bool rcWasCurrent = rig.link.rcCurrent(hostMillis());
    const uint32_t sentHeld = rig.rc.framesSent() - sentBefore;

    // What the shipped stack did, read before either platform is named: the
    // condition up with its reason and nothing else. Where it is, the subtest
    // is recorded on either FC; only a non-result is classified by platform,
    // so an adapter that learns to report it is seen and not filed as n/a.
    const Diagnostics::Active *raised = inService.set.find(Condition::NoRcData);
    const bool rose = !rcWasCurrent && raised != nullptr &&
                      raised->detail == (uint8_t)NoRcDataWhy::FcReportsNone &&
                      inService.set.count() == 1;
    if (sentHeld != 0)
    {
        // The hold leaked: whatever the FC did, it was not asked the question.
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
        // RC went stale and the derivation did not say so: it must raise NO RC
        // DATA with the FC-reports-none reason, and nothing else.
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

    // --- E5: Setup entry by button, the FC disarmed -----------------------------
    //
    // The whole shipped path: the capture, the one reading request, the link
    // taking the FC's DISARMED, the acceptance, and the entry record --
    // the authority and the reading Bridge Status will show.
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

        // The same record on Bridge Status, as the page reads it.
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

    // --- E6: Setup entry by button, the FC armed --------------------------------
    //
    // The FC decides whether it arms (the qualification phase's rule: the
    // harness never touches arming-disable state). Where it does, a request is
    // rejected SETUP:ARM through the same reading path; where it will not,
    // that is the platform's answer and the subtest is not exercised.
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

    // Keep pumping for the remainder of the budget so a late fault -- a
    // simulator that dies, a continuity loss -- is seen rather than missed by
    // exiting the moment the last subtest passed.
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

    // What the STIMULUS did, on its own socket. Without this the arming subtest
    // cannot tell "RC flowed and the FC refused" from "RC never flowed at all",
    // and those are completely different findings: the first is a fact about the
    // flight controller, the second a fault in this harness. A run that reports
    // a refusal without showing the RC that provoked it is not evidence.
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

    // A limitation is named in the verdict line, not left for a reader to spot
    // in the rows above. "clean" must never be printed over a run that could
    // not exercise part of what it set out to: the whole value of this tier is
    // that it says what it actually established.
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

    // 0 clean, 1 rejected, 2 usage, 3 void, 4 incomplete. INCOMPLETE is not a
    // success: the orchestrator must not file a record claiming a pass, and a
    // caller that only checks for zero is told something is missing.
    return failed != 0 ? 1 : (limited != 0 ? 4 : 0);
}
