#include "CamerasForm.h"

#include <string.h>

namespace
{

const uint8_t kName = 1u << 0;
const uint8_t kOsd = 1u << 1;
const uint8_t kRank = 1u << 2;
const uint8_t kRow = kName | kOsd | kRank;

// `prefix` then one slot digit and nothing else.
uint8_t slotOf(const char *key, const char *prefix)
{
    const size_t n = strlen(prefix);
    uint8_t slot;
    return strncmp(key, prefix, n) == 0 && parseCameraSlot(key + n, slot) ? slot : 0;
}

} // namespace

bool parseCameraSlot(const char *text, uint8_t &out)
{
    if (text == nullptr || text[0] < '1' || text[0] > '0' + kCameraSlots || text[1] != 0)
    {
        return false;
    }
    out = (uint8_t)(text[0] - '0');
    return true;
}

CamerasForm::CamerasForm()
    : fields_(), seen_() {}

bool CamerasForm::set(const char *key, const char *value)
{
    if (key == nullptr || value == nullptr)
    {
        return false;
    }

    const size_t len = strlen(value);
    uint8_t slot;
    uint8_t bit;
    if ((slot = slotOf(key, "name")) != 0)
    {
        if (len > kCameraNameChars)
        {
            return false;
        }
        for (size_t i = 0; i < len; i++)
        {
            if ((unsigned char)value[i] < 0x20 || value[i] == 0x7F)
            {
                return false;
            }
        }
        CameraFields &f = fields_.slots[slot - 1];
        memset(f.cameraName, 0, sizeof f.cameraName);
        memcpy(f.cameraName, value, len);
        bit = kName;
    }
    else if ((slot = slotOf(key, "osd")) != 0)
    {
        if (len > kCameraOsdNameChars)
        {
            return false;
        }
        CameraFields &f = fields_.slots[slot - 1];
        memset(f.osdName, 0, sizeof f.osdName);
        for (size_t i = 0; i < len; i++)
        {
            const char c = value[i];
            f.osdName[i] = (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
        }
        bit = kOsd;
    }
    else if ((slot = slotOf(key, "rank")) != 0)
    {
        // A rank is 1..8, as a slot is.
        if (!parseCameraSlot(value, fields_.slots[slot - 1].priorityRank))
        {
            return false;
        }
        bit = kRank;
    }
    else
    {
        return false;
    }

    seen_[slot - 1] |= bit;
    fields_.slots[slot - 1].present = true;
    return true;
}

bool CamerasForm::complete() const
{
    bool any = false;
    for (uint8_t i = 0; i < kCameraSlots; i++)
    {
        if (seen_[i] == 0)
        {
            continue;
        }
        if (seen_[i] != kRow)
        {
            return false;
        }
        any = true;
    }
    return any;
}

void CamerasForm::into(SetupRequest &req) const
{
    req.kind = SetupRequest::Kind::SaveCameras;
    req.cameras = fields_;
}
