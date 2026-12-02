// The page's paths: a path takes its own URL and its "/"-extensions, and the
// longest path that takes a URL has it.

#include <unity.h>

#include "PagePaths.h"

void setUp() {}
void tearDown() {}

struct Entry
{
    const char *path;
};

static const Entry kEntries[] = {
    {"/api/cameras"},
    {"/api/cameras/remove"},
    {"/api/pair"},
    {"/"},
};
static const size_t kCount = sizeof kEntries / sizeof kEntries[0];

static void a_path_takes_its_own_url()
{
    TEST_ASSERT_EQUAL_UINT(9, pagePathTakes("/api/pair", "/api/pair"));
}

static void a_path_takes_its_slash_extensions()
{
    TEST_ASSERT_EQUAL_UINT(9, pagePathTakes("/api/pair", "/api/pair/"));
    TEST_ASSERT_EQUAL_UINT(9, pagePathTakes("/api/pair", "/api/pair/now"));
}

static void a_path_does_not_take_a_longer_name()
{
    TEST_ASSERT_EQUAL_UINT(0, pagePathTakes("/api/pair", "/api/pairing"));
    TEST_ASSERT_EQUAL_UINT(0, pagePathTakes("/api/pair", "/api/pai"));
    TEST_ASSERT_EQUAL_UINT(0, pagePathTakes("/api/pair", "/api"));
}

static void the_root_does_not_take_the_paths_under_it()
{
    TEST_ASSERT_EQUAL_UINT(1, pagePathTakes("/", "/"));
    TEST_ASSERT_EQUAL_UINT(0, pagePathTakes("/", "/licence"));
    TEST_ASSERT_EQUAL_UINT(0, pagePathTakes("/", ""));
}

static void the_longer_path_has_its_own_url_in_either_order()
{
    TEST_ASSERT_EQUAL_UINT(1, pagePathFind(kEntries, kCount, "/api/cameras/remove"));
    static const Entry kReversed[] = {{"/api/cameras/remove"}, {"/api/cameras"}};
    TEST_ASSERT_EQUAL_UINT(0, pagePathFind(kReversed, 2, "/api/cameras/remove"));
    TEST_ASSERT_EQUAL_UINT(1, pagePathFind(kReversed, 2, "/api/cameras"));
}

static void the_shorter_path_keeps_its_other_extensions()
{
    TEST_ASSERT_EQUAL_UINT(0, pagePathFind(kEntries, kCount, "/api/cameras"));
    TEST_ASSERT_EQUAL_UINT(0, pagePathFind(kEntries, kCount, "/api/cameras/other"));
}

static void a_url_no_path_takes_finds_none()
{
    TEST_ASSERT_EQUAL_UINT(kCount, pagePathFind(kEntries, kCount, "/api/status"));
    TEST_ASSERT_EQUAL_UINT(kCount, pagePathFind(kEntries, kCount, "/api"));
    TEST_ASSERT_EQUAL_UINT(3, pagePathFind(kEntries, kCount, "/"));
}

static void an_empty_table_finds_none()
{
    TEST_ASSERT_EQUAL_UINT(0, pagePathFind(kEntries, 0, "/api/pair"));
}

int main()
{
    UNITY_BEGIN();
    RUN_TEST(a_path_takes_its_own_url);
    RUN_TEST(a_path_takes_its_slash_extensions);
    RUN_TEST(a_path_does_not_take_a_longer_name);
    RUN_TEST(the_root_does_not_take_the_paths_under_it);
    RUN_TEST(the_longer_path_has_its_own_url_in_either_order);
    RUN_TEST(the_shorter_path_keeps_its_other_extensions);
    RUN_TEST(a_url_no_path_takes_finds_none);
    RUN_TEST(an_empty_table_finds_none);
    return UNITY_END();
}
