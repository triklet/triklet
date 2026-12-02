#include "SetupRequest.h"

#include <initializer_list>
#include <string.h>

#include "JsonOut.h"
#include "TextCopy.h"

namespace
{

const char kHex[] = "0123456789abcdef";

int8_t nibble(char c)
{
    if (c >= '0' && c <= '9')
        return (int8_t)(c - '0');
    if (c >= 'a' && c <= 'f')
        return (int8_t)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F')
        return (int8_t)(c - 'A' + 10);
    return -1;
}

// A commit's result as the request's answer.
SetupReply replyOf(const CommitResult &c)
{
    SetupReply rep;
    rep.status = c.status;
    rep.verdict = c.verdict;
    return rep;
}

} // namespace

void writeBondId(const BleBond &b, char *out)
{
    for (uint8_t i = 0; i < 6; i++)
    {
        out[2 * i] = kHex[b.addr[i] >> 4];
        out[2 * i + 1] = kHex[b.addr[i] & 0x0F];
    }
    out[kBondIdChars - 2] = '-';
    out[kBondIdChars - 1] = kHex[b.type & 0x0F];
    out[kBondIdChars] = 0;
}

bool parseBondId(const char *text, BleBond &out)
{
    if (text == nullptr || strnlen(text, kBondIdChars + 1) != kBondIdChars ||
        text[kBondIdChars - 2] != '-')
    {
        return false;
    }
    BleBond b;
    for (uint8_t i = 0; i < 6; i++)
    {
        const int8_t hi = nibble(text[2 * i]);
        const int8_t lo = nibble(text[2 * i + 1]);
        if (hi < 0 || lo < 0)
            return false;
        b.addr[i] = (uint8_t)((hi << 4) | lo);
    }
    const int8_t t = nibble(text[kBondIdChars - 1]);
    if (t < 0 || t > 3)
    {
        return false;
    }
    b.type = (uint8_t)t;
    out = b;
    return true;
}

bool parseFormBool(const char *s, bool &out)
{
    if (s == nullptr)
    {
        return false;
    }
    if (strcmp(s, "true") == 0 || strcmp(s, "1") == 0)
    {
        out = true;
        return true;
    }
    if (strcmp(s, "false") == 0 || strcmp(s, "0") == 0)
    {
        out = false;
        return true;
    }
    return false;
}

bool parseSetupSsid(const char *text, char out[kSetupSsidChars + 1])
{
    if (text == nullptr || strlen(text) > kSetupSsidChars)
    {
        return false;
    }
    copyBounded(out, text, kSetupSsidChars);
    return true;
}

bool parseControlAction(const char *text, ControlAction &out)
{
    if (text == nullptr)
    {
        return false;
    }
    for (uint8_t i = 0; i < kControlActions; i++)
    {
        if (strcmp(text, controlActionName((ControlAction)i)) == 0)
        {
            out = (ControlAction)i;
            return true;
        }
    }
    return false;
}

SetupReply applySetupRequest(ConfigRuntime &rt, const SetupRequest &r)
{
    SetupReply rep;
    switch (r.kind)
    {
    case SetupRequest::Kind::None:
    case SetupRequest::Kind::DiscoveryStart:
    case SetupRequest::Kind::DiscoveryClose:
    case SetupRequest::Kind::Pair:
    case SetupRequest::Kind::RemoveCamera:  // the camera stack's, with the set and the link
    case SetupRequest::Kind::IdentifyStart: // the session's: Identify writes no configuration
    case SetupRequest::Kind::IdentifyCancel:
    // Factory Reset is no commit: it erases both stores under the runtime.
    case SetupRequest::Kind::FactoryReset:
        rep.status = CommitStatus::Invalid;
        return rep;

    case SetupRequest::Kind::SaveCameras: {
        ConfigDocument doc = rt.document();
        for (uint8_t i = 0; i < kCameraSlots; i++)
        {
            const CameraFields &f = r.cameras.slots[i];
            if (!f.present)
            {
                continue;
            }
            CameraConfig &c = doc.cameras[i];
            c.slot = (uint8_t)(i + 1);
            memcpy(c.cameraName, f.cameraName, sizeof c.cameraName);
            memcpy(c.osdName, f.osdName, sizeof c.osdName);
            c.priorityRank = f.priorityRank;
        }
        return replyOf(rt.commit(doc));
    }

    case SetupRequest::Kind::SaveControls: {
        ConfigDocument doc = rt.document();
        r.controls.applyTo(doc.bridge);
        return replyOf(rt.commit(doc));
    }

    // The Config tab's Save Changes: one commit, nothing told. The FC
    // link reads the send preference every pass; the camera function
    // is read once at boot; the AP keeps its raised name until the
    // next Setup entry.
    case SetupRequest::Kind::SaveConfig: {
        ConfigDocument doc = rt.document();
        r.config.applyTo(doc.bridge);
        return replyOf(rt.commit(doc));
    }
    }
    rep.status = CommitStatus::Invalid;
    return rep;
}

uint16_t writeReplyJson(const SetupReply &r, char *buf, uint16_t cap)
{
    JsonOut j(buf, cap);
    j.beginObject();
    j.key("ok");
    j.boolean(r.ok());
    if (r.refusal != SetupRefusal::None)
    {
        j.key("refused");
        j.str(setupRefusalName(r.refusal));
        j.endObject();
        return j.ok() ? j.length() : 0;
    }
    j.key("status");
    j.str(commitStatusName(r.status));
    if (!r.ok())
    {
        j.key("field");
        j.str(configFieldName(r.verdict.field));
        j.key("reason");
        j.str(configReasonName(r.verdict.reason));
        j.key("slot");
        j.integer(r.verdict.slot);
        if (r.verdict.holder != 0)
        {
            j.key("holder");
            j.integer(r.verdict.holder);
        }
    }
    j.endObject();
    return j.ok() ? j.length() : 0;
}

void writeAnswerJson(bool ok, const char *error, char *buf, uint16_t cap)
{
    JsonOut j(buf, cap);
    j.beginObject();
    j.key("ok");
    j.boolean(ok);
    if (error != nullptr)
    {
        j.key("error");
        j.str(error);
    }
    j.endObject();
}
