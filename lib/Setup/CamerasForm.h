#pragma once

#include <stdint.h>

#include "SetupRequest.h"

bool parseCameraSlot(const char *text, uint8_t &out);

class CamerasForm
{
public:
    CamerasForm();

    bool set(const char *key, const char *value);

    bool complete() const;

    const CamerasFields &fields() const { return fields_; }
    void into(SetupRequest &req) const;

private:
    CamerasFields fields_;
    uint8_t seen_[kCameraSlots];
};
