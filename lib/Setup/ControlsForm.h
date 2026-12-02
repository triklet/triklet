#pragma once

#include <stdint.h>

#include "SetupRequest.h"

// The Controls tab's Save Changes body. It carries the whole tab and is
// decoded on the server's task alone, so a missing field is refused rather than
// filled from state another task owns. Keys: `modes` (CameraMode bitmask), and
// per control `.kind`, `.aux` (0 unassigned), `.min`, `.max`, `.boundary`,
// `.boundary2` (us), `.cycleLow` (true | false | 1 | 0).
class ControlsForm
{
public:
    static const uint8_t kActions = kControlActions; // record, mode, switchCamera
    static const uint8_t kFieldsPerControl = 7;      // kind, aux, min, max, boundary, cycleLow, boundary2
    static const uint8_t kKeys = 1 + kActions * kFieldsPerControl;

    ControlsForm();

    // False for an unknown key or a bad value; fields are then unchanged.
    bool set(const char *key, const char *value);

    bool complete() const { return seen_ == kAllSeen; }

    const ControlsFields &fields() const { return fields_; }
    void into(SetupRequest &req) const;

private:
    static const uint32_t kAllSeen = (1ul << kKeys) - 1;

    bool setControl(ControlConfig &c, uint8_t action, const char *field, const char *value);

    ControlsFields fields_;
    uint32_t seen_;
};
