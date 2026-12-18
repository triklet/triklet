#pragma once

#include <stddef.h>

#include "RtosLock.h"
#include "RtosWord.h"

template <typename Request>
class HeldRequest
{
public:
    template <typename Response>
    void hold(Request *r, RtosLock &lock, Response *response)
    {
        request_.set(r);
        lock_ = &lock;
        r->onDisconnect([this, r]() {
            RtosLock::Held gone(*lock_);
            if (request_.get() == r)
            {
                request_.set(nullptr);
            }
        });
        r->send(response);
    }

    Request *get() const { return request_.get(); }

    void release() { request_.set(nullptr); }

private:
    RtosWord<Request *> request_{nullptr};
    RtosLock *lock_ = nullptr;
};

template <typename Request, size_t N>
class HeldRequests
{
public:
    HeldRequest<Request> *free()
    {
        for (HeldRequest<Request> &slot : slots_)
        {
            if (slot.get() == nullptr)
            {
                return &slot;
            }
        }
        return nullptr;
    }

    HeldRequest<Request> *begin() { return slots_; }
    HeldRequest<Request> *end() { return slots_ + N; }

private:
    HeldRequest<Request> slots_[N];
};
