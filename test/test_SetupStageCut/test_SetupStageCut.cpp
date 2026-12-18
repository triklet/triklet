#include <string>
#include <unity.h>

#include "CameraStack.h"
#include "ConfigDefaults.h"
#include "ConfigRuntime.h"
#include "FakeCameraRadio.h"
#include "MemoryBlobStore.h"
#include "ScriptedKeyStore.h"
#include "SetupApply.h"
#include "SetupStage.h"
#include "StoreSeed.h"

namespace
{

const uint32_t kPassMs = 10;
const uint16_t kCutSections = SnapshotSection::All & ~(SnapshotSection::Network | SnapshotSection::Update);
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

uint8_t filtered = 0;
void keepOsdSend(SetupRequest &request, const BridgeConfig &saved)
{
    filtered++;
    if (request.kind == SetupRequest::Kind::SaveConfig)
    {
        request.config.osdSend = saved.osdSend;
    }
}

SetupReply apply(const SetupRequest &r)
{
    TEST_ASSERT_TRUE(setupStageReceive(r));
    pass();
    SetupReply reply;
    TEST_ASSERT_TRUE(setupTakeReply(reply));
    return reply;
}

std::string published()
{
    const SetupDocument d = setupDocument();
    std::string json(d.length, '#');
    (void)setupDocumentRead(d.generation, 0, &json[0], d.length);
    return json;
}

bool has(const std::string &json, const char *key)
{
    return json.find(std::string("\"") + key + "\"") != std::string::npos;
}

} // namespace

bool setupFactoryErase()
{
    return true;
}

void setUp() {}
void tearDown() {}

static void the_document_leaves_out_the_sections_the_cut_drops()
{
    blobs = MemoryBlobStore();
    keys = ScriptedKeyStore();
    PairSet none;
    TEST_ASSERT_TRUE(seedInService(none, ConfigDefaults::make(none)));
    runtime.begin();
    cameraStackRadioBegin(0, 0);
    cameraStackBegin(runtime);
    SetupStageCut cut;
    cut.sections = kCutSections;
    cut.filter = keepOsdSend;
    setupStageBegin(runtime, cut);

    pass();
    const std::string json = published();
    TEST_ASSERT_FALSE(json.empty());
    TEST_ASSERT_FALSE(has(json, "network"));
    TEST_ASSERT_FALSE(has(json, "update"));
}

static void the_document_keeps_every_other_key()
{
    const std::string json = published();
    TEST_ASSERT_TRUE(has(json, "target"));
    TEST_ASSERT_TRUE(has(json, "controls"));
    TEST_ASSERT_TRUE(has(json, "cameras"));
    TEST_ASSERT_TRUE(has(json, "osdSend"));
}

static void the_filter_runs_before_a_request_is_applied()
{
    const bool osdSend = runtime.document().bridge.osdSend;
    const bool lazyStart = runtime.document().bridge.lazyStart;
    TEST_ASSERT_EQUAL_UINT8(0, filtered);

    SetupRequest r;
    r.kind = SetupRequest::Kind::SaveConfig;
    r.config = ConfigFields::of(runtime.document().bridge);
    r.config.osdSend = !osdSend;
    r.config.lazyStart = !lazyStart;
    TEST_ASSERT_TRUE(apply(r).ok());

    TEST_ASSERT_EQUAL_UINT8(1, filtered);
    TEST_ASSERT_EQUAL(osdSend, runtime.document().bridge.osdSend);
    TEST_ASSERT_EQUAL(!lazyStart, runtime.document().bridge.lazyStart);
}

static void a_pass_without_a_request_filters_nothing()
{
    pass();
    pass();
    TEST_ASSERT_EQUAL_UINT8(1, filtered);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_document_leaves_out_the_sections_the_cut_drops);
    RUN_TEST(the_document_keeps_every_other_key);
    RUN_TEST(the_filter_runs_before_a_request_is_applied);
    RUN_TEST(a_pass_without_a_request_filters_nothing);
    return UNITY_END();
}
