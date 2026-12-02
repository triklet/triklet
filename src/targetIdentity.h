#pragma once

// Magic prefix, target name and NUL; the update's target check finds it in an
// upload stream.
extern const char kTargetMarker[];

// Read out of the marker so every image that reports its name links the marker.
const char *targetName();
