#include <atomic>
#include <chrono>
#include <functional>
#include <thread>
#include <unity.h>

#include "HeldRequest.h"

namespace
{

struct Response
{
    int started = 0;
    bool filled = false;
};

struct Request
{
    std::function<void()> gone;
    Response *response = nullptr;
    bool paused = false;
    bool sent = false;
    int sends = 0;

    void onDisconnect(std::function<void()> fn) { gone = fn; }

    void send(Response *r)
    {
        sends++;
        if (sent)
        {
            return;
        }
        response = r;
        if (paused)
        {
            paused = false;
            handled();
        }
    }

    void handled()
    {
        if (!sent && !paused)
        {
            response->started++;
            sent = true;
        }
    }
};

RtosLock lock;

} // namespace

void setUp() {}
void tearDown() {}

static void a_held_request_has_its_response_and_is_found_until_its_client_goes()
{
    HeldRequest<Request> slot;
    TEST_ASSERT_NULL(slot.get());

    Request r;
    Response response;
    slot.hold(&r, lock, &response);
    TEST_ASSERT_FALSE(r.paused);
    TEST_ASSERT_EQUAL_PTR(&response, r.response);
    TEST_ASSERT_EQUAL_PTR(&r, slot.get());

    r.gone();
    TEST_ASSERT_NULL(slot.get());
}

static void the_going_of_a_request_let_go_leaves_the_slot_to_the_next()
{
    HeldRequest<Request> slot;
    Request first;
    Request second;
    Response response;
    slot.hold(&first, lock, &response);
    slot.release();
    TEST_ASSERT_NULL(slot.get());

    slot.hold(&second, lock, &response);
    first.gone();
    TEST_ASSERT_EQUAL_PTR(&second, slot.get());
    second.gone();
    TEST_ASSERT_NULL(slot.get());
}

static void a_table_is_full_only_when_every_slot_is_taken()
{
    HeldRequests<Request, 2> table;
    Request a;
    Request b;
    Response response;
    table.free()->hold(&a, lock, &response);
    table.free()->hold(&b, lock, &response);
    TEST_ASSERT_NULL(table.free());

    size_t held = 0;
    for (HeldRequest<Request> &slot : table)
    {
        held += slot.get() != nullptr;
    }
    TEST_ASSERT_EQUAL_UINT32(2, (uint32_t)held);

    Request c;
    a.gone();
    table.free()->hold(&c, lock, &response);
    for (HeldRequest<Request> &slot : table)
    {
        if (slot.get() == &b)
        {
            slot.release();
        }
    }
    Request d;
    table.free()->hold(&d, lock, &response);
    TEST_ASSERT_NULL(table.free());
}

static void a_client_that_goes_waits_for_the_reader()
{
    HeldRequest<Request> slot;
    Request r;
    Response response;
    slot.hold(&r, lock, &response);

    std::atomic<bool> returned{false};
    std::thread server;
    {
        RtosLock::Held reading(lock);
        server = std::thread([&]() {
            r.gone();
            returned = true;
        });
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        TEST_ASSERT_FALSE(returned);
        TEST_ASSERT_EQUAL_PTR(&r, slot.get());
    }
    server.join();
    TEST_ASSERT_TRUE(returned);
    RtosLock::Held reading(lock);
    TEST_ASSERT_NULL(slot.get());
}

static void a_response_filled_before_the_handler_returns_is_started_once()
{
    HeldRequest<Request> slot;
    Request r;
    Response response;
    slot.hold(&r, lock, &response);
    {
        RtosLock::Held reading(lock);
        Request *const found = slot.get();
        TEST_ASSERT_NOT_NULL(found);
        found->response->filled = true;
        slot.release();
    }
    TEST_ASSERT_EQUAL_INT(0, response.started);
    r.handled();
    TEST_ASSERT_EQUAL_INT(1, response.started);
    TEST_ASSERT_EQUAL_INT(1, r.sends);
    r.handled();
    TEST_ASSERT_EQUAL_INT(1, response.started);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(a_held_request_has_its_response_and_is_found_until_its_client_goes);
    RUN_TEST(the_going_of_a_request_let_go_leaves_the_slot_to_the_next);
    RUN_TEST(a_table_is_full_only_when_every_slot_is_taken);
    RUN_TEST(a_client_that_goes_waits_for_the_reader);
    RUN_TEST(a_response_filled_before_the_handler_returns_is_started_once);
    return UNITY_END();
}
