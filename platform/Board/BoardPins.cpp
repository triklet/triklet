#include <Arduino.h>
#include <stdint.h>

#include "generated/target.h"
#include "BoardPins.h"

#if defined(CB_INDICATOR_KIND_WS2812_GRB)
#include "esp32-hal-rgb-led.h"
#endif

namespace
{

// -1 means nothing written yet, so the first call always reaches the hardware.
int8_t gLastLed = -1;

} // namespace

#if CB_LOCAL_INPUT
void boardButtonBegin()
{
    pinMode(CB_LOCAL_INPUT_PIN, CB_LOCAL_INPUT_PULLUP ? INPUT_PULLUP : INPUT);
}

bool boardButtonAsserted()
{
    const int level = digitalRead(CB_LOCAL_INPUT_PIN);
    return CB_LOCAL_INPUT_ACTIVE_LOW ? level == LOW : level == HIGH;
}
#endif

void boardLedBegin()
{
#if defined(CB_INDICATOR_KIND_GPIO)
    pinMode(CB_INDICATOR_PIN, OUTPUT);
#endif
}

void boardLed(bool red, bool green, bool blue)
{
    // Write only on a change: rgbLedWrite() waits for tx done and blocks the
    // task (driver/rmt.h), loop time not spent draining the FC's UART. A bench
    // spike timed it.
    const int8_t led = (int8_t)((red ? 4 : 0) | (green ? 2 : 0) | (blue ? 1 : 0));
    if (led == gLastLed)
    {
        return;
    }
    gLastLed = led;

#if defined(CB_INDICATOR_KIND_GPIO)
#if defined(CB_INDICATOR_ACTIVE_LOW) && CB_INDICATOR_ACTIVE_LOW
    digitalWrite(CB_INDICATOR_PIN, led != 0 ? LOW : HIGH);
#else
    digitalWrite(CB_INDICATOR_PIN, led != 0 ? HIGH : LOW);
#endif
#elif defined(CB_INDICATOR_KIND_WS2812_GRB)
    // rgbLedWrite() takes RGB and emits GRB itself; _grb names the part.
    const uint8_t v = (uint8_t)CB_INDICATOR_ON_LEVEL;
    rgbLedWrite(CB_INDICATOR_PIN, red ? v : 0, green ? v : 0, blue ? v : 0);
#else
#error "target defines no indicator_kind this backend implements"
#endif
}
