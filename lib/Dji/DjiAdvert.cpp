#include "DjiAdvert.h"

#include "CameraAdvert.h"
#include "CameraDriver.h"
#include "CameraProfile.h"

bool djiAdvertisedModel(const uint8_t *md, uint8_t len, uint8_t &model)
{
    if (!advertCompanyIs(md, len, kDjiCompanyIdLo, kDjiCompanyIdHi) || len < 3)
    {
        return false;
    }
    model = md[2];
    return true;
}

AdvertIdentity djiAdvertIdentity(const AdvertFacts &f)
{
    uint8_t byte = 0;
    if (!djiAdvertisedModel(f.mfr, f.mfrLen, byte))
    {
        return AdvertIdentity();
    }
    const CameraModel m = cameraModelAdvertised(CameraMaker::Dji, byte);
    if (m == CameraModel::Unknown)
    {
        return AdvertIdentity();
    }
    const bool speaks = cameraModelFacts(m).protocol != CameraProtocol::None;
    return speaks && !f.advertises(kDjiServiceUuid16) ? AdvertIdentity() : AdvertIdentity(CameraMaker::Dji, m);
}

bool djiDumlFrameLength(const uint8_t *data, uint16_t len, uint16_t &total)
{
    if (data == nullptr || len < 3 || data[0] != kDjiDumlMagic)
    {
        return false;
    }
    total = (uint16_t)(data[1] | ((uint16_t)(data[2] & 0x03) << 8));
    return total >= 3;
}
