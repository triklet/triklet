#include <string>
#include <unity.h>

#include "FrameWrite.h"
#include "ResponseShare.h"

namespace
{

const std::string kHead = "event: status\ndata: ";
const std::string kDoc = "{\"mode\":\"Setup\",\"cameras\":{\"paired\":1}}";
const std::string kTail = "\n\n";
const uint32_t kNow = 5000;
const uint32_t kGeneration = 7;
const size_t kWindow = 8;
const size_t kNoLimit = SIZE_MAX;

struct Socket
{
    size_t room = kNoLimit;
    std::string taken;
    int sends = 0;
    bool aborted = false;

    size_t space() const { return room; }

    size_t add(const char *bytes, size_t n)
    {
        n = n < room ? n : room;
        taken.append(bytes, n);
        room -= n;
        return n;
    }

    bool send()
    {
        sends++;
        return true;
    }

    int8_t abort()
    {
        aborted = true;
        return 0;
    }
};

struct Document
{
    std::string text = kDoc;
    uint32_t generation = kGeneration;
    std::string reads;

    uint16_t read(uint32_t of, uint16_t from, char *into, uint16_t count)
    {
        reads += std::to_string(from) + "+" + std::to_string(count) + " ";
        if (of != generation || (size_t)from + count > text.size())
        {
            return 0;
        }
        text.copy(into, count, from);
        return count;
    }
};

char gWindow[kWindow];

struct Word
{
    uint32_t value = 0;
    uint32_t get() const { return value; }
    void set(uint32_t v) { value = v; }
};

struct Count
{
    Word open;
    Word unacked;
};

StreamFrame begun(uint32_t now = kNow)
{
    StreamFrame f;
    f.begin((uint16_t)kHead.size(), (uint16_t)kDoc.size(), (uint16_t)kTail.size(), now, kGeneration);
    return f;
}

Pass passAt(uint32_t now)
{
    return {now, true, false, false};
}

Go write(Socket &socket, StreamFrame &frame, Document &doc, Pass &pass, size_t unackedMax = kNoLimit,
         const char *body = nullptr)
{
    const FrameRoom room = {gWindow, kWindow, unackedMax};
    return writeFrame(socket, frame, kHead.c_str(), body, kTail.c_str(), pass, room,
                      [&doc](uint32_t of, uint16_t from, char *into, uint16_t count) {
                          return doc.read(of, from, into, count);
                      });
}

} // namespace

void setUp() {}
void tearDown() {}

static void a_frame_is_its_head_its_document_and_its_tail()
{
    Socket socket;
    Document doc;
    StreamFrame frame = begun();
    Pass pass = passAt(kNow);
    TEST_ASSERT_EQUAL((int)Go::Done, (int)write(socket, frame, doc, pass));
    TEST_ASSERT_TRUE(kHead + kDoc + kTail == socket.taken);
    TEST_ASSERT_EQUAL_STRING("0+8 8+8 16+8 24+8 32+7 ", doc.reads.c_str());
    TEST_ASSERT_TRUE(pass.wrote);
    TEST_ASSERT_FALSE(pass.hold);
    TEST_ASSERT_EQUAL(1, socket.sends);
    TEST_ASSERT_FALSE(socket.aborted);
    TEST_ASSERT_FALSE(frame.writing());
    TEST_ASSERT_EQUAL_UINT32(socket.taken.size(), (uint32_t)frame.unacked());
}

static void a_socket_with_part_of_the_room_takes_that_part()
{
    const size_t rooms[] = {kWindow, kWindow + 1, kHead.size(), kHead.size() + 5, 64};
    for (size_t each : rooms)
    {
        Socket socket;
        Document doc;
        StreamFrame frame = begun();
        Go go = Go::Going;
        for (int i = 0; i < 100 && go == Go::Going; i++)
        {
            socket.room = each;
            Pass pass = passAt(kNow);
            go = write(socket, frame, doc, pass);
            TEST_ASSERT_TRUE(socket.taken.size() <= kHead.size() + kDoc.size() + kTail.size());
        }
        TEST_ASSERT_EQUAL((int)Go::Done, (int)go);
        TEST_ASSERT_TRUE(kHead + kDoc + kTail == socket.taken);
        TEST_ASSERT_FALSE(socket.aborted);
    }

    Socket socket;
    Document doc;
    StreamFrame frame = begun();
    socket.room = 5;
    Pass pass = passAt(kNow);
    TEST_ASSERT_EQUAL((int)Go::Going, (int)write(socket, frame, doc, pass));
    TEST_ASSERT_TRUE(kHead.substr(0, 5) == socket.taken);
    TEST_ASSERT_TRUE(pass.wrote);
    TEST_ASSERT_EQUAL(1, socket.sends);
    TEST_ASSERT_TRUE(doc.reads.empty());

    Pass none = passAt(kNow);
    TEST_ASSERT_EQUAL((int)Go::Going, (int)write(socket, frame, doc, none));
    TEST_ASSERT_FALSE(none.wrote);
    TEST_ASSERT_EQUAL(1, socket.sends);
}

static void the_unacked_bound_stops_a_go()
{
    Socket socket;
    Document doc;
    StreamFrame frame = begun();
    Pass pass = passAt(kNow);
    TEST_ASSERT_EQUAL((int)Go::Going, (int)write(socket, frame, doc, pass, 12));
    TEST_ASSERT_TRUE(kHead.substr(0, 12) == socket.taken);
    frame.acked(12);
    TEST_ASSERT_EQUAL((int)Go::Going, (int)write(socket, frame, doc, pass, 12));
    TEST_ASSERT_EQUAL_UINT32(24, (uint32_t)socket.taken.size());
}

static void a_failed_read_resets_the_stream()
{
    Socket socket;
    Document doc;
    StreamFrame frame = begun();
    socket.room = kHead.size() + kWindow;
    Pass pass = passAt(kNow);
    TEST_ASSERT_EQUAL((int)Go::Going, (int)write(socket, frame, doc, pass));
    TEST_ASSERT_TRUE(kHead + kDoc.substr(0, kWindow) == socket.taken);

    doc.generation++;
    socket.room = kNoLimit;
    Pass later = passAt(kNow + 1);
    TEST_ASSERT_EQUAL((int)Go::Dead, (int)write(socket, frame, doc, later));
    TEST_ASSERT_TRUE(socket.aborted);
    TEST_ASSERT_FALSE(later.wrote);
    TEST_ASSERT_TRUE(kHead + kDoc.substr(0, kWindow) == socket.taken);

    Socket first;
    Document gone;
    gone.generation++;
    StreamFrame fresh = begun();
    Pass pass2 = passAt(kNow);
    TEST_ASSERT_EQUAL((int)Go::Dead, (int)write(first, fresh, gone, pass2));
    TEST_ASSERT_TRUE(kHead == first.taken);
    TEST_ASSERT_TRUE(pass2.wrote);
    TEST_ASSERT_EQUAL(1, first.sends);
    TEST_ASSERT_TRUE(first.aborted);
}

static void a_frame_stuck_past_the_hold_is_reset()
{
    Socket socket;
    Document doc;
    StreamFrame frame = begun();
    socket.room = 5;
    Pass pass = passAt(kNow);
    TEST_ASSERT_EQUAL((int)Go::Going, (int)write(socket, frame, doc, pass));

    socket.room = 0;
    Pass before = passAt(kNow + kFrameHoldMs - 1);
    TEST_ASSERT_EQUAL((int)Go::Going, (int)write(socket, frame, doc, before));
    TEST_ASSERT_FALSE(socket.aborted);

    socket.room = kNoLimit;
    Pass at = passAt(kNow + kFrameHoldMs);
    TEST_ASSERT_EQUAL((int)Go::Dead, (int)write(socket, frame, doc, at));
    TEST_ASSERT_TRUE(socket.aborted);
    TEST_ASSERT_FALSE(at.wrote);
    TEST_ASSERT_EQUAL_UINT32(5, (uint32_t)socket.taken.size());
    TEST_ASSERT_TRUE(doc.reads.empty());
}

static void a_written_frame_is_done()
{
    StreamFrame none;
    Socket socket;
    Document doc;
    Pass pass = passAt(kNow);
    TEST_ASSERT_EQUAL((int)Go::Done, (int)write(socket, none, doc, pass));
    TEST_ASSERT_FALSE(pass.wrote);
    TEST_ASSERT_EQUAL(0, socket.sends);

    StreamFrame frame = begun();
    TEST_ASSERT_EQUAL((int)Go::Done, (int)write(socket, frame, doc, pass));
    Pass later = passAt(kNow + 10 * kFrameHoldMs);
    TEST_ASSERT_EQUAL((int)Go::Done, (int)write(socket, frame, doc, later));
    TEST_ASSERT_FALSE(later.wrote);
    TEST_ASSERT_FALSE(socket.aborted);
    TEST_ASSERT_EQUAL(1, socket.sends);
}

static void a_body_in_hand_is_written_as_the_socket_has_room()
{
    const std::string body(100, 'b');
    Socket socket;
    Document doc;
    StreamFrame frame;
    frame.begin((uint16_t)kHead.size(), (uint32_t)body.size(), (uint16_t)kTail.size(), kNow);
    socket.room = kHead.size() + 3;
    Pass pass = passAt(kNow);
    TEST_ASSERT_EQUAL((int)Go::Going, (int)write(socket, frame, doc, pass, kNoLimit, body.c_str()));
    TEST_ASSERT_TRUE(kHead + body.substr(0, 3) == socket.taken);

    socket.room = 1;
    Pass late = passAt(kNow + 10 * kFrameHoldMs);
    TEST_ASSERT_EQUAL((int)Go::Going, (int)write(socket, frame, doc, late, kNoLimit, body.c_str()));
    TEST_ASSERT_FALSE(socket.aborted);
    TEST_ASSERT_EQUAL_UINT32(kHead.size() + 4, (uint32_t)socket.taken.size());

    socket.room = kNoLimit;
    TEST_ASSERT_EQUAL((int)Go::Done, (int)write(socket, frame, doc, late, kNoLimit, body.c_str()));
    TEST_ASSERT_TRUE(kHead + body + kTail == socket.taken);
    TEST_ASSERT_TRUE(doc.reads.empty());
    TEST_ASSERT_EQUAL(3, socket.sends);

    Socket other;
    StreamFrame response;
    response.begin((uint16_t)kHead.size(), (uint32_t)body.size(), 0, kNow);
    Pass first = passAt(kNow);
    const FrameRoom room = {gWindow, kWindow, 64};
    const auto unread = [](uint32_t, uint16_t, char *, uint16_t) -> uint16_t {
        TEST_FAIL_MESSAGE("a body in hand is not read");
        return 0;
    };
    TEST_ASSERT_EQUAL((int)Go::Going,
                      (int)writeFrame(other, response, kHead.c_str(), body.c_str(), "", first, room, unread));
    TEST_ASSERT_TRUE((kHead + body).substr(0, 64) == other.taken);
    response.acked(64);
    TEST_ASSERT_EQUAL((int)Go::Done,
                      (int)writeFrame(other, response, kHead.c_str(), body.c_str(), "", first, room, unread));
    TEST_ASSERT_TRUE(kHead + body == other.taken);
}

static void a_response_writes_waits_for_its_acks_and_ends()
{
    Count count;
    ResponseShare<Count> share;
    share.open(count);
    ResponseState s = ResponseState::Content;
    s = share.settle(s, 100, false);
    TEST_ASSERT_EQUAL((int)ResponseState::Content, (int)s);
    s = share.settle(s, 300, true);
    TEST_ASSERT_EQUAL((int)ResponseState::WaitAck, (int)s);
    s = share.settle(s, 10, false);
    TEST_ASSERT_EQUAL((int)ResponseState::WaitAck, (int)s);
    s = share.settle(s, 0, false);
    TEST_ASSERT_EQUAL((int)ResponseState::End, (int)s);
    TEST_ASSERT_EQUAL((int)ResponseState::End, (int)share.settle(s, 0, true));

    TEST_ASSERT_EQUAL((int)ResponseState::End, (int)share.settle(ResponseState::Content, 0, true));
    TEST_ASSERT_EQUAL((int)ResponseState::Content, (int)share.settle(ResponseState::Content, 0, false));
    TEST_ASSERT_EQUAL((int)ResponseState::Other, (int)share.settle(ResponseState::Other, 0, true));
}

static void a_response_counts_itself_and_its_unacked_bytes()
{
    Count count;
    ResponseShare<Count> a;
    ResponseShare<Count> b;
    a.open(count);
    b.open(count);
    TEST_ASSERT_EQUAL_UINT32(2, count.open.value);

    (void)a.settle(ResponseState::Content, 1000, false);
    (void)b.settle(ResponseState::Content, 200, false);
    TEST_ASSERT_EQUAL_UINT32(1200, count.unacked.value);
    (void)a.settle(ResponseState::Content, 1500, false);
    TEST_ASSERT_EQUAL_UINT32(1700, count.unacked.value);
    (void)a.settle(ResponseState::WaitAck, 400, false);
    TEST_ASSERT_EQUAL_UINT32(600, count.unacked.value);

    a.close();
    TEST_ASSERT_EQUAL_UINT32(1, count.open.value);
    TEST_ASSERT_EQUAL_UINT32(200, count.unacked.value);
    (void)b.settle(ResponseState::WaitAck, 0, false);
    b.close();
    TEST_ASSERT_EQUAL_UINT32(0, count.open.value);
    TEST_ASSERT_EQUAL_UINT32(0, count.unacked.value);

    ResponseShare<Count> none;
    TEST_ASSERT_EQUAL((int)ResponseState::WaitAck, (int)none.settle(ResponseState::Content, 5, true));
    none.close();
    TEST_ASSERT_EQUAL_UINT32(0, count.open.value);
    TEST_ASSERT_EQUAL_UINT32(0, count.unacked.value);
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(a_frame_is_its_head_its_document_and_its_tail);
    RUN_TEST(a_socket_with_part_of_the_room_takes_that_part);
    RUN_TEST(the_unacked_bound_stops_a_go);
    RUN_TEST(a_failed_read_resets_the_stream);
    RUN_TEST(a_frame_stuck_past_the_hold_is_reset);
    RUN_TEST(a_written_frame_is_done);
    RUN_TEST(a_body_in_hand_is_written_as_the_socket_has_room);
    RUN_TEST(a_response_writes_waits_for_its_acks_and_ends);
    RUN_TEST(a_response_counts_itself_and_its_unacked_bytes);
    return UNITY_END();
}
