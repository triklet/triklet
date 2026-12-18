#include <string.h>
#include <unity.h>

#include "ElrsRestore.h"
#include "Maintenance.h"
#include "MspClient.h"
#include "WireBurst.h"
#include "msp_ids.h"

void setUp() {}
void tearDown() {}

namespace
{

const uint32_t kMspBaud = 115200;

uint8_t crc8(const uint8_t *data, uint8_t len)
{
    uint8_t crc = 0;
    for (uint8_t i = 0; i < len; i++)
    {
        crc ^= data[i];
        for (uint8_t bit = 0; bit < 8; bit++)
        {
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0xD5) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

uint8_t initSeq(uint8_t *out, const char *key = nullptr)
{
    const uint8_t keyLen = key ? (uint8_t)strlen(key) : 0;
    uint8_t n = 0;
    out[n++] = 0xEC;
    out[n++] = (uint8_t)(0x04 + keyLen);
    out[n++] = 0x32;
    out[n++] = 'b';
    out[n++] = 'l';
    for (uint8_t i = 0; i < keyLen; i++)
    {
        out[n++] = (uint8_t)key[i];
    }
    out[n] = crc8(out + 2, (uint8_t)(n - 2));
    return (uint8_t)(n + 1);
}

uint8_t trainingSeq(uint8_t *out)
{
    const uint8_t lead[] = {0x07, 0x07, 0x12, 0x20};
    memcpy(out, lead, sizeof lead);
    memset(out + sizeof lead, 0x55, 32);
    return sizeof lead + 32;
}

void feedAll(ElrsRestore &r, const uint8_t *b, uint8_t n)
{
    for (uint8_t i = 0; i < n; i++)
    {
        r.feed(b[i]);
    }
}

struct Rig
{
    ElrsRestore restore{kMspBaud};
    uint32_t frames = 0;

    void at(uint32_t now, bool inSetup = false) { restore.pass(now, inSetup, frames, 0); }

    void fcFrameAt(uint32_t now)
    {
        frames++;
        at(now);
    }

    void readingAt(uint32_t now, uint32_t baud) { restore.pass(now, false, frames, baud); }

    uint32_t busyAt(uint32_t base, bool inSetup = false)
    {
        const uint32_t now = base + ElrsRestore::kSilenceMs - 1;
        fcFrameAt(base);
        at(now, inSetup);
        return now;
    }
};

void the_trigger_upstream_sends_is_accepted_and_taken_once()
{
    Rig r;
    uint8_t f[32];
    r.at(1000);

    feedAll(r.restore, f, initSeq(f, "ESP82"));

    TEST_ASSERT_TRUE(r.restore.takeTrigger());
    TEST_ASSERT_EQUAL_UINT32(1, r.restore.accepted());
    TEST_ASSERT_EQUAL_UINT32(0, r.restore.rejected());

    TEST_ASSERT_FALSE(r.restore.takeTrigger());
}

void the_key_is_not_checked_whatever_it_is()
{
    const char *keys[] = {nullptr, "ESP82", "ESP32", "ESP32-C3"};
    for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
    {
        Rig r;
        uint8_t f[32];
        r.at(1000);
        feedAll(r.restore, f, initSeq(f, keys[i]));
        TEST_ASSERT_TRUE(r.restore.takeTrigger());
    }
}

void the_training_sequence_before_it_is_noise_and_costs_nothing()
{
    Rig r;
    uint8_t f[36];
    r.at(1000);

    feedAll(r.restore, f, trainingSeq(f));
    TEST_ASSERT_EQUAL_UINT32(0, r.restore.rejected());
    TEST_ASSERT_EQUAL_UINT32(36, r.restore.noise());

    feedAll(r.restore, f, initSeq(f, "ESP82"));
    TEST_ASSERT_TRUE(r.restore.takeTrigger());
}

void a_maintenance_frame_opens_nothing_here()
{
    Rig r;
    uint8_t f[kMaintFrameMax];
    r.at(1000);

    const uint8_t n = maintEncode((uint8_t)MaintVerb::Ping, nullptr, 0, f, sizeof(f));
    TEST_ASSERT_TRUE(n > 0);
    feedAll(r.restore, f, n);

    TEST_ASSERT_FALSE(r.restore.takeTrigger());
    TEST_ASSERT_EQUAL_UINT32(0, r.restore.accepted());
}

void upstreams_other_commands_are_rejected_and_not_ignored()
{
    for (int i = 0; i < 2; i++)
    {
        Rig r;
        uint8_t f[] = {0xEC, 0x04, 0x32, 'b', 'd', 0x00};
        r.at(1000);
        f[3] = i ? 'm' : 'b';
        f[4] = i ? 'm' : 'd';
        f[5] = crc8(f + 2, 3);
        feedAll(r.restore, f, sizeof(f));

        TEST_ASSERT_FALSE(r.restore.takeTrigger());
        TEST_ASSERT_EQUAL_UINT32(1, r.restore.rejected());
        TEST_ASSERT_EQUAL_INT((int)ElrsRestore::Reject::Command, (int)r.restore.lastReject());
    }
}

void each_field_is_rejected_on_its_own_and_the_next_frame_still_lands()
{
    struct Case
    {
        uint8_t index;
        uint8_t value;
        bool refreshCrc;
        ElrsRestore::Reject why;
    } cases[] = {
        {1, 0x03, true, ElrsRestore::Reject::Length},
        {1, 0x40, true, ElrsRestore::Reject::Length},
        {2, 0x28, true, ElrsRestore::Reject::Type},
        {0, 0x00, false, ElrsRestore::Reject::Crc},
    };

    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        Rig r;
        uint8_t f[32];
        r.at(1000);
        const uint8_t n = initSeq(f, "ESP82");
        if (cases[i].why == ElrsRestore::Reject::Crc)
        {
            f[n - 1] = (uint8_t)(f[n - 1] ^ 0xFF);
        }
        else
        {
            f[cases[i].index] = cases[i].value;
            if (cases[i].refreshCrc)
            {
                f[n - 1] = crc8(f + 2, (uint8_t)(n - 3));
            }
        }
        feedAll(r.restore, f, n);

        TEST_ASSERT_FALSE(r.restore.takeTrigger());
        TEST_ASSERT_EQUAL_INT((int)cases[i].why, (int)r.restore.lastReject());

        feedAll(r.restore, f, initSeq(f, "ESP82"));
        TEST_ASSERT_TRUE(r.restore.takeTrigger());
    }
}

void a_link_that_never_carried_msp_is_silent_and_the_trigger_is_admitted()
{
    Rig r;
    r.at(600000);
    TEST_ASSERT_TRUE(r.restore.silent());

    uint8_t f[32];
    feedAll(r.restore, f, initSeq(f, "ESP82"));
    TEST_ASSERT_TRUE(r.restore.takeTrigger());
    TEST_ASSERT_EQUAL_UINT32(0, r.restore.rejected());
}

void a_link_serving_msp_refuses_a_well_formed_trigger()
{
    Rig r;
    r.busyAt(1000);
    TEST_ASSERT_FALSE(r.restore.silent());

    uint8_t f[32];
    feedAll(r.restore, f, initSeq(f, "ESP82"));

    TEST_ASSERT_FALSE(r.restore.takeTrigger());
    TEST_ASSERT_EQUAL_UINT32(1, r.restore.rejected());
    TEST_ASSERT_EQUAL_INT((int)ElrsRestore::Reject::NotSilent, (int)r.restore.lastReject());
}

void setup_refuses_a_well_formed_trigger_on_a_silent_link()
{
    Rig r;
    r.at(5000, true);
    TEST_ASSERT_TRUE(r.restore.silent());

    uint8_t f[32];
    feedAll(r.restore, f, initSeq(f, "ESP82"));

    TEST_ASSERT_FALSE(r.restore.takeTrigger());
    TEST_ASSERT_EQUAL_UINT32(1, r.restore.rejected());
    TEST_ASSERT_EQUAL_INT((int)ElrsRestore::Reject::InSetup, (int)r.restore.lastReject());
}

void setup_outranks_a_busy_link_as_the_reported_reason()
{
    Rig r;
    r.busyAt(1000, true);
    TEST_ASSERT_FALSE(r.restore.silent());

    uint8_t f[32];
    feedAll(r.restore, f, initSeq(f, "ESP82"));

    TEST_ASSERT_FALSE(r.restore.takeTrigger());
    TEST_ASSERT_EQUAL_INT((int)ElrsRestore::Reject::InSetup, (int)r.restore.lastReject());
}

void leaving_setup_takes_the_same_trigger()
{
    Rig r;
    r.at(5000, true);

    uint8_t f[32];
    feedAll(r.restore, f, initSeq(f, "ESP82"));
    TEST_ASSERT_FALSE(r.restore.takeTrigger());

    r.at(5000, false);
    feedAll(r.restore, f, initSeq(f, "ESP82"));
    TEST_ASSERT_TRUE(r.restore.takeTrigger());
}

void silence_is_reached_at_the_bound_and_the_same_trigger_is_then_taken()
{
    Rig r;
    r.fcFrameAt(1000);
    r.at(1000 + ElrsRestore::kSilenceMs);
    TEST_ASSERT_TRUE(r.restore.silent());

    uint8_t f[32];
    feedAll(r.restore, f, initSeq(f, "ESP82"));
    TEST_ASSERT_TRUE(r.restore.takeTrigger());
}

void an_fc_that_speaks_again_closes_it_again()
{
    Rig r;
    r.at(5000);
    TEST_ASSERT_TRUE(r.restore.silent());
    r.fcFrameAt(5000);
    TEST_ASSERT_FALSE(r.restore.silent());
}

void a_working_link_never_leaves_the_msp_rate()
{
    Rig r;
    for (uint32_t t = 0; t < 1000; t += 7)
    {
        r.fcFrameAt(t);
        TEST_ASSERT_EQUAL_UINT32(kMspBaud, r.restore.listenRate());
    }
}

void a_silent_link_rests_at_the_msp_rate()
{
    Rig r;
    for (uint32_t t = 0; t < 1000; t++)
    {
        r.at(t);
        TEST_ASSERT_EQUAL_UINT32(kMspBaud, r.restore.listenRate());
    }
}

void the_training_bytes_alone_move_nothing()
{
    Rig r;
    uint8_t f[36];
    r.at(1000);
    feedAll(r.restore, f, trainingSeq(f));
    TEST_ASSERT_EQUAL_UINT32(kMspBaud, r.restore.listenRate());
}

void a_reading_holds_its_rate_across_the_gap_then_lapses()
{
    Rig r;
    const uint32_t t = 1000;
    r.readingAt(t, kElrsRxBaud);

    for (uint32_t d = 0; d < ElrsRestore::kRateHoldMs; d += 5)
    {
        r.at(t + d);
        TEST_ASSERT_EQUAL_UINT32(kElrsRxBaud, r.restore.listenRate());
    }
    r.at(t + ElrsRestore::kRateHoldMs);
    TEST_ASSERT_EQUAL_UINT32(kMspBaud, r.restore.listenRate());
}

void the_rate_lock_does_not_survive_the_fc_coming_back()
{
    Rig r;
    const uint32_t t = 1000;
    r.readingAt(t, kElrsRxBaud);
    TEST_ASSERT_EQUAL_UINT32(kElrsRxBaud, r.restore.listenRate());

    r.fcFrameAt(t);
    TEST_ASSERT_EQUAL_UINT32(kMspBaud, r.restore.listenRate());
}

struct Wire
{
    bool counters = true;
    uint32_t open = kMspBaud;
    WireBurst burst;
    uint32_t address = 0;
    uint32_t burstBaud = 0;

    void pass(Rig &r, uint32_t now)
    {
        uint32_t reading = 0;
        if (counters && burst.closed(address))
        {
            reading = burstBaud;
            burst.restarted(address);
        }
        r.readingAt(now, reading);
        open = r.restore.listenRate();
    }

    void send(Rig &r, const uint8_t *b, uint8_t n, uint32_t rate)
    {
        address += n;
        burstBaud = rate;
        for (uint8_t i = 0; i < n; i++)
        {
            r.restore.feed(open == rate ? b[i] : 0x00);
        }
    }
};

bool upstreamTrigger(bool counters)
{
    const uint32_t start = 1000;
    Rig r;
    Wire w;
    w.counters = counters;
    uint8_t training[36];
    const uint8_t m = trainingSeq(training);
    uint8_t trigger[16];
    const uint8_t n = initSeq(trigger);
    for (uint32_t t = start; t <= start + ElrsRestore::kRateHoldMs; t++)
    {
        w.pass(r, t);
        if (t == start)
        {
            w.send(r, training, m, kElrsRxBaud);
        }
        if (t == start + 200)
        {
            w.send(r, trigger, n, kElrsRxBaud);
        }
    }
    return r.restore.takeTrigger();
}

void the_single_upstream_trigger_is_taken()
{
    TEST_ASSERT_TRUE(upstreamTrigger(true));
}

void without_the_counters_the_trigger_is_never_taken()
{
    TEST_ASSERT_FALSE(upstreamTrigger(false));
}

void a_host_that_resends_is_taken_on_its_second_send()
{
    Rig r;
    Wire w;
    uint8_t trigger[16];
    const uint8_t n = initSeq(trigger);
    for (uint32_t t = 0; t <= 1300; t++)
    {
        w.pass(r, t);
        if (t == 1000)
        {
            w.send(r, trigger, n, kElrsRxBaud);
        }
        if (t == 1099)
        {
            TEST_ASSERT_FALSE(r.restore.takeTrigger());
        }
        if (t == 1100)
        {
            w.send(r, trigger, n, kElrsRxBaud);
        }
    }
    TEST_ASSERT_TRUE(r.restore.takeTrigger());
}

void a_reading_at_either_rate_holds_that_rate()
{
    struct
    {
        uint32_t clock, low, prior, held;
    } readings[] = {
        {80000000, 190, kMspBaud, kElrsRxBaud},
        {80000000, 694, kElrsRxBaud, kMspBaud},
        {40000000, 94, kMspBaud, kElrsRxBaud},
        {40000000, 346, kElrsRxBaud, kMspBaud},
    };
    for (const auto &rd : readings)
    {
        Rig r;
        r.readingAt(1000, rd.prior);
        r.readingAt(1050, rd.clock / rd.low);
        TEST_ASSERT_EQUAL_UINT32(rd.held, r.restore.listenRate());
        r.at(1050 + ElrsRestore::kRateHoldMs - 1);
        TEST_ASSERT_EQUAL_UINT32(rd.held, r.restore.listenRate());
    }
}

void a_burst_closes_on_the_first_pass_that_stores_nothing()
{
    WireBurst b;
    b.restarted(5);
    TEST_ASSERT_FALSE(b.closed(5));
    TEST_ASSERT_FALSE(b.closed(20));
    TEST_ASSERT_FALSE(b.closed(41));
    TEST_ASSERT_TRUE(b.closed(41));
}

void a_quiet_dwell_never_reads_the_counters()
{
    WireBurst b;
    b.restarted(41);
    for (int i = 0; i < 3; i++)
    {
        TEST_ASSERT_FALSE(b.closed(41));
    }
}

void a_reading_that_names_neither_rate_holds_nothing()
{
    const uint32_t pulse[] = {80000000 / 55, 80000000 / 437, kElrsRxBaud / 2, 0};
    for (int i = 0; i < 4; i++)
    {
        Rig r;
        r.readingAt(1000, pulse[i]);
        TEST_ASSERT_EQUAL_UINT32(kMspBaud, r.restore.listenRate());
    }
}

void a_reading_holds_nothing_on_a_working_link()
{
    Rig r;
    const uint32_t now = r.busyAt(1000);
    r.readingAt(now, kElrsRxBaud);
    TEST_ASSERT_EQUAL_UINT32(kMspBaud, r.restore.listenRate());
}

} // namespace

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(the_trigger_upstream_sends_is_accepted_and_taken_once);
    RUN_TEST(the_key_is_not_checked_whatever_it_is);
    RUN_TEST(the_training_sequence_before_it_is_noise_and_costs_nothing);
    RUN_TEST(a_maintenance_frame_opens_nothing_here);
    RUN_TEST(upstreams_other_commands_are_rejected_and_not_ignored);
    RUN_TEST(each_field_is_rejected_on_its_own_and_the_next_frame_still_lands);
    RUN_TEST(a_link_that_never_carried_msp_is_silent_and_the_trigger_is_admitted);
    RUN_TEST(a_link_serving_msp_refuses_a_well_formed_trigger);
    RUN_TEST(silence_is_reached_at_the_bound_and_the_same_trigger_is_then_taken);
    RUN_TEST(setup_refuses_a_well_formed_trigger_on_a_silent_link);
    RUN_TEST(setup_outranks_a_busy_link_as_the_reported_reason);
    RUN_TEST(leaving_setup_takes_the_same_trigger);
    RUN_TEST(an_fc_that_speaks_again_closes_it_again);
    RUN_TEST(a_working_link_never_leaves_the_msp_rate);
    RUN_TEST(a_silent_link_rests_at_the_msp_rate);
    RUN_TEST(the_training_bytes_alone_move_nothing);
    RUN_TEST(a_reading_holds_its_rate_across_the_gap_then_lapses);
    RUN_TEST(the_rate_lock_does_not_survive_the_fc_coming_back);
    RUN_TEST(the_single_upstream_trigger_is_taken);
    RUN_TEST(without_the_counters_the_trigger_is_never_taken);
    RUN_TEST(a_host_that_resends_is_taken_on_its_second_send);
    RUN_TEST(a_reading_at_either_rate_holds_that_rate);
    RUN_TEST(a_burst_closes_on_the_first_pass_that_stores_nothing);
    RUN_TEST(a_quiet_dwell_never_reads_the_counters);
    RUN_TEST(a_reading_that_names_neither_rate_holds_nothing);
    RUN_TEST(a_reading_holds_nothing_on_a_working_link);
    return UNITY_END();
}
