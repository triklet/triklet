#pragma once

#include <stddef.h>
#include <stdint.h>

// The platform's updater, as the transaction asks it. Ota implements
// these on the device; the native suite implements them with a fake.

// Opens the inactive slot. The size is not asked for: an image too large for
// the slot fails where it stops fitting, with the updater's reason.
bool updaterBegin();
bool updaterWrite(const uint8_t *data, size_t len);
// Checks the image as stored and, only if it passes, selects it for the next
// start. One call; the bridge makes no check of its own.
bool updaterFinish();
// Gives up whatever is open. Nothing is selected.
void updaterAbort();

// The first sixteen are the updater's own errors one for one; NoMemory and
// Unknown cover what it reports otherwise; the last two are the transaction's.
enum class UpdateFailure : uint8_t
{
    Write,
    Erase,
    Read,
    Space,
    Size,
    Stream,
    Md5,
    MagicByte,
    Activate,
    NoPartition,
    BadArgument,
    Abort,
    Decrypt,
    Sign,
    Sha256,
    Sha512,
    NoMemory,
    Unknown,
    Interrupted,
    Empty,
};

inline const char *updateFailureName(UpdateFailure f)
{
    switch (f)
    {
    case UpdateFailure::Write:
        return "Write";
    case UpdateFailure::Erase:
        return "Erase";
    case UpdateFailure::Read:
        return "Read";
    case UpdateFailure::Space:
        return "Space";
    case UpdateFailure::Size:
        return "Size";
    case UpdateFailure::Stream:
        return "Stream";
    case UpdateFailure::Md5:
        return "Md5";
    case UpdateFailure::MagicByte:
        return "MagicByte";
    case UpdateFailure::Activate:
        return "Activate";
    case UpdateFailure::NoPartition:
        return "NoPartition";
    case UpdateFailure::BadArgument:
        return "BadArgument";
    case UpdateFailure::Abort:
        return "Abort";
    case UpdateFailure::Decrypt:
        return "Decrypt";
    case UpdateFailure::Sign:
        return "Sign";
    case UpdateFailure::Sha256:
        return "Sha256";
    case UpdateFailure::Sha512:
        return "Sha512";
    case UpdateFailure::NoMemory:
        return "NoMemory";
    case UpdateFailure::Unknown:
        return "Unknown";
    case UpdateFailure::Interrupted:
        return "Interrupted";
    case UpdateFailure::Empty:
        return "Empty";
    }
    return "?";
}

// The updater's last failure.
UpdateFailure updaterFailure();
