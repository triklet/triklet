// The firmware update's pure half: the scan that reads the
// hardware target an image names, and the transaction that decides when the
// platform's updater is asked to select one. No flash, no server and no
// updater here; a pass says the decision is right, never that an image boots.

#include <string.h>
#include <string>
#include <unity.h>

#include "TargetScan.h"
#include "UpdateTransaction.h"

namespace
{

// The Camera Bridge marker's prefix and ExpressLRS's, as the generated target
// header and upstream's target_name spell them.
const char kBridge[] = "\xCB\xB1\xD6\xE5";
const char kElrs[] = "\xBE\xEF\xCA\xFE";
const char kElrsSuperD[] = "UNIFIED_ESP32_2400_RX";

// A SuperD: its Camera Bridge name, and the ExpressLRS hardware it is.
const TargetPattern kSuperD[] = {
    {kBridge, "superd", false},
    {kElrs, kElrsSuperD, true},
};

std::string marker(const char *prefix, const char *name)
{
    std::string s(prefix, 4);
    s += name;
    s.push_back('\0');
    return s;
}

// An image: some bytes, the marker, some more. None of the filler is a prefix byte.
std::string image(const std::string &mark)
{
    static const char head[] = "\xE9\x05\x02\x20 the start of an image ";
    static const char tail[] = " and the rest of it";
    return std::string(head, sizeof head - 1) + mark + std::string(tail, sizeof tail - 1);
}

void feed(TargetScan &s, const std::string &bytes)
{
    s.feed((const uint8_t *)bytes.data(), bytes.size());
}

// ---- the scan --------------------------------------------------------------

void a_marker_naming_this_hardware_is_found_and_matches()
{
    TargetScan s(kSuperD, 1);
    feed(s, image(marker(kBridge, "superd")));
    TEST_ASSERT_TRUE(s.found());
    TEST_ASSERT_TRUE(s.matches());
    TEST_ASSERT_EQUAL_STRING("superd", s.name());
}

void a_marker_naming_other_hardware_is_read_and_does_not_match()
{
    TargetScan s(kSuperD, 1);
    feed(s, image(marker(kBridge, "rr2")));
    TEST_ASSERT_TRUE(s.found());
    TEST_ASSERT_FALSE(s.matches());
    TEST_ASSERT_EQUAL_STRING("rr2", s.name());
}

void a_name_that_only_begins_like_this_hardwares_does_not_match()
{
    TargetScan s(kSuperD, 1);
    feed(s, image(marker(kBridge, "superd_bringup")));
    TEST_ASSERT_TRUE(s.found());
    TEST_ASSERT_FALSE(s.matches());

    TargetScan t(kSuperD, 1);
    feed(t, image(marker(kBridge, "super")));
    TEST_ASSERT_TRUE(t.found());
    TEST_ASSERT_FALSE(t.matches());
}

void an_image_with_no_marker_names_nothing()
{
    TargetScan s(kSuperD, 2);
    feed(s, image("superd"));
    TEST_ASSERT_FALSE(s.found());
    TEST_ASSERT_FALSE(s.matches());
    TEST_ASSERT_EQUAL_STRING("", s.name());
}

void the_marker_is_found_wherever_the_chunks_are_cut()
{
    const std::string img = image(marker(kBridge, "superd"));
    for (size_t cut = 0; cut <= img.size(); cut++)
    {
        TargetScan s(kSuperD, 1);
        feed(s, img.substr(0, cut));
        feed(s, img.substr(cut));
        TEST_ASSERT_TRUE_MESSAGE(s.matches(), "one cut");
    }
    TargetScan s(kSuperD, 1);
    for (char c : img)
    {
        s.feed((const uint8_t *)&c, 1);
    }
    TEST_ASSERT_TRUE(s.matches());
}

// The case upstream's scan loses: the byte that breaks a partial match is
// itself the first byte of the real prefix.
void a_broken_start_does_not_hide_the_prefix_behind_it()
{
    TargetScan s(kSuperD, 1);
    feed(s, std::string("\xCB\xCB\xB1\xCB\xB1\xD6", 6) + marker(kBridge, "superd"));
    TEST_ASSERT_TRUE(s.matches());
}

// A prefix that overlaps itself is found behind a run of its own beginning.
void a_self_overlapping_prefix_is_found_behind_its_own_start()
{
    const TargetPattern abac[] = {{"\x81\x82\x81\x83", "x", false}};
    TargetScan s(abac, 1);
    feed(s, std::string("\x81\x82\x81\x82\x81\x83x\0", 8));
    TEST_ASSERT_TRUE(s.matches());

    const TargetPattern aaab[] = {{"\x81\x81\x81\x82", "x", false}};
    TargetScan t(aaab, 1);
    feed(t, std::string("\x81\x81\x81\x81\x81\x82x\0", 8));
    TEST_ASSERT_TRUE(t.matches());
}

// Before four bytes have been fed the scan holds less than a prefix, and what
// it holds is not mistaken for the rest of one.
void a_prefix_missing_its_first_bytes_is_not_a_prefix()
{
    TargetScan s(kSuperD, 1);
    feed(s, std::string(kBridge + 1, 3) + std::string("superd\0", 7));
    TEST_ASSERT_FALSE(s.found());
}

void prefix_bytes_with_no_name_behind_them_are_passed_over()
{
    // Behind the prefix: a NUL at once, a byte that is not a name's, and the
    // prefix again. Each time the scan goes on to the real marker.
    const std::string empties[] = {
        std::string(kBridge, 4) + std::string("\0", 1),
        std::string(kBridge, 4) + "ab\x01",
        std::string(kBridge, 4) + "ab cd",
        std::string(kBridge, 4),
        std::string(kBridge, 4) + "ab" + std::string(kBridge, 2),
    };
    for (const std::string &e : empties)
    {
        TargetScan s(kSuperD, 1);
        feed(s, e + marker(kBridge, "superd"));
        TEST_ASSERT_TRUE(s.found());
        TEST_ASSERT_EQUAL_STRING("superd", s.name());
    }
}

void a_name_longer_than_the_scan_reads_is_not_a_name()
{
    TargetScan s(kSuperD, 1);
    feed(s, marker(kBridge, std::string(TargetScan::kNameChars + 1, 'n').c_str()));
    TEST_ASSERT_FALSE(s.found());

    TargetScan t(kSuperD, 1);
    feed(t, marker(kBridge, std::string(TargetScan::kNameChars, 'n').c_str()));
    TEST_ASSERT_TRUE(t.found());
    TEST_ASSERT_EQUAL(TargetScan::kNameChars, strlen(t.name()));
}

void a_name_the_image_ends_inside_is_not_read()
{
    TargetScan s(kSuperD, 1);
    feed(s, std::string(kBridge, 4) + "superd");
    TEST_ASSERT_FALSE(s.found());
    TEST_ASSERT_EQUAL_STRING("", s.name());
}

void the_first_marker_decides_and_nothing_after_it_changes_the_answer()
{
    TargetScan s(kSuperD, 1);
    feed(s, marker(kBridge, "rr2") + marker(kBridge, "superd"));
    TEST_ASSERT_EQUAL_STRING("rr2", s.name());
    TEST_ASSERT_FALSE(s.matches());
}

// An ExpressLRS image is known by the name behind ExpressLRS's prefix,
// and each name counts only behind its own prefix.
void an_expresslrs_image_for_this_hardware_matches_by_its_own_name()
{
    TargetScan s(kSuperD, 2);
    feed(s, image(marker(kElrs, kElrsSuperD)));
    TEST_ASSERT_TRUE(s.matches());

    TargetScan other(kSuperD, 2);
    feed(other, image(marker(kElrs, "UNIFIED_ESP32C3_LR1121_RX")));
    TEST_ASSERT_TRUE(other.found());
    TEST_ASSERT_FALSE(other.matches());
    TEST_ASSERT_EQUAL_STRING("UNIFIED_ESP32C3_LR1121_RX", other.name());

    TargetScan crossed(kSuperD, 2);
    feed(crossed, image(marker(kElrs, "superd")));
    TEST_ASSERT_FALSE(crossed.matches());

    TargetScan crossed2(kSuperD, 2);
    feed(crossed2, image(marker(kBridge, kElrsSuperD)));
    TEST_ASSERT_FALSE(crossed2.matches());
}

// The update's hardware-target comparison: a Camera Bridge image for
// ELRS-derived hardware also carries its hardware's ExpressLRS identity, and
// the marker decides whichever comes first in flash, at every chunk cut.
void a_camera_bridge_marker_decides_over_an_expresslrs_name_in_either_order()
{
    const std::string both[] = {
        image(marker(kElrs, kElrsSuperD) + marker(kBridge, "superd")),
        image(marker(kBridge, "superd") + marker(kElrs, kElrsSuperD)),
    };
    for (const std::string &img : both)
    {
        for (size_t cut = 0; cut <= img.size(); cut++)
        {
            TargetScan s(kSuperD, 2);
            feed(s, img.substr(0, cut));
            feed(s, img.substr(cut));
            TEST_ASSERT_TRUE_MESSAGE(s.matches(), "one cut");
            TEST_ASSERT_FALSE_MESSAGE(s.expressLrs(), "one cut");
            TEST_ASSERT_EQUAL_STRING("superd", s.name());
        }
    }
}

// The ExpressLRS name a bridge image carries is its hardware's and not its
// target: a bridge image for other hardware of the same ExpressLRS target is
// still other hardware, and is not taken unprompted on the strength of it.
void an_expresslrs_name_beside_a_marker_for_other_hardware_does_not_match()
{
    TargetScan s(kSuperD, 2);
    feed(s, image(marker(kElrs, kElrsSuperD) + marker(kBridge, "rr2")));
    TEST_ASSERT_TRUE(s.found());
    TEST_ASSERT_FALSE(s.matches());
    TEST_ASSERT_FALSE(s.expressLrs());
    TEST_ASSERT_EQUAL_STRING("rr2", s.name());
}

// A held ExpressLRS name survives a false start of the marker's prefix and a
// second ExpressLRS name: the first stands until a marker is read.
void a_held_expresslrs_name_stands_until_a_marker_is_read()
{
    TargetScan s(kSuperD, 2);
    feed(s, image(marker(kElrs, kElrsSuperD) + std::string(kBridge, 4) + "ab cd" +
                  marker(kElrs, "UNIFIED_ESP32C3_LR1121_RX")));
    TEST_ASSERT_TRUE(s.matches());
    TEST_ASSERT_TRUE(s.expressLrs());
    TEST_ASSERT_EQUAL_STRING(kElrsSuperD, s.name());

    // Held, not decided: the marker read later still replaces it.
    feed(s, marker(kBridge, "rr2"));
    TEST_ASSERT_FALSE(s.expressLrs());
    TEST_ASSERT_EQUAL_STRING("rr2", s.name());
}

// A dedicated target carries no ExpressLRS name, so one pattern is all it
// scans for and an ExpressLRS image names nothing it recognises.
void without_the_second_pattern_an_expresslrs_image_names_nothing()
{
    TargetScan s(kSuperD, 1);
    feed(s, image(marker(kElrs, kElrsSuperD)));
    TEST_ASSERT_FALSE(s.found());
}

void reset_forgets_the_last_image()
{
    TargetScan s(kSuperD, 1);
    feed(s, marker(kBridge, "rr2"));
    s.reset();
    TEST_ASSERT_FALSE(s.found());
    TEST_ASSERT_EQUAL_STRING("", s.name());
    feed(s, marker(kBridge, "superd"));
    TEST_ASSERT_TRUE(s.matches());

    // Half a prefix left standing by one image is not carried into the next.
    feed(s, std::string(kBridge, 2));
    s.reset();
    feed(s, std::string(kBridge + 2, 2) + std::string("superd\0", 7));
    TEST_ASSERT_FALSE(s.found());
}

// ---- the transaction -------------------------------------------------------

// The updater the transaction reaches through Updater.h: its state here, its
// functions at the end of the file. One, as on the device, and new for every test.
struct FakeUpdater
{
    bool beginOk = true;
    bool finishOk = true;
    size_t failWriteAt = SIZE_MAX; // the byte count at which updaterWrite() starts failing
    UpdateFailure why = UpdateFailure::Unknown;

    int begins = 0;
    int finishes = 0;
    int aborts = 0;
    bool open = false;
    std::string written;
    std::string log; // the order of the calls: b w f a
};

FakeUpdater updater;

void send(UpdateTransaction &u, const std::string &bytes, size_t chunk = 7)
{
    for (size_t i = 0; i < bytes.size(); i += chunk)
    {
        const std::string part = bytes.substr(i, chunk);
        u.data((const uint8_t *)part.data(), part.size());
    }
}

void upload(UpdateTransaction &u, const std::string &bytes)
{
    TEST_ASSERT_TRUE(u.begin());
    send(u, bytes);
    u.end();
}

void an_image_for_this_hardware_is_written_and_selected_unprompted()
{
    UpdateTransaction u(kSuperD, 2);
    TEST_ASSERT_EQUAL(UpdateState::Idle, u.status().state);
    TEST_ASSERT_FALSE(u.busy());
    TEST_ASSERT_FALSE(u.holdsCandidate());

    const std::string img = image(marker(kBridge, "superd"));
    TEST_ASSERT_TRUE(u.begin());
    TEST_ASSERT_EQUAL(UpdateState::Receiving, u.status().state);
    TEST_ASSERT_TRUE(u.busy());
    TEST_ASSERT_FALSE(u.holdsCandidate());
    send(u, img);
    TEST_ASSERT_EQUAL(0, updater.finishes);
    u.end();

    TEST_ASSERT_EQUAL(UpdateState::Selected, u.status().state);
    TEST_ASSERT_TRUE(u.busy());
    TEST_ASSERT_FALSE(u.holdsCandidate());
    TEST_ASSERT_EQUAL(1, updater.finishes);
    TEST_ASSERT_EQUAL(0, updater.aborts);
    TEST_ASSERT_TRUE(updater.written == img);
}

void an_image_for_other_hardware_waits_on_the_warning_and_is_not_selected()
{
    UpdateTransaction u(kSuperD, 2);
    const std::string img = image(marker(kBridge, "rr2"));
    upload(u, img);

    TEST_ASSERT_EQUAL(UpdateState::Warning, u.status().state);
    TEST_ASSERT_EQUAL_STRING("rr2", u.status().candidate);
    TEST_ASSERT_TRUE(u.busy());
    TEST_ASSERT_TRUE(u.holdsCandidate());
    // Written in full, and neither selected nor given up: the running image
    // stays selected while the warning waits.
    TEST_ASSERT_TRUE(updater.written == img);
    TEST_ASSERT_EQUAL(0, updater.finishes);
    TEST_ASSERT_EQUAL(0, updater.aborts);
    TEST_ASSERT_TRUE(updater.open);
}

// An ExpressLRS image for this hardware is installed as a bridge image
// is, with no prompt, and the status says which firmware is about to start.
void an_expresslrs_image_for_this_hardware_is_selected_unprompted_and_said_to_be_one()
{
    UpdateTransaction u(kSuperD, 2);
    TEST_ASSERT_FALSE(u.status().expressLrs);

    upload(u, image(marker(kElrs, kElrsSuperD)));
    TEST_ASSERT_EQUAL(UpdateState::Selected, u.status().state);
    TEST_ASSERT_TRUE(u.status().expressLrs);
    TEST_ASSERT_EQUAL(1, updater.finishes);

    UpdateTransaction bridge(kSuperD, 2);
    upload(bridge, image(marker(kBridge, "superd")));
    TEST_ASSERT_EQUAL(UpdateState::Selected, bridge.status().state);
    TEST_ASSERT_FALSE(bridge.status().expressLrs);
}

// The bridge's own image carries both forms, and is a bridge image: selected
// unprompted on this hardware and not said to be ExpressLRS.
void a_bridge_image_carrying_its_expresslrs_identity_is_a_bridge_image()
{
    UpdateTransaction u(kSuperD, 2);
    upload(u, image(marker(kElrs, kElrsSuperD) + marker(kBridge, "superd")));
    TEST_ASSERT_EQUAL(UpdateState::Selected, u.status().state);
    TEST_ASSERT_FALSE(u.status().expressLrs);
    TEST_ASSERT_EQUAL(1, updater.finishes);

    UpdateTransaction other(kSuperD, 2);
    upload(other, image(marker(kElrs, kElrsSuperD) + marker(kBridge, "rr2")));
    TEST_ASSERT_EQUAL(UpdateState::Warning, other.status().state);
    TEST_ASSERT_EQUAL_STRING("rr2", other.status().candidate);
    TEST_ASSERT_FALSE(other.status().expressLrs);
}

// An ExpressLRS image for other hardware is a warning like any other, held as
// ExpressLRS's, and neither a cancel nor a failure leaves that said of the
// next image.
void an_expresslrs_image_for_other_hardware_waits_on_the_warning()
{
    UpdateTransaction u(kSuperD, 2);
    upload(u, image(marker(kElrs, "UNIFIED_ESP32C3_LR1121_RX")));
    TEST_ASSERT_EQUAL(UpdateState::Warning, u.status().state);
    TEST_ASSERT_EQUAL_STRING("UNIFIED_ESP32C3_LR1121_RX", u.status().candidate);
    TEST_ASSERT_TRUE(u.status().expressLrs);
    TEST_ASSERT_EQUAL(0, updater.finishes);

    u.cancel();
    TEST_ASSERT_EQUAL(UpdateState::Idle, u.status().state);
    TEST_ASSERT_FALSE(u.status().expressLrs);

    upload(u, image(marker(kElrs, "UNIFIED_ESP32C3_LR1121_RX")));
    updater.finishOk = false;
    u.confirm();
    TEST_ASSERT_EQUAL(UpdateState::Failed, u.status().state);
    TEST_ASSERT_FALSE(u.status().expressLrs);
}

// On a dedicated target the upload takes no ExpressLRS image unprompted, and
// one offered is an image naming nothing.
void a_dedicated_target_takes_no_expresslrs_image_unprompted()
{
    UpdateTransaction u(kSuperD, 1);
    upload(u, image(marker(kElrs, kElrsSuperD)));
    TEST_ASSERT_EQUAL(UpdateState::Warning, u.status().state);
    TEST_ASSERT_EQUAL_STRING("", u.status().candidate);
    TEST_ASSERT_FALSE(u.status().expressLrs);
    TEST_ASSERT_EQUAL(0, updater.finishes);
}

void an_image_naming_nothing_waits_on_the_warning_with_no_name()
{
    UpdateTransaction u(kSuperD, 2);
    upload(u, image("no marker in here"));
    TEST_ASSERT_EQUAL(UpdateState::Warning, u.status().state);
    TEST_ASSERT_EQUAL_STRING("", u.status().candidate);
    TEST_ASSERT_EQUAL(0, updater.finishes);
}

void confirming_the_warning_selects_the_image()
{
    UpdateTransaction u(kSuperD, 2);
    upload(u, image(marker(kBridge, "rr2")));
    u.confirm();
    TEST_ASSERT_EQUAL(UpdateState::Selected, u.status().state);
    TEST_ASSERT_EQUAL(1, updater.finishes);
    TEST_ASSERT_EQUAL(0, updater.aborts);
    // Once, however often it is asked.
    u.confirm();
    TEST_ASSERT_EQUAL(1, updater.finishes);
}

void cancelling_the_warning_gives_the_candidate_up_and_returns_to_no_update()
{
    UpdateTransaction u(kSuperD, 2);
    upload(u, image(marker(kBridge, "rr2")));
    u.cancel();
    TEST_ASSERT_EQUAL(UpdateState::Idle, u.status().state);
    TEST_ASSERT_EQUAL_STRING("", u.status().candidate);
    TEST_ASSERT_FALSE(u.busy());
    TEST_ASSERT_EQUAL(0, updater.finishes);
    TEST_ASSERT_EQUAL(1, updater.aborts);
    TEST_ASSERT_FALSE(updater.open);
    // And it cannot be confirmed afterwards.
    u.confirm();
    TEST_ASSERT_EQUAL(0, updater.finishes);
}

void a_new_upload_gives_up_a_candidate_that_is_waiting()
{
    UpdateTransaction u(kSuperD, 2);
    upload(u, image(marker(kBridge, "rr2")));
    TEST_ASSERT_TRUE(u.holdsCandidate());
    const std::string img = image(marker(kBridge, "superd"));
    upload(u, img);

    TEST_ASSERT_EQUAL(UpdateState::Selected, u.status().state);
    TEST_ASSERT_FALSE(u.holdsCandidate());
    TEST_ASSERT_EQUAL(1, updater.finishes);
    TEST_ASSERT_EQUAL(1, updater.aborts);
    TEST_ASSERT_TRUE(updater.written == img);
    // The held one was given up before the slot was opened again, and what was
    // finished is the second image.
    const size_t a = updater.log.find('a');
    TEST_ASSERT_TRUE(a != std::string::npos && updater.log[a + 1] == 'b');
    TEST_ASSERT_EQUAL('f', updater.log.back());
}

void the_scan_starts_again_with_each_upload()
{
    UpdateTransaction u(kSuperD, 2);
    const std::string whole = image(marker(kBridge, "superd"));
    upload(u, whole.substr(0, whole.find(kBridge) + 6)); // cut inside the name
    TEST_ASSERT_EQUAL(UpdateState::Warning, u.status().state);
    upload(u, image("nothing"));
    TEST_ASSERT_EQUAL(UpdateState::Warning, u.status().state);
    TEST_ASSERT_EQUAL_STRING("", u.status().candidate);
    TEST_ASSERT_EQUAL(0, updater.finishes);
}

void a_write_the_updater_refuses_fails_the_update_with_its_reason()
{
    updater.failWriteAt = 20;
    updater.why = UpdateFailure::MagicByte;
    UpdateTransaction u(kSuperD, 2);
    const std::string img = image(marker(kBridge, "superd"));
    TEST_ASSERT_TRUE(u.begin());
    send(u, img);
    TEST_ASSERT_EQUAL(UpdateState::Failed, u.status().state);
    TEST_ASSERT_EQUAL_STRING("MagicByte", u.status().reason);
    TEST_ASSERT_FALSE(u.busy());
    // Nothing was written after the refusal, and the end of the file changes nothing.
    const size_t writes = updater.written.size();
    u.end();
    TEST_ASSERT_EQUAL(UpdateState::Failed, u.status().state);
    TEST_ASSERT_EQUAL(writes, updater.written.size());
    TEST_ASSERT_EQUAL(0, updater.finishes);
    TEST_ASSERT_EQUAL(1, updater.aborts);
    u.confirm();
    TEST_ASSERT_EQUAL(0, updater.finishes);
}

void a_slot_the_updater_will_not_open_fails_the_update()
{
    updater.beginOk = false;
    updater.why = UpdateFailure::Space;
    UpdateTransaction u(kSuperD, 2);
    TEST_ASSERT_FALSE(u.begin());
    TEST_ASSERT_EQUAL(UpdateState::Failed, u.status().state);
    TEST_ASSERT_EQUAL_STRING("Space", u.status().reason);
    u.data((const uint8_t *)"x", 1);
    u.end();
    TEST_ASSERT_TRUE(updater.written.empty());
    TEST_ASSERT_EQUAL(0, updater.finishes);
}

void an_image_the_updater_rejects_on_completion_is_a_failed_update()
{
    updater.finishOk = false;
    updater.why = UpdateFailure::Activate;
    UpdateTransaction u(kSuperD, 2);
    upload(u, image(marker(kBridge, "superd")));
    TEST_ASSERT_EQUAL(UpdateState::Failed, u.status().state);
    TEST_ASSERT_EQUAL_STRING("Activate", u.status().reason);
    TEST_ASSERT_FALSE(u.busy());

    // The same on the confirmed path.
    upload(u, image(marker(kBridge, "rr2")));
    TEST_ASSERT_EQUAL(UpdateState::Warning, u.status().state);
    u.confirm();
    TEST_ASSERT_EQUAL(UpdateState::Failed, u.status().state);
    TEST_ASSERT_EQUAL_STRING("", u.status().candidate);
}

void a_connection_that_ends_first_fails_the_update_and_selects_nothing()
{
    UpdateTransaction u(kSuperD, 2);
    const std::string img = image(marker(kBridge, "superd"));
    TEST_ASSERT_TRUE(u.begin());
    send(u, img.substr(0, img.size() - 3)); // the marker has gone by
    u.interrupted();
    TEST_ASSERT_EQUAL(UpdateState::Failed, u.status().state);
    TEST_ASSERT_EQUAL_STRING("Interrupted", u.status().reason);
    TEST_ASSERT_EQUAL(0, updater.finishes);
    TEST_ASSERT_EQUAL(1, updater.aborts);
    u.end();
    TEST_ASSERT_EQUAL(0, updater.finishes);
}

// The upload's connection closes after its answer too; a candidate waiting on
// the warning, or selected, is not what that ends.
void a_connection_closing_after_the_transfer_disturbs_nothing()
{
    UpdateTransaction u(kSuperD, 2);
    u.interrupted();
    TEST_ASSERT_EQUAL(UpdateState::Idle, u.status().state);
    upload(u, image(marker(kBridge, "rr2")));
    u.interrupted();
    TEST_ASSERT_EQUAL(UpdateState::Warning, u.status().state);
    TEST_ASSERT_EQUAL(0, updater.aborts);
    u.confirm();
    u.interrupted();
    TEST_ASSERT_EQUAL(UpdateState::Selected, u.status().state);
}

void an_upload_holding_no_bytes_fails_without_asking_the_updater()
{
    UpdateTransaction u(kSuperD, 2);
    TEST_ASSERT_TRUE(u.begin());
    u.data((const uint8_t *)"", 0);
    u.end();
    TEST_ASSERT_EQUAL(UpdateState::Failed, u.status().state);
    TEST_ASSERT_EQUAL_STRING("Empty", u.status().reason);
    TEST_ASSERT_EQUAL(0, updater.finishes);
    TEST_ASSERT_EQUAL(1, updater.aborts);
}

void a_failed_update_is_retried_without_anything_else()
{
    updater.finishOk = false;
    updater.why = UpdateFailure::Activate;
    UpdateTransaction u(kSuperD, 2);
    upload(u, image(marker(kBridge, "superd")));
    TEST_ASSERT_EQUAL(UpdateState::Failed, u.status().state);

    updater.finishOk = true;
    upload(u, image(marker(kBridge, "superd")));
    TEST_ASSERT_EQUAL(UpdateState::Selected, u.status().state);
    TEST_ASSERT_EQUAL_STRING("", u.status().reason);
}

void a_second_upload_does_not_disturb_one_under_way_or_one_selected()
{
    UpdateTransaction u(kSuperD, 2);
    const std::string img = image(marker(kBridge, "superd"));
    TEST_ASSERT_TRUE(u.begin());
    send(u, img.substr(0, 10));
    TEST_ASSERT_FALSE(u.begin());
    TEST_ASSERT_EQUAL(1, updater.begins);
    TEST_ASSERT_EQUAL(0, updater.aborts);
    send(u, img.substr(10));
    u.end();
    TEST_ASSERT_EQUAL(UpdateState::Selected, u.status().state);
    TEST_ASSERT_TRUE(updater.written == img);

    TEST_ASSERT_FALSE(u.begin());
    u.cancel();
    u.data((const uint8_t *)"x", 1);
    TEST_ASSERT_EQUAL(UpdateState::Selected, u.status().state);
    TEST_ASSERT_EQUAL(1, updater.begins);
    TEST_ASSERT_EQUAL(0, updater.aborts);
}

void the_warnings_answers_mean_nothing_before_there_is_a_warning()
{
    UpdateTransaction u(kSuperD, 2);
    u.confirm();
    u.cancel();
    TEST_ASSERT_EQUAL(UpdateState::Idle, u.status().state);
    TEST_ASSERT_TRUE(u.begin());
    u.confirm();
    u.cancel();
    TEST_ASSERT_EQUAL(UpdateState::Receiving, u.status().state);
    TEST_ASSERT_EQUAL(0, updater.finishes);
    TEST_ASSERT_EQUAL(0, updater.aborts);
}

// The page words a failure by its identifier, so each one is a distinct,
// plain name that fits the status whole.
void every_failure_is_a_distinct_identifier_that_fits()
{
    const uint8_t last = static_cast<uint8_t>(UpdateFailure::Empty);
    for (uint8_t i = 0; i <= last; ++i)
    {
        const char *name = updateFailureName(static_cast<UpdateFailure>(i));
        TEST_ASSERT_TRUE(strlen(name) > 0 && strlen(name) <= UpdateStatus::kReasonChars);
        for (const char *c = name; *c; ++c)
            TEST_ASSERT_TRUE((*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9'));
        for (uint8_t k = 0; k < i; ++k)
            TEST_ASSERT_TRUE(strcmp(name, updateFailureName(static_cast<UpdateFailure>(k))) != 0);
    }
    TEST_ASSERT_EQUAL_STRING("?", updateFailureName(static_cast<UpdateFailure>(last + 1)));
}

} // namespace

bool updaterBegin()
{
    updater.log += 'b';
    updater.begins++;
    if (!updater.beginOk)
        return false;
    updater.open = true;
    updater.written.clear();
    return true;
}
bool updaterWrite(const uint8_t *d, size_t n)
{
    updater.log += 'w';
    if (updater.written.size() + n > updater.failWriteAt)
        return false;
    updater.written.append((const char *)d, n);
    return true;
}
bool updaterFinish()
{
    updater.log += 'f';
    updater.finishes++;
    updater.open = false;
    return updater.finishOk;
}
void updaterAbort()
{
    updater.log += 'a';
    updater.aborts++;
    updater.open = false;
}
UpdateFailure updaterFailure()
{
    return updater.why;
}

void setUp()
{
    updater = FakeUpdater();
}
void tearDown() {}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_marker_naming_this_hardware_is_found_and_matches);
    RUN_TEST(a_marker_naming_other_hardware_is_read_and_does_not_match);
    RUN_TEST(a_name_that_only_begins_like_this_hardwares_does_not_match);
    RUN_TEST(an_image_with_no_marker_names_nothing);
    RUN_TEST(the_marker_is_found_wherever_the_chunks_are_cut);
    RUN_TEST(a_broken_start_does_not_hide_the_prefix_behind_it);
    RUN_TEST(a_self_overlapping_prefix_is_found_behind_its_own_start);
    RUN_TEST(a_prefix_missing_its_first_bytes_is_not_a_prefix);
    RUN_TEST(prefix_bytes_with_no_name_behind_them_are_passed_over);
    RUN_TEST(a_name_longer_than_the_scan_reads_is_not_a_name);
    RUN_TEST(a_name_the_image_ends_inside_is_not_read);
    RUN_TEST(the_first_marker_decides_and_nothing_after_it_changes_the_answer);
    RUN_TEST(an_expresslrs_image_for_this_hardware_matches_by_its_own_name);
    RUN_TEST(a_camera_bridge_marker_decides_over_an_expresslrs_name_in_either_order);
    RUN_TEST(an_expresslrs_name_beside_a_marker_for_other_hardware_does_not_match);
    RUN_TEST(a_held_expresslrs_name_stands_until_a_marker_is_read);
    RUN_TEST(without_the_second_pattern_an_expresslrs_image_names_nothing);
    RUN_TEST(reset_forgets_the_last_image);
    RUN_TEST(an_image_for_this_hardware_is_written_and_selected_unprompted);
    RUN_TEST(an_image_for_other_hardware_waits_on_the_warning_and_is_not_selected);
    RUN_TEST(an_expresslrs_image_for_this_hardware_is_selected_unprompted_and_said_to_be_one);
    RUN_TEST(a_bridge_image_carrying_its_expresslrs_identity_is_a_bridge_image);
    RUN_TEST(an_expresslrs_image_for_other_hardware_waits_on_the_warning);
    RUN_TEST(a_dedicated_target_takes_no_expresslrs_image_unprompted);
    RUN_TEST(an_image_naming_nothing_waits_on_the_warning_with_no_name);
    RUN_TEST(confirming_the_warning_selects_the_image);
    RUN_TEST(cancelling_the_warning_gives_the_candidate_up_and_returns_to_no_update);
    RUN_TEST(a_new_upload_gives_up_a_candidate_that_is_waiting);
    RUN_TEST(the_scan_starts_again_with_each_upload);
    RUN_TEST(a_write_the_updater_refuses_fails_the_update_with_its_reason);
    RUN_TEST(a_slot_the_updater_will_not_open_fails_the_update);
    RUN_TEST(an_image_the_updater_rejects_on_completion_is_a_failed_update);
    RUN_TEST(a_connection_that_ends_first_fails_the_update_and_selects_nothing);
    RUN_TEST(a_connection_closing_after_the_transfer_disturbs_nothing);
    RUN_TEST(an_upload_holding_no_bytes_fails_without_asking_the_updater);
    RUN_TEST(a_failed_update_is_retried_without_anything_else);
    RUN_TEST(a_second_upload_does_not_disturb_one_under_way_or_one_selected);
    RUN_TEST(the_warnings_answers_mean_nothing_before_there_is_a_warning);
    RUN_TEST(every_failure_is_a_distinct_identifier_that_fits);
    return UNITY_END();
}
