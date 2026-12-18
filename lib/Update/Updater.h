#pragma once

#include <stddef.h>
#include <stdint.h>

bool updaterBegin();
bool updaterWrite(const uint8_t *data, size_t len);
bool updaterFinish();
void updaterAbort();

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

UpdateFailure updaterFailure();
