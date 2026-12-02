#pragma once

// The local input and the indicator pin, from the generated target header.

// Defined only on a target with CB_LOCAL_INPUT.
void boardButtonBegin();
bool boardButtonAsserted();

// A single-colour part lights for any channel; only a change is written.
void boardLedBegin();
void boardLed(bool red, bool green, bool blue);
