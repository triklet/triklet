#pragma once

inline bool controlsRouteOpen(bool run, bool setupLive, bool fcPermitted, bool cameraOn)
{
    return (run || setupLive) && fcPermitted && cameraOn;
}
