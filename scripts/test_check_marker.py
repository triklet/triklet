#!/usr/bin/env python3
"""check_marker's reading of an image's ExpressLRS target identity."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_marker  # noqa: E402

P = check_marker.ELRS_PREFIX
NUL = bytes([0])
NAME = 'UNIFIED_ESP32_2400_RX'
IDENTITY = P + NAME.encode() + NUL
HEAD = b'\xE9\x05\x02\x20 an image '


class ElrsIdentity(unittest.TestCase):
    def test_prefix_then_name_is_an_identity(self):
        data = NUL * 9 + IDENTITY + b'rest'
        self.assertEqual(check_marker.elrs_identities(data), [(9, NAME)])

    def test_the_prefix_by_itself_is_not(self):
        data = b'ab' + P + NUL + NAME.encode() + NUL
        self.assertEqual(check_marker.elrs_identities(data), [])

    def test_the_name_by_itself_is_not(self):
        self.assertEqual(check_marker.elrs_identities(NAME.encode() + NUL + P), [])

    def test_bytes_no_scan_reads_as_a_name_are_not(self):
        self.assertEqual(check_marker.elrs_identities(P + b'ab cd' + NUL), [])
        self.assertEqual(check_marker.elrs_identities(P + b'ab' + bytes([1, 0])), [])
        self.assertEqual(check_marker.elrs_identities(P + b'abc'), [])

    def test_every_one_is_reported(self):
        data = P + b'a' + NUL + P + b'b' + NUL
        self.assertEqual(check_marker.elrs_identities(data), [(0, 'a'), (6, 'b')])


class ElrsUpdater(unittest.TestCase):
    """The port of ExpressLRS 4.1.0's updater scan (devWIFI.cpp)."""

    def test_it_finds_the_whole_sequence(self):
        self.assertTrue(check_marker.elrs_updater_accepts(HEAD + IDENTITY + b'rest', NAME))

    def test_the_zero_byte_is_part_of_it(self):
        # sizeof(target_name): a longer name that begins with this one is another target.
        self.assertFalse(check_marker.elrs_updater_accepts(HEAD + P + b'UNIFIED_ESP32_2400_RXX' + NUL, NAME))
        self.assertFalse(check_marker.elrs_updater_accepts(HEAD + P + NAME.encode(), NAME))

    def test_another_target_is_not_this_one(self):
        self.assertFalse(check_marker.elrs_updater_accepts(HEAD + P + b'UNIFIED_ESP32C3_LR1121_RX' + NUL, NAME))

    def test_it_loses_the_sequence_behind_a_byte_that_breaks_a_start(self):
        # Upstream's scan does not try the breaking byte again; the bridge's does.
        self.assertFalse(check_marker.elrs_updater_accepts(HEAD + P[:1] + IDENTITY, NAME))
        self.assertTrue(check_marker.elrs_updater_accepts(HEAD + P[:1] + b'x' + IDENTITY, NAME))

    def test_a_gzipped_image_is_taken_unscanned(self):
        self.assertTrue(check_marker.elrs_updater_accepts(b'\x1F\x8B rest', NAME))


class ElrsProblem(unittest.TestCase):
    def test_an_elrs_derived_image_with_its_one_identity_passes(self):
        self.assertIsNone(check_marker.elrs_problem(HEAD + IDENTITY + b'rest', NAME))

    def test_an_elrs_derived_image_without_it_fails(self):
        self.assertIn('expected exactly', check_marker.elrs_problem(HEAD + P + NUL, NAME))

    def test_another_name_or_a_second_one_fails(self):
        other = P + b'UNIFIED_ESP32C3_LR1121_RX' + NUL
        self.assertIn('expected exactly', check_marker.elrs_problem(HEAD + other, NAME))
        self.assertIn('expected exactly', check_marker.elrs_problem(HEAD + IDENTITY + other, NAME))
        self.assertIn('expected exactly', check_marker.elrs_problem(HEAD + IDENTITY + IDENTITY, NAME))

    def test_one_the_updater_would_miss_fails(self):
        self.assertIn('does not find it', check_marker.elrs_problem(HEAD + P[:1] + IDENTITY, NAME))

    def test_a_dedicated_image_names_none(self):
        self.assertIsNone(check_marker.elrs_problem(HEAD + P + NUL, None))
        self.assertIn('dedicated', check_marker.elrs_problem(HEAD + IDENTITY, None))


if __name__ == '__main__':
    unittest.main()
