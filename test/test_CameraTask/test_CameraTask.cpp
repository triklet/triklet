// The camera task's native case: the loop runs against a camera task whose
// session blocks inside a connect, and the loop never does. Two real threads;
// the loop's side is the command queue's send and nothing else.

#include <unity.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

#include "CameraTask.h"

namespace
{

using Clock = std::chrono::steady_clock;

// Far longer than either thread needs, so only a camera task that never gets
// there runs it out.
const std::chrono::seconds kDeadline(10);

// A session whose connect holds the camera task until the test lets it go.
struct BlockingSession : BleSession
{
    std::mutex m;
    std::condition_variable cv;
    bool released = false;
    std::atomic<bool> inConnect{false};
    std::atomic<int> ran{0};
    std::atomic<int> steps{0};
    CameraOp last{};

    void workerStep() override { steps++; }

    void doConnect(const CameraOp &op) override
    {
        inConnect = true;
        std::unique_lock<std::mutex> lock(m);
        cv.wait(lock, [this] { return released; });
        inConnect = false;
        last = op;
        ran++;
    }

    void doDisconnect() override { ran++; }
    bool dialOvertaken() const override { return false; }

    void release()
    {
        {
            std::lock_guard<std::mutex> lock(m);
            released = true;
        }
        cv.notify_all();
    }
};

CameraOp connectOp(uint8_t attempt)
{
    return CameraOp::connect(BleBond(), attempt, 0);
}

// Yields until `done` holds; false when the deadline passes first.
template <typename Done>
bool reached(Done done)
{
    const Clock::time_point deadline = Clock::now() + kDeadline;
    while (!done())
    {
        if (Clock::now() >= deadline)
        {
            return false;
        }
        std::this_thread::yield();
    }
    return true;
}

// The camera task's thread and what it reads, outside the case: a failed
// assertion longjmps past the case's destructors, so tearDown joins it.
struct CameraThread
{
    CameraOps ops;
    BlockingSession session;
    BleSession *sessions[1] = {&session};
    std::atomic<bool> stop{false};
    std::thread thread;

    void start()
    {
        ops.begin();
        thread = std::thread([this] {
            while (!stop)
            {
                cameraTaskTurn(ops, sessions, 1, 1);
            }
        });
    }

    // Lets a held connect go and joins; a second call does nothing.
    void finish()
    {
        session.release();
        stop = true;
        if (thread.joinable())
        {
            thread.join();
        }
    }

    ~CameraThread() { finish(); }
};

std::unique_ptr<CameraThread> camera;

} // namespace

void setUp() {}
void tearDown()
{
    camera.reset();
}

void the_loop_keeps_its_pace_while_the_camera_task_blocks_in_a_connect()
{
    camera.reset(new CameraThread);
    CameraOps &ops = camera->ops;
    BlockingSession &session = camera->session;
    camera->start();

    TEST_ASSERT_TRUE(ops.send(connectOp(1)));
    TEST_ASSERT_TRUE_MESSAGE(reached([&] { return session.inConnect.load(); }),
                             "the camera task did not enter the connect");

    // Switches while the connect is held. A post that waited on the camera
    // task could not return before the release below.
    for (uint8_t attempt = 2; attempt < 6; attempt++)
    {
        TEST_ASSERT_TRUE(ops.send((attempt % 2) ? connectOp(attempt) : CameraOp::disconnect()));
    }
    TEST_ASSERT_TRUE(session.inConnect);
    TEST_ASSERT_EQUAL_INT(0, session.ran);

    session.release();
    TEST_ASSERT_TRUE_MESSAGE(reached([&] { return session.ran >= 5; }),
                             "the camera task did not run the five commands");
    camera->finish();
    TEST_ASSERT_EQUAL_UINT8(5, session.last.attempt);
    TEST_ASSERT_EQUAL_UINT32(0, ops.dropped());
}

void a_command_for_no_session_is_not_run()
{
    BlockingSession session;
    BleSession *sessions[] = {&session};
    CameraOps ops;
    ops.begin();
    CameraOp o = CameraOp::disconnect();
    o.session = 1;
    TEST_ASSERT_TRUE(ops.send(o));
    cameraTaskTurn(ops, sessions, 1, 0);
    TEST_ASSERT_EQUAL_INT(0, session.ran);
    TEST_ASSERT_EQUAL_INT(1, session.steps);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_loop_keeps_its_pace_while_the_camera_task_blocks_in_a_connect);
    RUN_TEST(a_command_for_no_session_is_not_run);
    return UNITY_END();
}
