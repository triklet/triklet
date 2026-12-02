#include "Maintenance.h"

// The wire format, apart from what the device does with a verb: a caller that
// only builds frames links none of the actions.
uint8_t maintEncode(uint8_t verb, const uint8_t *payload, uint8_t len, uint8_t *out, uint8_t cap)
{
    if (len > kMaintMaxPayload || cap < (uint8_t)(kMaintHeaderLen + len + 1))
    {
        return 0;
    }
    uint8_t n = 0;
    for (uint8_t i = 0; i < 4; i++)
        out[n++] = kMaintMagic[i];
    out[n++] = kMaintVersion;
    out[n++] = len;
    out[n++] = verb;
    for (uint8_t i = 0; i < len; i++)
        out[n++] = payload[i];
    out[n] = mspCrc8DvbS2Update(0, out, n);
    return (uint8_t)(n + 1);
}
