// SetupStage's copy of the published document for /api/status. The cases run
// in main()'s order as one bridge's history. The copy and the write skip each
// other under a claim; one native task cannot hold it across a call, so the
// skip itself is test_Claim's.

#include <stdlib.h>
#include <string.h>
#include <unity.h>

#include "CameraStack.h"
#include "ConfigDefaults.h"
#include "ConfigRuntime.h"
#include "FakeCameraRadio.h"
#include "MemoryBlobStore.h"
#include "NoDetails.h"
#include "ScriptedKeyStore.h"
#include "SetupApply.h"
#include "SetupStage.h"
#include "StoreSeed.h"

namespace
{

const uint32_t kPassMs = 10;
uint32_t now = 1000;

ConfigRuntime runtime;
Diagnostics conditions;

void pass()
{
    now += kPassMs;
    setupStageUpdate(now, nullptr);
    if (setupStageDue(now))
    {
        SnapshotSources src;
        src.mode = BridgeMode::Setup;
        src.target = "native";
        (void)setupStagePublish(now, src, conditions);
    }
}

void apply(SetupRequest::Kind kind)
{
    SetupRequest r;
    r.kind = kind;
    TEST_ASSERT_TRUE(setupStageReceive(r));
    pass();
    SetupReply reply;
    TEST_ASSERT_TRUE(setupTakeReply(reply));
    TEST_ASSERT_TRUE(reply.ok());
}

// A copy of the published document's bytes, at its own address.
char *copyOfPublished(uint16_t &len)
{
    RouteError why;
    char *const copy = setupStatusCopy(len, why);
    uint16_t published = 0;
    uint32_t seq = 0;
    const char *json = setupPublishedJson(published, seq);
    TEST_ASSERT_NOT_NULL(copy);
    TEST_ASSERT_TRUE(copy != json);
    TEST_ASSERT_EQUAL_UINT16(published, len);
    TEST_ASSERT_EQUAL_MEMORY(json, copy, len);
    return copy;
}

} // namespace

bool setupFactoryErase()
{
    return true;
}

void setUp() {}
void tearDown() {}

static void before_the_first_publication_there_is_no_copy()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    PairSet none;
    TEST_ASSERT_TRUE(seedInService(none, ConfigDefaults::make(none)));
    runtime.begin();
    cameraStackRadioBegin(0, 0);
    cameraStackBegin(runtime);
    setupStageBegin(runtime);

    uint16_t len = 1;
    RouteError why = RouteError::Busy;
    TEST_ASSERT_NULL(setupStatusCopy(len, why));
    TEST_ASSERT_EQUAL_UINT16(0, len);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)RouteError::NotPublished, (uint8_t)why);
}

static void a_copy_holds_the_published_bytes()
{
    pass();
    uint16_t len = 0;
    char *copy = copyOfPublished(len);
    TEST_ASSERT_NOT_EQUAL(0, len);
    free(copy);
}

static void a_copy_outlives_the_next_publication()
{
    uint16_t before = 0;
    char *earlier = copyOfPublished(before);

    apply(SetupRequest::Kind::IdentifyStart); // the document now shows Identify
    uint16_t after = 0;
    char *later = copyOfPublished(after);
    TEST_ASSERT_TRUE(after != before || memcmp(later, earlier, after) != 0);
    free(later);
    free(earlier);

    apply(SetupRequest::Kind::IdentifyCancel);
    free(copyOfPublished(after));
    TEST_ASSERT_FALSE(setupStageFailed());
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(before_the_first_publication_there_is_no_copy);
    RUN_TEST(a_copy_holds_the_published_bytes);
    RUN_TEST(a_copy_outlives_the_next_publication);
    return UNITY_END();
}
