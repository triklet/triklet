#include <new>
#include <stdlib.h>
#include <unity.h>

#include "CameraStack.h"
#include "ConfigDefaults.h"
#include "ConfigRuntime.h"
#include "FakeCameraRadio.h"
#include "MemoryBlobStore.h"
#include "ScriptedKeyStore.h"
#include "SetupPage.h"
#include "SetupStage.h"
#include "SnapshotPublish.h"
#include "StoreSeed.h"

namespace
{

bool refuse = false;
uint16_t refused = 0;

void *allocate(size_t n)
{
    if (refuse)
    {
        refused++;
        return nullptr;
    }
    return malloc(n);
}

const uint32_t kPassMs = 10;
uint32_t now = 1000;

ConfigRuntime runtime;
Diagnostics conditions;

const SetupSnapshot *publish()
{
    SnapshotSources src;
    src.mode = BridgeMode::Setup;
    src.target = "native";
    return setupStagePublish(now, src, conditions);
}

} // namespace

void *operator new(size_t n, const std::nothrow_t &) noexcept
{
    return allocate(n);
}

void *operator new[](size_t n, const std::nothrow_t &) noexcept
{
    return allocate(n);
}

bool setupFactoryErase()
{
    return true;
}

void setUp() {}
void tearDown() {}

static void a_session_that_cannot_be_had_is_tried_at_the_publish_rate()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    PairSet none;
    TEST_ASSERT_TRUE(seedInService(none, ConfigDefaults::make(none)));
    runtime.begin();
    cameraStackRadioBegin(0, 0);
    cameraStackBegin(runtime);
    setupStageBegin(runtime);

    SetupRequest r;
    r.kind = SetupRequest::Kind::IdentifyCancel;
    TEST_ASSERT_FALSE(setupStageReceive(r));
    TEST_ASSERT_EQUAL_UINT16(0, setupDocument().length);
    TEST_ASSERT_EQUAL_UINT32(0, setupDocument().seq);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)RouteError::NotPublished, (uint8_t)setupDocument().why);

    refuse = true;
    setupStageUpdate(now, nullptr);
    TEST_ASSERT_EQUAL_UINT16(1, refused);
    TEST_ASSERT_TRUE(setupStageFailed());
    TEST_ASSERT_EQUAL_UINT16(0, setupDocument().length);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)RouteError::NoMemory, (uint8_t)setupDocument().why);
    TEST_ASSERT_FALSE(setupStageReceive(r));
    TEST_ASSERT_FALSE(setupStageDue(now));

    const uint32_t failedAt = now;
    while (now - failedAt < kSnapshotPublishMs - kPassMs)
    {
        now += kPassMs;
        setupStageUpdate(now, nullptr);
    }
    TEST_ASSERT_EQUAL_UINT16(1, refused);
    now += kPassMs;
    setupStageUpdate(now, nullptr);
    TEST_ASSERT_EQUAL_UINT16(2, refused);

    refuse = false;
    now += kSnapshotPublishMs;
    setupStageUpdate(now, nullptr);
    TEST_ASSERT_FALSE(setupStageFailed());
    TEST_ASSERT_EQUAL_UINT8((uint8_t)RouteError::NotPublished, (uint8_t)setupDocument().why);
    TEST_ASSERT_TRUE(setupStageReceive(r));
}

static void the_document_asks_the_heap_for_nothing()
{
    refuse = true;
    refused = 0;
    now += kPassMs;
    setupStageUpdate(now, nullptr);
    TEST_ASSERT_TRUE(setupStageDue(now));
    TEST_ASSERT_NOT_NULL(publish());
    TEST_ASSERT_FALSE(setupStageFailed());

    const SetupDocument d = setupDocument();
    TEST_ASSERT_NOT_EQUAL_UINT16(0, d.length);
    TEST_ASSERT_EQUAL_UINT32(1, d.seq);
    char window[64];
    for (uint16_t from = 0; from < d.length; from += sizeof window)
    {
        TEST_ASSERT_NOT_EQUAL_UINT16(0, setupDocumentRead(d.generation, from, window, sizeof window));
    }
    TEST_ASSERT_EQUAL_UINT16(0, refused);
    refuse = false;
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(a_session_that_cannot_be_had_is_tried_at_the_publish_rate);
    RUN_TEST(the_document_asks_the_heap_for_nothing);
    return UNITY_END();
}
