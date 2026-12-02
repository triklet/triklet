"""check_identity's suite: python -m unittest discover -s scripts -p "test_*.py"."""
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_identity import scan_text  # noqa: E402


def found(text, path='lib/app/x.cpp'):
    return [w for _, _, w in scan_text(path, text)]


class CheckIdentity(unittest.TestCase):
    def test_selecting_on_a_target_mcu_or_board_is_found(self):
        for line in ('#if defined(CB_TARGET_SUPERD)', '#ifdef PLATFORM_ESP32_C3',
                     '#elif CONFIG_IDF_TARGET_ESP32C3', '#ifndef CB_MCU_ESP32',
                     '#if defined(ARDUINO_ESP32C3_DEV)', '  #  if CB_TARGET_NAME'):
            self.assertTrue(found(line), line)

    def test_comparing_an_identity_value_is_found(self):
        for line in ('if (strcmp(CB_TARGET_NAME, "superd") == 0) {',
                     'bool bench = targetName() == kBench;',
                     'if (String(CB_TARGET_DISPLAY_NAME).startsWith("BETAFPV"))'):
            self.assertTrue(found(line), line)

    def test_reading_an_identity_value_is_allowed(self):
        for line in ('gMaintActions(gFcSerial, targetName(), nullptr);',
                     'out("on %s", CB_TARGET_NAME);',
                     'const char *const kImageName = "osd_bench " CB_TARGET_NAME;',
                     'out("== on %s != // x", CB_TARGET_NAME);'):
            self.assertEqual(found(line), [], line)

    def test_branching_on_a_capability_is_allowed(self):
        for line in ('#if CB_LOCAL_INPUT', '#if defined(CB_INDICATOR_KIND_GPIO)',
                     '#if CONFIG_FREERTOS_UNICORE', '#if defined(CB_MAINT_BENCH)'):
            self.assertEqual(found(line), [], line)

    def test_a_numbered_gpio_is_found_in_product_code_only(self):
        self.assertTrue(found('digitalWrite(12, HIGH);'))
        self.assertTrue(found('pinMode( GPIO_NUM_9 , OUTPUT);'))
        self.assertEqual(found('digitalWrite(CB_INDICATOR_PIN, HIGH);'), [])
        self.assertEqual(found('digitalWrite(12, HIGH);', path='spike/x.cpp'), [])

    def test_comments_are_not_code(self):
        self.assertEqual(found('// #if defined(CB_TARGET_SUPERD)\n/* digitalWrite(12, 1);\n'
                               '#ifdef PLATFORM_ESP32_C3 */'), [])


if __name__ == '__main__':
    unittest.main()
