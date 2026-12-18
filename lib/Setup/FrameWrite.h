#pragma once

#include <stddef.h>
#include <stdint.h>

#include "StreamFrame.h"

enum class Go : uint8_t
{
    Done,
    Going,
    Dead
};

struct Pass
{
    const uint32_t now;
    const bool joinable;
    bool wrote = false;
    bool hold = false;
};

struct FrameRoom
{
    char *window;
    size_t windowBytes;
    size_t unackedMax;
};

template <typename Socket, typename Read>
Go writeFrame(Socket &socket, StreamFrame &frame, const char *head, const char *body, const char *tail, Pass &pass,
              const FrameRoom &room, Read read)
{
    if (!frame.writing())
    {
        return Go::Done;
    }
    bool dead = body == nullptr && frame.stuck(pass.now);
    size_t written = 0;
    while (!dead && frame.writing())
    {
        const size_t space = socket.space();
        const StreamFrame::Span span = frame.next(space, body != nullptr ? space : room.windowBytes, room.unackedMax);
        if (span.count == 0)
        {
            break;
        }
        const char *bytes = (span.part == StreamFrame::Part::Head ? head : tail) + span.offset;
        if (span.part == StreamFrame::Part::Body && body != nullptr)
        {
            bytes = body + span.offset;
        }
        else if (span.part == StreamFrame::Part::Body)
        {
            dead = read(frame.document(), (uint16_t)span.offset, room.window, span.count) != span.count;
            bytes = room.window;
        }
        const size_t n = dead ? 0 : socket.add(bytes, span.count);
        if (n == 0)
        {
            break;
        }
        frame.wrote(n);
        written += n;
    }
    if (written != 0)
    {
        pass.wrote = true;
        (void)socket.send();
    }
    if (dead)
    {
        socket.abort();
        return Go::Dead;
    }
    return frame.writing() ? Go::Going : Go::Done;
}
