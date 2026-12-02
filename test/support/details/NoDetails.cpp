#include "NoDetails.h"

#include "CameraDetails.h"

uint8_t detailsEnteredSetup = 0;

// Camera's detail functions as the native suites bind them: what is learned is
// dropped, so every connection would discover. No suite dials a GoPro; DetailStore has
// test_detailstore of its own.
bool cameraStoredDetails(const CameraRecord &, CameraDetails &)
{
    return false;
}

void cameraLearnedDetails(uint8_t, const CameraDetails &) {}

void cameraDetailsEnterSetup()
{
    detailsEnteredSetup++;
}
