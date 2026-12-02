#pragma once

#include <stdint.h>

#include "SetupRequest.h"

// What a host's Setup page reaches on the stage: the requests and the lease it
// posts, the replies it answers with, the document it sends and whether that
// document could be had. Loop task unless stated.

// Any task. Applied by the next pass; false while one is waiting.
bool setupStageReceive(const SetupRequest &r);

// Any task. The lease is not an operation, so no operation refuses it; the
// next pass applies the newest stamp.
void setupNoteIdentifyLease(uint32_t at);

// True once per applied request, with its reply.
bool setupTakeReply(SetupReply &out);

// Uncopied; `seq` lets each publication be streamed once.
const char *setupPublishedJson(uint16_t &len, uint32_t &seq);

// Any task. The last published document, malloc'd for the caller to free; null
// with `why`: NotPublished before the first publication, Busy while one is
// being written, NoMemory when the document or its copy could not be had.
char *setupStatusCopy(uint16_t &len, RouteError &why);

// Any task. The document's buffer could not be had; the next publication
// tries again.
bool setupStageFailed();
