#include "NoDetails.h"

#include "CameraDetails.h"

uint8_t detailsEnteredSetup = 0;

bool cameraStoredDetails(const CameraRecord &, CameraDetails &)
{
    return false;
}

void cameraLearnedDetails(uint8_t, const CameraDetails &) {}

void cameraDetailsEnterSetup()
{
    detailsEnteredSetup++;
}
