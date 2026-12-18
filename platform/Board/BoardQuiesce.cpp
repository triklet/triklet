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
