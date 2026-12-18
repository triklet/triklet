#include "CameraDriver.h"

#include "CameraProfile.h"

bool CameraDriver::canServe(const CameraRecord &record) const
{
    const CameraProtocol spoken = protocol();
    return spoken != CameraProtocol::None && cameraModelFacts(record.model).protocol == spoken;
}
