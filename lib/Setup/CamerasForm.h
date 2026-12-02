#pragma once

#include <stdint.h>

#include "SetupRequest.h"

// The Cameras tab's Save Changes body. Keys per row: `name<slot>`,
// `osd<slot>`, `rank<slot>`, slot 1..8; a row is all three or refused. Name at
// most 20 bytes, no control character; OSD name uppercased, at most four
// characters (the rest is ConfigValidate's at commit).

// Exactly one digit 1..8.
bool parseCameraSlot(const char *text, uint8_t &out);

class CamerasForm
{
public:
    CamerasForm();

    // False for an unknown key or a bad value; fields are then unchanged.
    bool set(const char *key, const char *value);

    // At least one row, and every row the form started carries all three keys.
    bool complete() const;

    const CamerasFields &fields() const { return fields_; }
    void into(SetupRequest &req) const;

private:
    CamerasFields fields_;
    uint8_t seen_[kCameraSlots]; // a bit per key: name, osd, rank
};
