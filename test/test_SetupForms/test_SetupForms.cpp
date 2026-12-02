// The page's five small forms (SetupForms.h), decoded as the two tabs' are:
// each pair refused or taken, the form complete only once every key it needs
// has been seen, a refused pair leaving the fields as they were, and the
// request a complete form makes. Each value's grammar is its parser's case in
// test_setup; here one refused value per form stands for them.

#include <string.h>
#include <unity.h>

#include "SetupForms.h"

namespace
{

void the_config_form_takes_its_four_fields_together()
{
    ConfigForm f;
    TEST_ASSERT_FALSE(f.complete());

    TEST_ASSERT_TRUE(f.set("send", "false"));
    TEST_ASSERT_FALSE(f.complete());
    TEST_ASSERT_TRUE(f.set("camera", "0"));
    TEST_ASSERT_TRUE(f.set("lazy", "1"));
    TEST_ASSERT_FALSE_MESSAGE(f.complete(), "three fields completed the form");
    TEST_ASSERT_TRUE(f.set("name", "Bridge 7"));
    TEST_ASSERT_TRUE(f.complete());

    SetupRequest req;
    f.into(req);
    TEST_ASSERT_EQUAL(SetupRequest::Kind::SaveConfig, req.kind);
    TEST_ASSERT_FALSE(req.config.osdSend);
    TEST_ASSERT_FALSE(req.config.cameraFunction);
    TEST_ASSERT_TRUE(req.config.lazyStart);
    TEST_ASSERT_EQUAL_STRING("Bridge 7", req.config.setupSsid);
}

void the_config_form_refuses_what_does_not_decode_and_keeps_what_did()
{
    ConfigForm f;
    TEST_ASSERT_TRUE(f.set("send", "true"));
    TEST_ASSERT_TRUE(f.set("name", "Bridge"));

    TEST_ASSERT_FALSE(f.set("send", "yes"));
    TEST_ASSERT_FALSE(f.set("name", "123456789012345678901234567890123"));
    TEST_ASSERT_FALSE(f.set("ssid", "Bridge"));       // the key the page does not post
    TEST_ASSERT_FALSE(f.set("record.aux", "2"));      // the Controls tab's
    TEST_ASSERT_FALSE(f.set("name1", "Front GoPro")); // the Cameras tab's
    TEST_ASSERT_FALSE(f.set(nullptr, "true"));
    TEST_ASSERT_FALSE(f.set("send", nullptr));

    TEST_ASSERT_TRUE(f.fields().osdSend);
    TEST_ASSERT_EQUAL_STRING("Bridge", f.fields().setupSsid);
    TEST_ASSERT_FALSE(f.complete());
}

void the_pair_form_names_the_candidate_by_its_id()
{
    PairForm f;
    TEST_ASSERT_FALSE(f.complete());
    TEST_ASSERT_FALSE(f.set("id", "e61020304050"));
    TEST_ASSERT_FALSE(f.set("bond", "e61020304050-1")); // the key the page does not post
    TEST_ASSERT_FALSE(f.set("id", nullptr));
    TEST_ASSERT_FALSE(f.complete());

    TEST_ASSERT_TRUE(f.set("id", "e61020304050-1"));
    TEST_ASSERT_TRUE(f.complete());
    SetupRequest req;
    f.into(req);
    TEST_ASSERT_EQUAL(SetupRequest::Kind::Pair, req.kind);
    TEST_ASSERT_EQUAL_HEX8(0xE6, req.bond.addr[0]);
    TEST_ASSERT_EQUAL_HEX8(0x50, req.bond.addr[5]);
    TEST_ASSERT_EQUAL_UINT8(1, req.bond.type);

    // A later pair that does not decode leaves the one that did.
    TEST_ASSERT_FALSE(f.set("id", "zz1020304050-1"));
    TEST_ASSERT_EQUAL_HEX8(0xE6, f.value().addr[0]);
}

void the_identify_form_names_the_card_that_asked()
{
    IdentifyForm f;
    TEST_ASSERT_FALSE(f.complete());
    TEST_ASSERT_FALSE(f.set("action", "zoom"));
    TEST_ASSERT_FALSE(f.set("card", "record"));
    TEST_ASSERT_FALSE(f.complete());

    TEST_ASSERT_TRUE(f.set("action", "switchCamera"));
    TEST_ASSERT_TRUE(f.complete());
    SetupRequest req;
    f.into(req);
    TEST_ASSERT_EQUAL(SetupRequest::Kind::IdentifyStart, req.kind);
    TEST_ASSERT_EQUAL(ControlAction::SwitchCamera, req.action);
    TEST_ASSERT_FALSE(f.set("action", "none"));
    TEST_ASSERT_EQUAL(ControlAction::SwitchCamera, f.value());
}

void the_remove_form_names_a_slot_and_nothing_else()
{
    RemoveForm f;
    TEST_ASSERT_FALSE(f.complete());
    TEST_ASSERT_FALSE(f.set("slot", "9"));
    TEST_ASSERT_FALSE(f.set("camera", "1"));
    TEST_ASSERT_FALSE(f.complete());

    TEST_ASSERT_TRUE(f.set("slot", "8"));
    TEST_ASSERT_TRUE(f.complete());
    SetupRequest req;
    f.into(req);
    TEST_ASSERT_EQUAL(SetupRequest::Kind::RemoveCamera, req.kind);
    TEST_ASSERT_EQUAL_UINT8(8, req.slot);
    TEST_ASSERT_FALSE(f.set("slot", "0"));
    TEST_ASSERT_EQUAL_UINT8(8, f.value());
}

// The body a route writes itself, as the page reads it.
void a_route_answers_ok_or_names_a_code()
{
    char buf[64];
    writeAnswerJson(true, nullptr, buf, sizeof buf);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":true}", buf);
    writeAnswerJson(false, "busy", buf, sizeof buf);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":false,\"error\":\"busy\"}", buf);
    writeAnswerJson(false, nullptr, buf, sizeof buf);
    TEST_ASSERT_EQUAL_STRING("{\"ok\":false}", buf);
}

} // namespace

void setUp() {}
void tearDown() {}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(the_config_form_takes_its_four_fields_together);
    RUN_TEST(the_config_form_refuses_what_does_not_decode_and_keeps_what_did);
    RUN_TEST(the_pair_form_names_the_candidate_by_its_id);
    RUN_TEST(the_identify_form_names_the_card_that_asked);
    RUN_TEST(the_remove_form_names_a_slot_and_nothing_else);
    RUN_TEST(a_route_answers_ok_or_names_a_code);
    return UNITY_END();
}
