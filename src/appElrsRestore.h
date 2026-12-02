#pragma once

// Taken ExpressLRS restore trigger: announce the hardware target name
// (CB_ELRS_TARGET_NAME) so a flasher's wrong-image check runs, then serve the
// host, writing an application slot only. Does not return.
void elrsBeginSerialUpdate();
