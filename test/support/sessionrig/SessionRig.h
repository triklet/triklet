#pragma once

#include <unity.h>

#include "CameraTask.h"

template <typename Driver>
struct SessionRig
{
    Driver driver;
    CameraOps ops;
    CameraRecord record;
    const uint8_t session;

    SessionRig(uint8_t session, uint8_t slot, CameraModel model, const BleBond &bond, bool attached = true)
        : driver(), ops(), record(), session(session)
    {
        ops.begin();
        driver.begin();
        if (attached)
        {
            driver.attach(ops, session);
        }
        record.slot = slot;
        record.model = model;
        record.bondLen = bond.pack(record.bond);
    }

    bool take(CameraOp &op) { return ops.receive(op, 0); }

    void dialled()
    {
        CameraOp op;
        TEST_ASSERT_TRUE(take(op));
        TEST_ASSERT_EQUAL(CameraOp::Kind::Connect, op.kind);
        TEST_ASSERT_EQUAL_UINT8(session, op.session);
        driver.link().dial(op.attempt);
        TEST_ASSERT_TRUE(driver.link().adopt(0));
    }

    uint8_t written(uint32_t at, CameraOp *last = nullptr)
    {
        CameraOp op;
        uint8_t n = 0;
        while (take(op))
        {
            if (op.kind == CameraOp::Kind::Disconnect || op.kind == CameraOp::Kind::Connect)
            {
                continue;
            }
            driver.link().wrote(commandOf(op), true, at);
            if (last != nullptr)
            {
                *last = op;
            }
            n++;
        }
        return n;
    }
};
