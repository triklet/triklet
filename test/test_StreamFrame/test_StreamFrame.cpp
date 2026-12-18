#include <string>
#include <unity.h>

#include "StreamFrame.h"

namespace
{

const std::string kHead = "event: status\ndata: ";
const std::string kBody = "{\"mode\":\"Setup\",\"cameras\":{\"paired\":1}}";
const std::string kTail = "\n\n";
const uint32_t kNow = 5000;
const size_t kNoLimit = SIZE_MAX;

StreamFrame begun(const std::string &body = kBody, const std::string &tail = kTail)
{
    StreamFrame f;
    f.begin((uint16_t)kHead.size(), (uint16_t)body.size(), (uint16_t)tail.size(), kNow);
    return f;
}

std::string write(StreamFrame &f, size_t space, const std::string &body = kBody, size_t window = kNoLimit,
                  size_t take = kNoLimit)
{
    std::string out;
    while (f.writing())
    {
        const StreamFrame::Span span = f.next(space - out.size(), window, kNoLimit);
        if (span.count == 0)
        {
            break;
        }
        TEST_ASSERT_TRUE(span.part != StreamFrame::Part::Done);
        const std::string &from = span.part == StreamFrame::Part::Head ? kHead : span.part == StreamFrame::Part::Body ? body
                                                                                                                      : kTail;
        TEST_ASSERT_TRUE((size_t)span.offset + span.count <= from.size());
        TEST_ASSERT_TRUE(span.count <= window);
        const size_t n = span.count < take ? span.count : take;
        out += from.substr(span.offset, n);
        f.wrote(n);
        if (n < span.count)
        {
            break;
        }
    }
    return out;
}

std::string writeAll(StreamFrame &f, size_t space, const std::string &body, size_t window, size_t take = kNoLimit)
{
    std::string out;
    for (size_t go = 0; f.writing() && go <= kHead.size() + body.size() + kTail.size(); go++)
    {
        const std::string part = write(f, space, body, window, take);
        TEST_ASSERT_TRUE(part.size() <= space);
        out += part;
    }
    TEST_ASSERT_FALSE(f.writing());
    TEST_ASSERT_EQUAL((int)StreamFrame::Part::Done, (int)f.next(space, window, kNoLimit).part);
    return out;
}

} // namespace

void setUp() {}
void tearDown() {}

static void goes_of_any_room_join_into_the_frame()
{
    const std::string whole = kHead + kBody + kTail;
    const size_t spaces[] = {1, 2, 3, 7, 19, 20, 21, 64, whole.size() - 1, whole.size(), 4096};
    for (size_t space : spaces)
    {
        StreamFrame f = begun();
        TEST_ASSERT_TRUE(f.writing());
        TEST_ASSERT_TRUE(write(f, 0).empty());
        TEST_ASSERT_TRUE(f.writing());
        TEST_ASSERT_TRUE(whole == writeAll(f, space, kBody, space));
        TEST_ASSERT_EQUAL_UINT32(whole.size(), (uint32_t)f.unacked());

        StreamFrame shortWrites = begun();
        TEST_ASSERT_TRUE(whole == writeAll(shortWrites, space, kBody, space, 5));
    }

    const std::string longBody(60000, 'x');
    StreamFrame longFrame = begun(longBody);
    TEST_ASSERT_TRUE(kHead + longBody + kTail == writeAll(longFrame, 1436, longBody, 1024));

    StreamFrame headOnly = begun("", "");
    TEST_ASSERT_TRUE(kHead == writeAll(headOnly, 4096, "", 1024));
}

static void a_span_never_crosses_a_part_or_the_room()
{
    StreamFrame none;
    TEST_ASSERT_FALSE(none.writing());
    TEST_ASSERT_EQUAL((int)StreamFrame::Part::Done, (int)none.next(1000, kNoLimit, kNoLimit).part);
    TEST_ASSERT_EQUAL_UINT16(0, none.next(1000, kNoLimit, kNoLimit).count);

    StreamFrame f = begun();
    StreamFrame::Span span = f.next(7, kNoLimit, kNoLimit);
    TEST_ASSERT_EQUAL((int)StreamFrame::Part::Head, (int)span.part);
    TEST_ASSERT_EQUAL_UINT16(0, span.offset);
    TEST_ASSERT_EQUAL_UINT16(7, span.count);
    f.wrote(7);

    span = f.next(1000, kNoLimit, kNoLimit);
    TEST_ASSERT_EQUAL((int)StreamFrame::Part::Head, (int)span.part);
    TEST_ASSERT_EQUAL_UINT16(7, span.offset);
    TEST_ASSERT_EQUAL_UINT16(kHead.size() - 7, span.count);
    f.wrote(span.count);

    span = f.next(1000, kNoLimit, kNoLimit);
    TEST_ASSERT_EQUAL((int)StreamFrame::Part::Body, (int)span.part);
    TEST_ASSERT_EQUAL_UINT16(0, span.offset);
    TEST_ASSERT_EQUAL_UINT16(kBody.size(), span.count);
    f.wrote(span.count);

    span = f.next(1, kNoLimit, kNoLimit);
    TEST_ASSERT_EQUAL((int)StreamFrame::Part::Tail, (int)span.part);
    TEST_ASSERT_EQUAL_UINT16(1, span.count);
}

static void a_body_span_waits_for_space_it_can_fill()
{
    StreamFrame f = begun();
    f.wrote(kHead.size());
    const size_t window = 16;

    StreamFrame::Span span = f.next(window - 1, window, kNoLimit);
    TEST_ASSERT_EQUAL((int)StreamFrame::Part::Body, (int)span.part);
    TEST_ASSERT_EQUAL_UINT16(0, span.count);
    TEST_ASSERT_EQUAL_UINT16(window, f.next(window, window, kNoLimit).count);
    TEST_ASSERT_EQUAL_UINT16(window, f.next(1000, window, kNoLimit).count);

    const size_t rest = 5;
    f.wrote(kBody.size() - rest);
    TEST_ASSERT_EQUAL_UINT16(0, f.next(rest - 1, window, kNoLimit).count);
    span = f.next(rest, window, kNoLimit);
    TEST_ASSERT_EQUAL_UINT16(kBody.size() - rest, span.offset);
    TEST_ASSERT_EQUAL_UINT16(rest, span.count);

    f.wrote(rest);
    TEST_ASSERT_EQUAL((int)StreamFrame::Part::Tail, (int)f.next(1, window, kNoLimit).part);
    TEST_ASSERT_EQUAL_UINT16(1, f.next(1, window, kNoLimit).count);
}

static void acks_count_down_what_was_written_across_frames()
{
    StreamFrame f = begun();
    TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)f.unacked());
    TEST_ASSERT_EQUAL_UINT32(30, (uint32_t)write(f, 30, kBody, 10).size());
    TEST_ASSERT_EQUAL_UINT32(30, (uint32_t)f.unacked());
    f.acked(10);
    TEST_ASSERT_EQUAL_UINT32(20, (uint32_t)f.unacked());
    TEST_ASSERT_TRUE(f.writing());

    f.acked(500);
    TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)f.unacked());

    const size_t rest = write(f, 4096).size();
    TEST_ASSERT_FALSE(f.writing());
    f.begin(27, 0, 0, kNow + 40);
    TEST_ASSERT_TRUE(f.writing());
    TEST_ASSERT_EQUAL_UINT32(rest, (uint32_t)f.unacked());
    f.wrote(f.next(4096, kNoLimit, kNoLimit).count);
    TEST_ASSERT_EQUAL_UINT32(rest + 27, (uint32_t)f.unacked());
    f.acked(rest);
    TEST_ASSERT_EQUAL_UINT32(27, (uint32_t)f.unacked());
}

static void the_unacked_cap_bounds_what_a_go_writes()
{
    const std::string body(200, 'x');
    const size_t window = 64;
    const size_t cap = 100;
    StreamFrame f = begun(body);
    const auto go = [&]() {
        size_t n = 0;
        for (StreamFrame::Span span = f.next(4096, window, cap); span.count != 0; span = f.next(4096, window, cap))
        {
            f.wrote(span.count);
            n += span.count;
        }
        return n;
    };

    TEST_ASSERT_EQUAL_UINT32(cap, (uint32_t)go());
    TEST_ASSERT_EQUAL_UINT32(cap, (uint32_t)f.unacked());
    TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)go());

    f.acked(30);
    TEST_ASSERT_EQUAL_UINT32(30, (uint32_t)go());
    TEST_ASSERT_EQUAL_UINT32(cap, (uint32_t)f.unacked());

    size_t written = cap + 30;
    while (f.writing())
    {
        f.acked(cap);
        const size_t n = go();
        TEST_ASSERT_TRUE(n != 0 && n <= cap);
        written += n;
    }
    TEST_ASSERT_EQUAL_UINT32(kHead.size() + body.size() + kTail.size(), (uint32_t)written);
}

static void a_frame_part_written_for_the_hold_limit_is_stuck()
{
    const uint32_t starts[] = {kNow, UINT32_MAX - 500};
    for (uint32_t start : starts)
    {
        StreamFrame f;
        TEST_ASSERT_FALSE(f.stuck(start + kFrameHoldMs));
        f.begin((uint16_t)kHead.size(), (uint16_t)kBody.size(), 0, start, 7);
        TEST_ASSERT_EQUAL_UINT32(7, f.document());
        TEST_ASSERT_FALSE(f.stuck(start));
        f.wrote(kHead.size());
        TEST_ASSERT_FALSE(f.stuck(start + kFrameHoldMs - 1));
        TEST_ASSERT_TRUE(f.stuck(start + kFrameHoldMs));

        f.wrote(kBody.size());
        TEST_ASSERT_FALSE(f.stuck(start + 10 * kFrameHoldMs));
    }
}

static void a_body_past_sixteen_bits_joins_whole()
{
    std::string body(70000, ' ');
    for (size_t i = 0; i < body.size(); i++)
    {
        body[i] = (char)('a' + i % 23);
    }
    StreamFrame f;
    f.begin((uint16_t)kHead.size(), (uint32_t)body.size(), (uint16_t)kTail.size(), kNow);
    TEST_ASSERT_TRUE(writeAll(f, 2920, body, 2920) == kHead + body + kTail);
}

static void readers_that_overlap_cannot_hold_the_document_until_it_is_stale()
{
    DocumentHold hold;
    StreamFrame readers[2];
    TEST_ASSERT_TRUE(hold.joinable(kNow));
    uint32_t released = 0;
    for (uint32_t now = kNow; now < kNow + 5 * kPageStaleMs; now += 10)
    {
        const bool joinable = hold.joinable(now);
        bool going = false;
        for (size_t i = 0; i < 2; i++)
        {
            StreamFrame &f = readers[i];
            if (f.stuck(now))
            {
                f = StreamFrame();
            }
            if (!f.writing() && joinable && now >= kNow + i * (kHoldJoinMs - 10))
            {
                f.begin((uint16_t)kHead.size(), (uint16_t)kBody.size(), 0, now, 1);
                f.wrote(1);
            }
            going |= f.writing();
        }
        released += hold.held && !going;
        hold.keep(going, now);
        TEST_ASSERT_TRUE(!hold.held || now - hold.sinceMs < kPageStaleMs);
    }
    TEST_ASSERT_TRUE(released >= 2);
}

static void a_hold_is_joined_only_while_it_is_young()
{
    const uint32_t start = UINT32_MAX - 100;
    DocumentHold hold;
    hold.keep(true, start);
    hold.keep(true, start + 300);
    TEST_ASSERT_TRUE(hold.joinable(start + kHoldJoinMs - 1));
    TEST_ASSERT_FALSE(hold.joinable(start + kHoldJoinMs));
    hold.keep(false, start + kHoldJoinMs);
    TEST_ASSERT_TRUE(hold.joinable(start + kHoldJoinMs));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(goes_of_any_room_join_into_the_frame);
    RUN_TEST(a_span_never_crosses_a_part_or_the_room);
    RUN_TEST(a_body_span_waits_for_space_it_can_fill);
    RUN_TEST(acks_count_down_what_was_written_across_frames);
    RUN_TEST(the_unacked_cap_bounds_what_a_go_writes);
    RUN_TEST(a_frame_part_written_for_the_hold_limit_is_stuck);
    RUN_TEST(a_body_past_sixteen_bits_joins_whole);
    RUN_TEST(readers_that_overlap_cannot_hold_the_document_until_it_is_stale);
    RUN_TEST(a_hold_is_joined_only_while_it_is_young);
    return UNITY_END();
}
