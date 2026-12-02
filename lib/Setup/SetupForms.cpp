#include "SetupForms.h"

ConfigForm::ConfigForm()
    : fields_(), seen_(0) {}

bool ConfigForm::take(bool decoded, uint8_t bit)
{
    if (decoded)
    {
        seen_ |= bit;
    }
    return decoded;
}

bool ConfigForm::set(const char *key, const char *value)
{
    if (key == nullptr)
    {
        return false;
    }
    if (strcmp(key, "send") == 0)
    {
        return take(parseFormBool(value, fields_.osdSend), kSend);
    }
    if (strcmp(key, "camera") == 0)
    {
        return take(parseFormBool(value, fields_.cameraFunction), kCamera);
    }
    if (strcmp(key, "lazy") == 0)
    {
        return take(parseFormBool(value, fields_.lazyStart), kLazy);
    }
    if (strcmp(key, "name") == 0)
    {
        return take(parseSetupSsid(value, fields_.setupSsid), kName);
    }
    return false;
}

void ConfigForm::into(SetupRequest &req) const
{
    req.kind = SetupRequest::Kind::SaveConfig;
    req.config = fields_;
}
