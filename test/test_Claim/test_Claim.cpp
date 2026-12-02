// Claim's contract, one task at a time; the compare-and-set itself is std::atomic's.

#include <stdint.h>
#include <unity.h>

#include "Claim.h"

enum class Holder : uint8_t
{
    Free,
    A,
    B,
};

void setUp() {}
void tearDown() {}

void a_free_claim_is_taken_and_a_held_one_refused()
{
    Claim<Holder, Holder::Free> c;
    TEST_ASSERT_TRUE(c.take(Holder::A));
    TEST_ASSERT_FALSE(c.take(Holder::B));
    TEST_ASSERT_FALSE(c.take(Holder::A));
    TEST_ASSERT_TRUE(c.holder() == Holder::A);
}

void only_the_holder_gives_it_back()
{
    Claim<Holder, Holder::Free> c;
    TEST_ASSERT_TRUE(c.take(Holder::A));
    c.give(Holder::B);
    TEST_ASSERT_TRUE(c.holder() == Holder::A);
    c.give(Holder::A);
    TEST_ASSERT_TRUE(c.holder() == Holder::Free);
    TEST_ASSERT_TRUE(c.take(Holder::B));
}

void a_new_claim_is_free_and_giving_it_back_changes_nothing()
{
    Claim<Holder, Holder::Free> c;
    c.give(Holder::A);
    TEST_ASSERT_TRUE(c.holder() == Holder::Free);
}

int main(int, char **)
{
    UNITY_BEGIN();
    RUN_TEST(a_free_claim_is_taken_and_a_held_one_refused);
    RUN_TEST(only_the_holder_gives_it_back);
    RUN_TEST(a_new_claim_is_free_and_giving_it_back_changes_nothing);
    return UNITY_END();
}
