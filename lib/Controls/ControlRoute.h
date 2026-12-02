#pragma once

// Whether control events reach the camera; Setup reaches a camera only where
// flight would. setupLive: SETUP with an active camera and no Identify running.
// With the camera function off a press is never attempted, so no failed command
// is recorded.
inline bool controlsRouteOpen(bool run, bool setupLive, bool fcPermitted, bool cameraOn)
{
    return (run || setupLive) && fcPermitted && cameraOn;
}
