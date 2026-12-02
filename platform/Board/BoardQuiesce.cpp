#include <Arduino.h>
#include <array>
#include <stdint.h>

#include "generated/target.h"
#include "BoardQuiesce.h"

namespace
{

struct QuiesceStep
{
    uint8_t pin;
    uint8_t level;
};

// The target compiler's ordered table: resets, enables, analog and
// antenna control, chip selects, then target actions.
constexpr std::array<QuiesceStep, CB_QUIESCE_COUNT> kSteps = {{CB_QUIESCE_STEPS}};

} // namespace

void boardQuiesce()
{
    for (const QuiesceStep &s : kSteps)
    {
        pinMode(s.pin, OUTPUT);
        digitalWrite(s.pin, s.level ? HIGH : LOW);
    }
}
