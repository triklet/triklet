#pragma once

#include <stdint.h>

#include "SetupRequest.h"

class ControlsForm
{
public:
    static const uint8_t kActions = kControlActions;
    static const uint8_t kFieldsPerControl = 7;
    static const uint8_t kKeys = 1 + kActions * kFieldsPerControl;

    ControlsForm();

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
