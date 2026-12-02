#pragma once

// De-energizes every declined peripheral (radios included: not driving a chip
// does not disconnect it) before the MSP UART starts.
void boardQuiesce();
