#include "ControlsForm.h"

#include <initializer_list>
#include <string.h>

#include "ControlSample.h"
#include "SetupRequest.h" // parseFormBool, shared with the server's own fields

namespace
{

// Decimal, unsigned, bounded: the whole string and nothing else.
bool decodeUnsigned(const char *s, unsigned long max, unsigned long &out)
{
    if (s == nullptr || *s == 0)
    {
        return false;
    }
    unsigned long v = 0;
    for (; *s; s++)
    {
        if (*s < '0' || *s > '9')
        {
            return false;
        }
        v = v * 10 + (unsigned long)(*s - '0');
        if (v > max)
        {
            return false;
        }
    }
    out = v;
    return true;
}

bool decodeKind(const char *s, ControlKind &out)
{
    for (ControlKind k : {ControlKind::Trigger, ControlKind::Switch, ControlKind::Selector})
    {
        if (strcmp(s, controlKindName(k)) == 0)
        {
            out = k;
            return true;
        }
    }
    return false;
}

// The per-control fields, in the order their bits are numbered.
enum Field : uint8_t
{
    kKind,
    kAux,
    kMin,
    kMax,
    kBoundary,
    kCycleLow,
    kBoundary2,
    kFieldCount,
};

// Bit 0 is `modes`; the controls' fields follow it, action by action.
const uint8_t kModesBit = 0;

} // namespace

ControlsForm::ControlsForm()
    : fields_(), seen_(0) {}

bool ControlsForm::set(const char *key, const char *value)
{
    if (key == nullptr || value == nullptr)
    {
        return false;
    }
    if (strcmp(key, "modes") == 0)
    {
        unsigned long v;
        if (!decodeUnsigned(value, 0xFFFF, v))
        {
            return false;
        }
        fields_.enabledModes = (uint16_t)v;
        seen_ |= 1ul << kModesBit;
        return true;
    }

    static_assert(kFieldCount == kFieldsPerControl, "the header's count is the enum's");
    for (uint8_t a = 0; a < kActions; a++)
    {
        const ControlAction action = (ControlAction)a;
        const char *name = controlActionName(action);
        const size_t n = strlen(name);
        if (strncmp(key, name, n) == 0 && key[n] == '.')
        {
            return setControl(controlOf(fields_, action), a, key + n + 1, value);
        }
    }
    return false;
}

bool ControlsForm::setControl(ControlConfig &c, uint8_t action, const char *field, const char *value)
{
    unsigned long v;
    uint8_t f;
    if (strcmp(field, "kind") == 0)
    {
        if (!decodeKind(value, c.kind))
            return false;
        f = kKind;
    }
    else if (strcmp(field, "aux") == 0)
    {
        if (!decodeUnsigned(value, ControlSample::kMaxAux, v))
            return false;
        c.aux = (uint8_t)v;
        f = kAux;
    }
    else if (strcmp(field, "min") == 0)
    {
        if (!decodeUnsigned(value, 0xFFFF, v))
            return false;
        c.range.min = (uint16_t)v;
        f = kMin;
    }
    else if (strcmp(field, "max") == 0)
    {
        if (!decodeUnsigned(value, 0xFFFF, v))
            return false;
        c.range.max = (uint16_t)v;
        f = kMax;
    }
    else if (strcmp(field, "boundary") == 0)
    {
        if (!decodeUnsigned(value, 0xFFFF, v))
            return false;
        c.boundaryUs = (uint16_t)v;
        f = kBoundary;
    }
    else if (strcmp(field, "cycleLow") == 0)
    {
        if (!parseFormBool(value, c.cycleLow))
            return false;
        f = kCycleLow;
    }
    else if (strcmp(field, "boundary2") == 0)
    {
        if (!decodeUnsigned(value, 0xFFFF, v))
            return false;
        c.boundary2Us = (uint16_t)v;
        f = kBoundary2;
    }
    else
    {
        return false;
    }
    seen_ |= 1ul << (kModesBit + 1 + action * kFieldCount + f);
    return true;
}

void ControlsForm::into(SetupRequest &req) const
{
    req.kind = SetupRequest::Kind::SaveControls;
    req.controls = fields_;
}
