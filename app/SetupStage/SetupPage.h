#pragma once

#include <stdint.h>

#include "SetupRequest.h"

bool setupStageReceive(const SetupRequest &r);

void setupNoteIdentifyLease(uint32_t at);

bool setupTakeReply(SetupReply &out);

struct SetupDocument
{
    uint16_t length;
    uint32_t seq;
    uint32_t generation;
    RouteError why;
};
SetupDocument setupDocument();

uint16_t setupDocumentRead(uint32_t generation, uint16_t from, char *out, uint16_t cap);

void setupDocumentHold(bool held);

bool setupStageFailed();
