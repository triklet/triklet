import contextlib
import io
import os
import tempfile
import unittest

import check_boundaries as cb

CLEAN = {
    'lib/Msp/msp_ids.h': ('    MSP_STATUS = 101,\n'
                          '    MSP2_SET_TEXT = 0x3007,                     // FC write: Betaflight\'s OSD text\n'
                          '    MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS = 0x2102, // FC write: INAV\'s OSD text\n'),
    'lib/FcLink/FcDialect.cpp': ('void a() { msp_.request(write_, osd_.payload, osd_.len, now); }\n'
                                 'B::B() : D(MSP2_SET_TEXT) {}\n'
                                 'I::I() : D(MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS) {}\n'),
    'lib/Osd/Compose.cpp': '#include "OsdCompose.h"\n',
    'lib/FcLink/Poll.cpp': '#include "MspClient.h"\nvoid c() { msp_.request(MSP_STATUS); }\n',
    'lib/GoPro/GoPro.cpp': '#include "GoPro.h"\n// GoPro over BLE\n',
    'platform/Ble/BleLink.cpp': '#include <NimBLEDevice.h>\n',
    'src/main.cpp': '#include <Arduino.h>\n',
    'lib/Rtos/RtosQueue.h': 'QueueHandle_t q_ = xQueueCreate(4, 8);\nportMUX_TYPE mux_;\n',
    'platform/SerialRestore/soc_support.h': '#define READ_REG(r) (*(volatile uint32_t *)(r))\n',
    'host/SitlStimulus.h': '#include "MspFrame.h"\n',
    'host/SitlStimulus.cpp': ('constexpr uint16_t kMspSetRawRc = 200;\n'
                              'void s() { mspEncodeFrame(kMspSetRawRc, rc, 16); }\n'),
}


class Tree(unittest.TestCase):
    def setUp(self):
        self.root = self.enterContext(tempfile.TemporaryDirectory())
        for rel, text in CLEAN.items():
            self.write(rel, text)

    def write(self, rel, text):
        path = os.path.join(self.root, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', newline='\n') as fh:
            fh.write(text)

    def append(self, rel, text):
        self.write(rel, CLEAN.get(rel, '') + text)

    def assertFlags(self, check, title):
        found = check(self.root)
        self.assertTrue(any(title in line for line in found), found)

    def test_clean_tree_passes(self):
        for check in cb.CHECKS:
            self.assertFalse(check(self.root), check.__name__)
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(cb.main(self.root), 0)

    def test_platform_include_in_a_pure_module(self):
        self.append('lib/Osd/Compose.cpp', '  #  include "esp_timer.h"\n')
        self.assertFlags(cb.pure_includes, 'Pure modules')

    def test_platform_include_in_a_lib_module_no_list_names(self):
        self.write('lib/WireBurst/WireBurst.cpp', '#include "esp_attr.h"\n')
        self.assertFlags(cb.pure_includes, 'Pure modules')

    def test_platform_include_in_a_core_module(self):
        self.write('app/Stage/Stage.cpp', '#include <NimBLEDevice.h>\n')
        self.assertFlags(cb.pure_includes, 'Pure modules')

    def test_platform_include_in_rtos_is_allowed(self):
        self.write('lib/Rtos/Task.cpp', '#include <freertos/task.h>\n')
        self.assertFalse(cb.pure_includes(self.root))

    def test_platform_include_outside_the_pure_modules_is_allowed(self):
        self.append('src/main.cpp', '#include <WiFi.h>\n')
        self.assertFalse(cb.pure_includes(self.root))

    def test_camera_name_on_the_fc_side(self):
        self.append('lib/FcLink/Poll.cpp', '// mirrors the DJI state\n')
        self.assertFlags(cb.camera_names, 'camera-protocol name')

    def test_camera_name_needs_a_whole_word_for_dji(self):
        self.append('lib/FcLink/Poll.cpp', 'int djinn;\n')
        self.assertFalse(cb.camera_names(self.root))

    def test_another_fc_write_named(self):
        self.append('lib/Msp/msp_ids.h', 'constexpr uint16_t MSP_SET_RAW_RC_X = 1;\n')
        self.assertFlags(cb.fc_writes, 'names a write')

    def test_another_inav_write_named(self):
        self.append('lib/Msp/msp_ids.h', '    MSP2_INAV_SET_MIXER = 0x2011,\n')
        self.assertFlags(cb.fc_writes, 'names a write')

    def test_an_fc_write_in_a_comment_is_prose(self):
        self.append('lib/Msp/msp_ids.h', '// MSP_EEPROM_WRITE is never sent\n')
        self.assertFalse(cb.fc_writes(self.root))

    def test_a_third_marked_write(self):
        self.append('lib/Msp/msp_ids.h', 'constexpr uint16_t kX = 1;  // FC write: extra\n')
        self.assertFlags(cb.fc_writes, 'marks 3 write(s)')

    def test_a_numbered_request(self):
        self.append('lib/FcLink/Poll.cpp', 'void d() { msp.request( 101); }\n')
        self.assertFlags(cb.fc_writes, 'spells its command as a number')

    def test_a_second_payload_site(self):
        self.append('src/main.cpp', 'void e() { msp.request(MSP_STATUS, p, n, cb); }\n')
        self.assertFlags(cb.fc_writes, '2 call site(s)')

    def test_the_payload_site_outside_the_dialect(self):
        self.write('lib/FcLink/FcDialect.cpp', 'B::B() : D(MSP2_SET_TEXT) {}\n')
        self.write('lib/FcLink/Writer.cpp', 'void a() { msp_.request(write_, p, n, now); }\n')
        self.assertFlags(cb.fc_writes, 'must be the one in')

    def test_an_osd_write_named_outside_the_dialect(self):
        self.append('lib/Osd/Compose.cpp', 'void g() { send(MSP2_SET_TEXT); }\n')
        self.assertFlags(cb.fc_writes, 'named outside')

    def test_an_osd_write_in_a_comment_is_prose(self):
        self.append('lib/Osd/Compose.cpp', '// MSP2_SET_TEXT carries the text\n')
        self.assertFalse(cb.fc_writes(self.root))

    def test_raw_rc_sent_from_the_bridge(self):
        self.append('lib/FcLink/Poll.cpp', 'void f() { msp.request(200, p, n, cb); }\n')
        self.assertFlags(cb.stimulus_fence, 'framed or requested outside')

    def test_raw_rc_in_prose_is_allowed(self):
        self.append('lib/FcLink/Poll.cpp', '// the stimulus sends MSP_SET_RAW_RC (200)\n')
        self.assertFalse(cb.stimulus_fence(self.root))

    def test_raw_rc_sent_from_a_stimulus_file_name_elsewhere(self):
        self.write('lib/FcLink/SitlStimulus.cpp', 'void f() { mspEncodeFrame(200, rc, 16); }\n')
        self.assertFlags(cb.stimulus_fence, 'framed or requested outside')

    def test_rc_command_named_in_msp_ids(self):
        self.append('lib/Msp/msp_ids.h', '// RC_OVERRIDE\n')
        self.assertFlags(cb.stimulus_fence, 'names an RC command')

    def test_raw_rc_declared_twice(self):
        self.append('host/Other.cpp', 'constexpr uint16_t kMspSetRawRc = 200;\n')
        self.assertFlags(cb.stimulus_fence, 'declared once')

    def test_raw_rc_declared_elsewhere_only(self):
        self.write('host/SitlStimulus.cpp', 'void s() {}\n')
        self.write('host/Other.cpp', 'constexpr uint16_t kMspSetRawRc = 200;\n')
        self.assertFlags(cb.stimulus_fence, 'declared once')

    def test_stimulus_includes_the_bridge_link(self):
        self.append('host/SitlStimulus.h', '#include "FcLink.h"\n')
        self.assertFlags(cb.stimulus_fence, 'own FC link')

    def test_a_primitive_outside_lib_rtos(self):
        for rel, line in (('lib/Camera/CameraTask.cpp', 'static SemaphoreHandle_t gLock;\n'),
                          ('platform/Ble/BleCentral.cpp', 'portENTER_CRITICAL(&mux_);\n'),
                          ('src/loop.cpp', 'std::atomic<bool> gDone;\n'),
                          ('src/main.cpp', 'static volatile bool gFlag;\n'),
                          ('lib/Osd/Compose.cpp', 'std :: mutex m;\n')):
            with self.subTest(rel=rel):
                self.setUp()
                self.append(rel, line)
                self.assertFlags(cb.primitives, 'outside lib/Rtos')

    def test_a_primitive_in_a_comment_or_a_literal_is_not_code(self):
        self.append('lib/Camera/CameraTask.cpp', '// a portMUX_TYPE would race here\n'
                                                 '/* xQueueSend */ const char *k = "volatile";\n')
        self.assertFalse(cb.primitives(self.root))

    def test_the_vendored_file_keeps_only_its_volatile(self):
        self.assertFalse(cb.primitives(self.root))
        self.append('platform/SerialRestore/soc_support.h', 'xSemaphoreTake(s, 0);\n')
        self.assertFlags(cb.primitives, 'outside lib/Rtos')

    def test_a_primitive_in_host_is_outside_the_rule(self):
        self.append('host/SitlStimulus.cpp', 'std::thread t;\n')
        self.assertFalse(cb.primitives(self.root))

    def test_the_standalone_wanting_the_channel_map(self):
        self.append('src/main.cpp', 'void p() { link.setRxMapWanted(true); }\n')
        self.assertFlags(cb.rx_map_wanted, 'Standalone')

    def test_the_channel_map_setter_in_prose_or_in_lib_is_allowed(self):
        self.append('src/main.cpp', '// no setRxMapWanted() here\n')
        self.write('lib/FcLink/FcLink.cpp', 'void F::setRxMapWanted(bool w) {}\n')
        self.assertFalse(cb.rx_map_wanted(self.root))

    def test_main_reports_and_fails(self):
        self.append('lib/Osd/Compose.cpp', '#include <freertos/task.h>\n')
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            self.assertEqual(cb.main(self.root), 1)
        self.assertIn('lib/Osd/Compose.cpp:2:#include <freertos/task.h>', out.getvalue())


if __name__ == '__main__':
    unittest.main()
