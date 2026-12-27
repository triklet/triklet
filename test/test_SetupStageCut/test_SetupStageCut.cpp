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
#include "SnapshotPublish.h"
#include "StoreSeed.h"

namespace
{

const uint32_t kPassMs = 10;
const uint16_t kCutSections = SnapshotSection::All & ~(SnapshotSection::Network | SnapshotSection::Update);
uint32_t now = 1000;

ConfigRuntime runtime;
Diagnostics conditions;
uint8_t hostMaxAux = ControlSample::kMaxAux;

void pass()
{
    now += kPassMs;
    setupStageUpdate(now, nullptr);
    if (setupStageDue(now))
    {
        SnapshotSources src;
        src.mode = BridgeMode::Setup;
        src.target = "native";
        src.maxAux = hostMaxAux;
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

static void a_save_past_the_host_s_channels_is_refused()
{
    hostMaxAux = 8;
    for (uint32_t t = 0; t <= kSnapshotPublishMs; t += kPassMs)
        pass();
    TEST_ASSERT_TRUE(published().find("\"maxAux\":8,") != std::string::npos);
    SetupRequest r;
    r.kind = SetupRequest::Kind::SaveControls;
    r.controls = ControlsFields::of(runtime.document().bridge);
    r.controls.record.aux = 9;
    SetupReply reply = apply(r);
    TEST_ASSERT_FALSE(reply.ok());
    TEST_ASSERT_EQUAL((int)ConfigReason::AuxOutOfRange, (int)reply.verdict.reason);

    r.controls.record.aux = 8;
    TEST_ASSERT_TRUE(apply(r).ok());
    TEST_ASSERT_EQUAL_UINT8(8, runtime.document().bridge.record.aux);
    hostMaxAux = ControlSample::kMaxAux;
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_document_leaves_out_the_sections_the_cut_drops);
    RUN_TEST(the_document_keeps_every_other_key);
    RUN_TEST(the_filter_runs_before_a_request_is_applied);
    RUN_TEST(a_pass_without_a_request_filters_nothing);
    RUN_TEST(a_save_past_the_host_s_channels_is_refused);
    return UNITY_END();
}
