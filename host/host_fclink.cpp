#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <chrono>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "FcLink.h"
#include "HostSerialPort.h"
#include "MspClient.h"
#include "MspPayloads.h"
#include "MspPort.h"
#include "Qualification.h"
#include "msp_ids.h"

namespace
{
const uint32_t kHostDeadlineMs = 2000;

const uint32_t kDefaultLinkSeconds = 20;

const uint32_t kSampleEchoMs = 1000;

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

HostSerialPort gSerial;
std::vector<uint8_t> gCaptured;

const char *outcomeName(MspClient::Outcome o)
{
    switch (o)
    {
    case MspClient::Outcome::None:
        return "None";
    case MspClient::Outcome::Answered:
        return "Answered";
    case MspClient::Outcome::Rejected:
        return "Rejected";
    case MspClient::Outcome::TimedOut:
        return "TimedOut";
    case MspClient::Outcome::Unsendable:
        return "Unsendable";
    }
    return "?";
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

struct SweepRow
{
    const MspRead *read;
    MspClient::Outcome outcome;
    uint32_t hostMs;
    std::vector<uint8_t> payload;
    std::vector<uint8_t> wire;
};

bool transact(MspClient &msp, uint16_t cmd, SweepRow &row)
{
    uint32_t now = hostMillis();
    while (msp.msUntilMayRequest(now) > 0)
    {
        yieldMs(1);
        now = hostMillis();
    }

    gCaptured.clear();
    const uint32_t started = now;
    (void)msp.request(cmd, now);

    for (;;)
    {
        now = hostMillis();
        msp.update(now);
        const MspClient::Reply r = msp.take();
        if (r.outcome != MspClient::Outcome::None)
        {
            row.outcome = r.outcome;
            row.hostMs = now - started;
            row.payload.assign(r.payload, r.payload + r.len);
            row.wire = gCaptured;
            return true;
        }
        if (now - started > kHostDeadlineMs + 1000)
        {
            return false;
        }
        yieldMs(1);
    }
}

std::string describe(const SweepRow &row)
{
    const uint8_t *p = row.payload.data();
    const uint8_t len = (uint8_t)row.payload.size();

    if (row.outcome == MspClient::Outcome::Rejected)
    {
        return row.read->id == MSP2_INAV_CUSTOM_OSD_ELEMENTS
                   ? "refused -- the OSD capability probe answered 'no', which is an answer"
                   : "refused by the FC";
    }
    if (row.outcome != MspClient::Outcome::Answered)
    {
        return "";
    }

    switch (row.read->id)
    {
    case MSP_API_VERSION: {
        uint8_t major, minor;
        if (mspDecodeApiVersion(p, len, major, minor))
        {
            return fmt("API %u.%u (protocol byte %u)", major, minor, p[0]);
        }
        break;
    }
    case MSP_FC_VARIANT: {
        char fourcc[4];
        if (mspDecodeFcVariant(p, len, fourcc))
        {
            return fmt("variant %.4s", fourcc);
        }
        break;
    }
    case MSP_FC_VERSION: {
        uint8_t a, b, c;
        if (mspDecodeFcVersion(p, len, a, b, c))
        {
            return fmt("version %u.%u.%u%s", a, b, c,
                       len > 3 ? " (+ trailing bytes)" : "");
        }
        break;
    }
    case MSP_STATUS: {
        BfStatus s;
        if (mspDecodeBfStatus(p, len, s))
        {
            return fmt("arming-disable 0x%08lx%s, flight-mode 0x%08lx, count byte at 15 = %u",
                       (unsigned long)s.armingDisableFlags,
                       s.rxFailsafeAsserted() ? " [RX_FAILSAFE]" : "",
                       (unsigned long)s.flightModeFlags, len > 15 ? p[15] : 0);
        }
        return fmt("%u bytes -- not the Betaflight layout the bridge decodes "
                   "(INAV's legacy form; the INAV poll reads MSP2_INAV_STATUS)",
                   len);
    }
    case MSP2_INAV_STATUS: {
        InavStatus s;
        if (mspDecodeInavStatus(p, len, s))
        {
            return fmt("arming 0x%08lx%s%s", (unsigned long)s.armingFlags,
                       s.armed() ? " [ARMED]" : "",
                       s.rcLinkDisabled() ? " [RC_LINK disabled]" : "");
        }
        break;
    }
    case MSP_RC: {
        uint16_t values[ControlSample::kMaxChannels];
        uint8_t count;
        if (mspDecodeRc(p, len, values, ControlSample::kMaxChannels, count))
        {
            std::string s = fmt("%u channels:", count);
            for (uint8_t i = 0; i < count; i++)
            {
                s += fmt("%s%u", i == ControlSample::kFirstAuxIndex ? " |" : "", values[i]);
                s += " ";
            }
            return s;
        }
        break;
    }
    case MSP_FAILSAFE_CONFIG: {
        uint8_t tenths;
        if (mspDecodeFailsafeDelay(p, len, tenths))
        {
            return fmt("failsafe_delay %u.%u s", tenths / 10, tenths % 10);
        }
        break;
    }
    case MSP_BOXIDS:
        return fmt("%u box ids", len);
    case MSP_MODE_RANGES:
        return fmt("%u ranges", len / 4);
    default:
        return fmt("%u bytes", len);
    }
    return fmt("DECODER REFUSED %u bytes", len);
}

std::string hex(const std::vector<uint8_t> &bytes)
{
    std::string s;
    for (size_t i = 0; i < bytes.size(); i++)
    {
        s += fmt("%s%02x", i ? " " : "", bytes[i]);
    }
    return s;
}

struct SweepResult
{
    std::vector<SweepRow> rows;
    uint32_t notAnswered;
    std::string identity;
};

SweepResult sweep(MspClient &msp)
{
    SweepResult out;
    out.notAnswered = 0;

    printf("\n== sweep: %u reads, every request v2-native\n", kMspReadCount);
    printf("   %-30s %-10s %4s %8s  %s\n",
           "command", "outcome", "len", "host-ms", "decoded");

    char fourcc[4] = {'?', '?', '?', '?'};
    uint8_t ver[3] = {0, 0, 0};
    uint8_t api[2] = {0, 0};

    for (uint8_t i = 0; i < kMspReadCount; i++)
    {
        SweepRow row;
        row.read = &kMspReads[i];
        row.outcome = MspClient::Outcome::None;
        row.hostMs = 0;

        if (!transact(msp, row.read->id, row))
        {
            printf("   %-30s HARNESS: the client never terminated this transaction\n", row.read->name);
            out.notAnswered++;
            continue;
        }

        const bool answered = row.outcome == MspClient::Outcome::Answered || row.outcome == MspClient::Outcome::Rejected;
        if (!answered)
        {
            out.notAnswered++;
        }

        const uint8_t *p = row.payload.data();
        const uint8_t len = (uint8_t)row.payload.size();
        if (row.outcome == MspClient::Outcome::Answered)
        {
            if (row.read->id == MSP_FC_VARIANT)
                mspDecodeFcVariant(p, len, fourcc);
            if (row.read->id == MSP_FC_VERSION)
                mspDecodeFcVersion(p, len, ver[0], ver[1], ver[2]);
            if (row.read->id == MSP_API_VERSION)
                mspDecodeApiVersion(p, len, api[0], api[1]);
        }

        printf("   %-30s %-10s %4u %8lu  %s\n", row.read->name,
               outcomeName(row.outcome), len, (unsigned long)row.hostMs,
               describe(row).c_str());

        out.rows.push_back(row);
    }

    out.identity = fmt("%.4s %u.%u.%u API %u.%u", fourcc, ver[0], ver[1], ver[2], api[0], api[1]);

    printf("   framing discards %lu, unmatched replies %lu, not answered %lu\n",
           (unsigned long)msp.decoder().discarded(), (unsigned long)msp.unmatched(),
           (unsigned long)out.notAnswered);

    const bool clean = msp.decoder().discarded() == 0 && msp.unmatched() == 0 && out.notAnswered == 0;
    printf("   SWEEP: %s\n",
           clean ? "clean -- every read answered or refused, nothing discarded or unmatched"
                 : "REJECTED -- read the rows above before reading anything else");
    return out;
}

bool writeCapture(const std::string &dir, const char *port, const SweepResult &r)
{
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    if (ec)
    {
        printf("   capture: cannot create %s\n", dir.c_str());
        return false;
    }

    FILE *index = fopen((dir + "/index.txt").c_str(), "w");
    if (index == nullptr)
    {
        printf("   capture: cannot write %s/index.txt\n", dir.c_str());
        return false;
    }
    fprintf(index, "host_fclink capture -- port %s -- every request v2-native\n", port);
    fprintf(index, "FC as decoded: %s\n", r.identity.c_str());
    fprintf(index, "bytes are the wire between a request going out and its transaction terminating\n\n");

    for (const SweepRow &row : r.rows)
    {
        const std::string name = std::string(row.read->name) + ".bin";
        FILE *f = fopen((dir + "/" + name).c_str(), "wb");
        if (f == nullptr)
        {
            fclose(index);
            printf("   capture: cannot write %s\n", name.c_str());
            return false;
        }
        if (!row.wire.empty())
        {
            fwrite(row.wire.data(), 1, row.wire.size(), f);
        }
        fclose(f);

        fprintf(index, "%s  id 0x%04x  %s  payload %u bytes  -> %s\n",
                row.read->name, row.read->id, outcomeName(row.outcome),
                (unsigned)row.payload.size(), name.c_str());
        fprintf(index, "  %s\n", hex(row.wire).c_str());
    }
    fclose(index);
    printf("   capture: %u replies written under %s\n", (unsigned)r.rows.size(), dir.c_str());
    return true;
}

bool sameSample(const ControlSample &a, const ControlSample &b)
{
    if (a.valid != b.valid || a.count != b.count)
    {
        return false;
    }
    return memcmp(a.values, b.values, sizeof(uint16_t) * a.count) == 0;
}

void echoSample(uint32_t now, const ControlSample &s)
{
    printf("   t=%7lu ms  sample valid=%d count=%u epoch=%lu ", (unsigned long)now,
           s.valid ? 1 : 0, s.count, (unsigned long)s.epoch);
    for (uint8_t i = 0; i < s.count; i++)
    {
        printf("%s%u ", i == ControlSample::kFirstAuxIndex ? "| " : "", s.values[i]);
    }
    printf("\n");
}

void runLink(uint32_t seconds)
{
    MspClient msp(kHostDeadlineMs);
    BetaflightControlPoll bfPoll(msp, kFcPollPeriodMs);
    InavControlPoll inavPoll(msp, kFcPollPeriodMs);
    FcLink link(msp, kFcPollPeriodMs, kStandaloneFcFloors, bfPoll, inavPoll);

    printf("\n== link: FcLink for %lu s at a %lu ms poll period\n", (unsigned long)seconds,
           (unsigned long)kFcPollPeriodMs);

    const uint32_t t0 = hostMillis();
    const uint32_t end = t0 + seconds * 1000;

    FcState lastState = link.state();
    bool lastQualified = link.qualified();
    bool lastPermitted = link.cameraControlPermitted();
    ControlSample last;
    bool haveLast = false;
    uint32_t lastEcho = 0;
    uint32_t samples = 0;

    printf("   t=%7lu ms  state %s\n", (unsigned long)0, fcStateName(lastState));

    while ((int32_t)(hostMillis() - end) < 0)
    {
        const uint32_t now = hostMillis();
        link.update(now);

        const FcState state = link.state();
        if (state != lastState)
        {
            lastState = state;
            printf("   t=%7lu ms  state -> %s", (unsigned long)(now - t0), fcStateName(state));
            if (state != FcState::Identifying)
            {
                char version[24];
                fcVersionText(link.variant(), link.version(), version, sizeof version);
                printf("  %s %s  API %u.%u", variantName(link.variant()), version, link.apiMajor(),
                       link.apiMinor());
            }
            printf("\n");
        }
        if (link.qualified() != lastQualified)
        {
            lastQualified = link.qualified();
            printf("   t=%7lu ms  %s\n", (unsigned long)(now - t0),
                   lastQualified ? "qualified" : "qualification dropped");
        }
        if (link.cameraControlPermitted() != lastPermitted)
        {
            lastPermitted = link.cameraControlPermitted();
            printf("   t=%7lu ms  camera control %s\n", (unsigned long)(now - t0),
                   lastPermitted ? "PERMITTED" : "suppressed");
        }

        ControlSample s;
        if (link.takeSample(s))
        {
            samples++;
            const bool changed = !haveLast || !sameSample(last, s);
            if (changed || now - lastEcho >= kSampleEchoMs)
            {
                echoSample(now - t0, s);
                lastEcho = now;
            }
            last = s;
            haveLast = true;
        }

        yieldMs(1);
    }

    char version[24];
    fcVersionText(link.variant(), link.version(), version, sizeof version);
    printf("   summary: state %s, %s %s API %u.%u, qualified %d, camera control %s, osd %s\n",
           fcStateName(link.state()), variantName(link.variant()), version, link.apiMajor(),
           link.apiMinor(), link.qualified() ? 1 : 0,
           link.cameraControlPermitted() ? "permitted" : "suppressed",
           link.osdCapable() ? "capable" : "not established");
    printf("   %lu samples, %lu continuity losses, %u consecutive timeouts now, %lu unmatched, %lu discards\n",
           (unsigned long)samples, (unsigned long)link.continuityLosses(),
           msp.consecutiveTimeouts(), (unsigned long)msp.unmatched(),
           (unsigned long)msp.decoder().discarded());
}

int usage()
{
    printf("usage: host_fclink <port> [--seconds N] [--capture DIR]\n"
           "  <port>        COM5, or /dev/ttyACM0\n"
           "  --seconds N   run the link for N seconds after the sweep (default %lu; 0 skips it)\n"
           "  --capture DIR write every sweep reply's wire bytes under DIR\n",
           (unsigned long)kDefaultLinkSeconds);
    return 2;
}

} // namespace

bool mspPortWrite(const uint8_t *data, uint8_t len)
{
    return gSerial.write(data, len);
}

uint8_t mspPortRead(uint8_t *dst, uint8_t max)
{
    const uint8_t n = gSerial.read(dst, max);
    gCaptured.insert(gCaptured.end(), dst, dst + n);
    return n;
}

int main(int argc, char **argv)
{
    if (argc < 2)
    {
        return usage();
    }
    const char *portName = argv[1];
    uint32_t seconds = kDefaultLinkSeconds;
    std::string capture;

    for (int i = 2; i < argc; i++)
    {
        if (strcmp(argv[i], "--seconds") == 0 && i + 1 < argc)
        {
            seconds = (uint32_t)strtoul(argv[++i], nullptr, 10);
        }
        else if (strcmp(argv[i], "--capture") == 0 && i + 1 < argc)
        {
            capture = argv[++i];
        }
        else
        {
            return usage();
        }
    }

    printf("host_fclink -- the bridge's FC link on a host, against %s\n", portName);
    printf("Answers what the FC's parser does. Measures nothing: host-ms is USB, not the wire.\n");

    if (!gSerial.open(portName, kFcBaud))
    {
        printf("cannot open %s\n", portName);
        return 2;
    }

    MspClient msp(kHostDeadlineMs);

    yieldMs(250);
    uint32_t stale = 0;
    for (uint8_t buf[64];;)
    {
        const uint8_t n = gSerial.read(buf, sizeof(buf));
        if (n == 0)
            break;
        stale += n;
    }
    if (stale != 0)
    {
        printf("drained %lu stale bytes at open\n", (unsigned long)stale);
    }

    const SweepResult r = sweep(msp);
    const bool clean = msp.decoder().discarded() == 0 && msp.unmatched() == 0 && r.notAnswered == 0;

    if (!capture.empty())
    {
        writeCapture(capture, portName, r);
    }

    if (seconds > 0)
    {
        runLink(seconds);
    }

    return clean ? 0 : 1;
}
