import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_target  # noqa: E402
import target_model as tm  # noqa: E402

REAL = tm.upstream(tm.RELEASE)
FIRMWARE = {'esp32': 'Unified_ESP32_2400_RX', 'esp32c3': 'Unified_ESP32C3_2400_RX',
            'esp32s3': 'Unified_ESP32S3_2400_RX', 'esp8285': 'Unified_ESP8285_2400_RX',
            'esp32-c3': 'Unified_ESP32C3_2400_RX'}
S3_INI = 'src/targets/esp32s3-rx.ini'


class FakeUpstream:
    read = tm.Upstream.read
    digest = tm.Upstream.digest

    def __init__(self, layout, overlay=None, mcu='esp32', field_table=None):
        self.manifest = REAL.manifest
        self.files = dict(REAL.files)
        entry = {'product_name': 'ACME Test 2.4GHz RX', 'layout_file': 'Test.json',
                 'platform': mcu, 'firmware': FIRMWARE[mcu]}
        if overlay:
            entry['overlay'] = overlay
        self.files['artifact/' + tm.ARTIFACT_HARDWARE + 'targets.json'] = \
            json.dumps({'acme': {'rx_2400': {'test': entry}}}).encode()
        self.files['artifact/' + tm.ARTIFACT_HARDWARE + 'RX/Test.json'] = json.dumps(layout).encode()
        if field_table is not None:
            self.files['tag/src/lib/OPTIONS/hardware.cpp'] = field_table
        if FIRMWARE[mcu].startswith('Unified_ESP32S3'):
            self.manifest = dict(REAL.manifest, files=REAL.manifest['files'] + [
                {'source': 'tag', 'origin': S3_INI, 'path': 'tag/' + S3_INI, 'sha256': ''}])
            self.files['tag/' + S3_INI] = (
                b'[env_common_esp32s3rx]\nextends = env_common_esp32rx\nboard = esp32-s3-devkitc-1\n'
                b'[env:Unified_ESP32S3_2400_RX_via_UART]\nextends = env_common_esp32s3rx, radio_SX128X\n')


def spec(**kw):
    s = {'identity': 't', 'class': 'dedicated', 'class_reason': 'a test board',
         'upstream': {'release': tm.RELEASE, 'product': 'acme.rx_2400.test'},
         'geometry': {'absent': 'a test board'}, 'extensions': {}}
    s.update(kw)
    return s


def build(layout, overlay=None, mcu='esp32', **kw):
    return tm.compile_target('t', spec(**kw), FakeUpstream(layout, overlay, mcu))


def real(name):
    return tm.compile_named(name)


def steps(t):
    return [(q['pin'], q['level']) for q in t.quiesce]


class RealTargets(unittest.TestCase):
    def test_superd_regenerates_equivalently(self):
        t = real('superd')
        self.assertEqual((t.serial['serial_rx'][0], t.serial['serial_tx'][0]), (3, 1))
        self.assertEqual(steps(t), [(26, 0), (21, 0), (14, 0), (15, 0), (10, 0), (9, 0),
                                    (27, 1), (13, 1)])
        self.assertEqual(t.local_input['pin'], 0)
        self.assertTrue(t.local_input['pull_up'] and t.local_input['active_low'])
        self.assertEqual(t.indicator, {'kind': 'ws2812_grb', 'pin': 22, 'level': 48})
        self.assertEqual(t.geometry['app_slot'], 0x1E0000)
        self.assertEqual(t.geometry['source'], tm.ARTIFACT_PARTITIONS % 'Unified_ESP32_2400_RX')
        self.assertEqual((t.board, t.build_def['board']), ('pico32', 'esp32dev'))
        self.assertEqual(t.ineligible, [])
        self.assertEqual(t.display_name, 'BETAFPV SuperD')

    def test_the_s3_zero_is_authored_and_held_while_its_processor_is_unconfirmed(self):
        t = real('s3_zero')
        self.assertEqual((t.mcu, t.cls, t.layout, t.product), ('esp32s3', 'dedicated', None, None))
        self.assertEqual((t.serial['serial_rx'][0], t.serial['serial_tx'][0]), (44, 43))
        self.assertEqual(t.indicator, {'kind': 'ws2812_rgb', 'pin': 21, 'level': 48})
        self.assertEqual((t.local_input['pin'], t.local_input['pull_up'], t.local_input['active_low']),
                         (0, True, True))
        self.assertEqual(t.quiesce, [])
        self.assertEqual(t.geometry['app_slot'], 0x1E0000)
        self.assertIsNone(t.elrs_name)
        self.assertEqual(t.ineligible, [])
        with mock.patch.dict(tm.PROCESSOR_CONFIRMED, {'esp32s3': False}):
            self.assertEqual(real('s3_zero').ineligible, ['the esp32s3 is not yet confirmed on a board'])

    def test_the_s3_supermini_is_the_s3_zeros_package_with_its_own_indicator(self):
        t, z = real('s3_supermini'), real('s3_zero')
        self.assertEqual((t.mcu, t.cls, t.layout), ('esp32s3', 'dedicated', None))
        self.assertEqual(t.indicator, {'kind': 'ws2812_grb', 'pin': 48, 'level': 48})
        for field in ('serial', 'local_input', 'quiesce', 'geometry', 'ineligible'):
            self.assertEqual(getattr(t, field), getattr(z, field), field)

    def test_an_authored_description_is_held_to_the_loaders_rules(self):
        base = tm.load_target_files()['s3_zero']

        def authored(**change):
            spec = json.loads(json.dumps(base))
            for path, value in change.items():
                obj, keys = spec, path.split('.')
                for k in keys[:-1]:
                    obj = obj[k]
                if value is None:
                    del obj[keys[-1]]
                else:
                    obj[keys[-1]] = value
            return tm.compile_target('s3_zero', spec)

        authored()
        for change, why in (({'class': 'elrs-derived'}, 'only dedicated hardware is authored'),
                            ({'upstream.product': 'acme.rx_2400.test'}, 'drop upstream.product'),
                            ({'hardware.source': None}, 'hardware has no source'),
                            ({'hardware.source': {'read': '2026-11-18'}}, 'names the documentation'),
                            ({'hardware.pins': {}}, 'unknown key'),
                            ({'hardware.layout.serial_rxd': 44}, "not a field of upstream's loader"),
                            ({'hardware.layout.button': '0'}, "not upstream's INT"),
                            ({'geometry.elrs_compatible': True}, 'no ExpressLRS build')):
            with self.assertRaisesRegex(tm.TargetError, why, msg=str(change)):
                authored(**change)

    def test_superd_lna_gain_is_not_a_pin(self):
        t = real('superd')
        self.assertEqual(t.hw['power_lna_gain'], 12)
        self.assertNotIn(12, [q['pin'] for q in t.quiesce])
        self.assertNotIn('GPIO12', tm.render_header(t))

    def test_supermini_is_the_upstream_layout_and_unsupported(self):
        t = real('c3_supermini')
        self.assertEqual((t.serial['serial_rx'][0], t.serial['serial_tx'][0]), (20, 21))
        self.assertIn('primary UART default', t.serial['serial_rx'][1])
        self.assertEqual(t.indicator, {'kind': 'gpio', 'pin': 8, 'active_low': True})
        self.assertIsNone(t.local_input)
        self.assertEqual(steps(t), [])
        self.assertNotIn('radio_rst', t.hw)
        self.assertEqual(t.overlay['radio_nss'], None)
        self.assertTrue(any('Setup input' in r for r in t.ineligible))
        self.assertIn('#define CB_LOCAL_INPUT 0', tm.render_header(t))
        self.assertNotIn('CB_LOCAL_INPUT_PIN', tm.render_header(t))

    def test_supermini_boot_adds_the_local_input_and_elrs_geometry(self):
        bare, boot = real('c3_supermini'), real('c3_supermini_boot')
        self.assertEqual(boot.layout, bare.layout)
        self.assertEqual((boot.serial, boot.indicator, steps(boot)),
                         (bare.serial, bare.indicator, steps(bare)))
        self.assertEqual({k: boot.local_input[k] for k in ('pin', 'pull_up', 'active_low')},
                         {'pin': 9, 'pull_up': True, 'active_low': True})
        self.assertIn('extension', boot.local_input['source'])
        self.assertFalse(any('Setup input' in r for r in boot.ineligible))
        self.assertTrue(any('flash geometry' in r for r in bare.ineligible))
        self.assertFalse(any('flash geometry' in r for r in boot.ineligible))
        self.assertEqual(boot.geometry['source'],
                         tm.ARTIFACT_PARTITIONS % 'Unified_ESP32C3_2400_RX')
        self.assertEqual(boot.geometry['rows'], real('superd').geometry['rows'])
        self.assertEqual(boot.geometry['app_slot'], 0x1E0000)
        self.assertNotEqual(bare.marker, boot.marker)

    def test_the_supermini_caps_its_ap_and_the_superd_follows_upstream(self):
        self.assertEqual(real('superd').wifi_tx_power_qdbm, 78)
        self.assertEqual(real('c3_supermini').wifi_tx_power_qdbm, 34)
        self.assertEqual(real('c3_supermini_boot').wifi_tx_power_qdbm, 34)

    def test_one_ble_level_names_a_different_ordinal_on_each_part(self):
        for name in ('superd', 'superd_bringup'):
            t = real(name)
            self.assertEqual((t.ble_tx_power_dbm, t.ble_tx_power_level), (9, 7))
        for name in ('c3_supermini', 'c3_supermini_boot'):
            t = real(name)
            self.assertEqual((t.ble_tx_power_dbm, t.ble_tx_power_level), (9, 11))

    def test_only_the_c3_is_told_to_sleep_at_controller_start(self):
        for name in ('superd', 'superd_bringup'):
            t = real(name)
            self.assertFalse(t.ble_sleep_at_init)
            self.assertIn('#define CB_BLE_SLEEP_AT_INIT 0', tm.render_header(t))
        for name in ('c3_supermini', 'c3_supermini_boot', 'rr2'):
            t = real(name)
            self.assertTrue(t.ble_sleep_at_init)
            self.assertIn('#define CB_BLE_SLEEP_AT_INIT 1', tm.render_header(t))

    def test_each_processor_names_its_own_pulse_clock_and_write_address(self):
        for name in ('superd', 'superd_bringup'):
            h = tm.render_header(real(name))
            self.assertIn('#define CB_UART_PULSE_CLOCK_HZ 80000000', h)
            self.assertIn('#define CB_UART_RX_WADDR_SHIFT 13', h)
        for name in ('c3_supermini', 'c3_supermini_boot', 'rr2'):
            h = tm.render_header(real(name))
            self.assertIn('#define CB_UART_PULSE_CLOCK_HZ 40000000', h)
            self.assertIn('#define CB_UART_RX_WADDR_SHIFT 11', h)

    def test_bench_and_production_share_the_board(self):
        a, b = real('superd'), real('superd_bringup')
        self.assertEqual(steps(a), steps(b))
        self.assertNotEqual(a.marker, b.marker)

    def test_selection_names_every_target(self):
        text = tm.render_selection(tm.load_target_files())
        for name in tm.load_target_files():
            self.assertIn('defined(CB_TARGET_%s)' % name.upper(), text)
        self.assertIn('#error', text)


class LayoutSemantics(unittest.TestCase):
    def test_slash_keys_are_absent_whatever_their_type(self):
        t = build({'/button': 9, '/serial_rx': 'a note', '/led_rgb': True,
                   '/pwm_outputs': [1, 2], '/radio_rst': {'x': 1}, 'led': 5})
        self.assertIsNone(t.local_input)
        self.assertEqual(t.serial['serial_rx'][0], 3)
        self.assertEqual(t.indicator['kind'], 'gpio')
        self.assertEqual(t.quiesce, [])
        self.assertFalse([k for k in t.hw if k.startswith('/')])

    def test_keys_the_loader_does_not_know_are_absent(self):
        t = build({'power_high': 3, 'button': 4})
        self.assertNotIn('power_high', t.hw)
        self.assertEqual(t.local_input['pin'], 4)

    def test_overlay_is_applied_before_resolution(self):
        t = build({'button': 4}, overlay={'button': 5, 'radio_dcdc': True})
        self.assertEqual(t.local_input['pin'], 5)
        self.assertTrue(t.hw['radio_dcdc'])

    def test_an_overlay_null_takes_the_field_away(self):
        t = build({'power_values': [12, 16], 'button': 4},
                  overlay={'power_values': None})
        self.assertNotIn('power_values', t.hw)
        self.assertEqual(t.local_input['pin'], 4)

    def test_a_null_is_absence_not_a_wrong_type(self):
        self.assertNotIn('button', build({'button': 4}, overlay={'button': None}).hw)

    def test_a_value_of_the_wrong_type_is_refused(self):
        with self.assertRaises(tm.TargetError):
            build({'button': '0'})

    def test_serial_pins_come_from_the_layout_or_the_platform(self):
        self.assertEqual(build({'serial_rx': 16, 'serial_tx': 17}).serial['serial_rx'][0], 16)
        c3 = build({}, mcu='esp32c3')
        self.assertEqual((c3.serial['serial_rx'][0], c3.serial['serial_tx'][0]), (20, 21))
        self.assertEqual(tm.PLATFORMS['esp32']['uart'], (3, 1))
        self.assertEqual(tm.PLATFORMS['esp32s3']['uart'], (44, 43))

    def test_the_s3_takes_the_c3s_rows_and_is_unbuildable_while_unconfirmed(self):
        s3, c3 = build({}, mcu='esp32s3'), build({}, mcu='esp32c3')
        for field in ('ble_tx_power_level', 'ble_tx_power_setup_level', 'ble_sleep_at_init',
                      'uart_pulse_clock_hz', 'uart_rx_waddr_shift'):
            self.assertEqual(getattr(s3, field), getattr(c3, field), field)
        reason = 'the esp32s3 is not yet confirmed on a board'
        self.assertNotIn(reason, s3.ineligible)
        self.assertFalse(any('confirmed on a board' in r for r in c3.ineligible))
        self.assertFalse(any('confirmed on a board' in r for r in build({}, mcu='esp32').ineligible))
        with mock.patch.dict(tm.PROCESSOR_CONFIRMED, {'esp32s3': False}):
            self.assertIn(reason, build({}, mcu='esp32s3').ineligible)

    def test_one_part_however_upstream_spells_it(self):
        hyphen, plain = build({}, mcu='esp32-c3'), build({}, mcu='esp32c3')
        self.assertEqual(hyphen.mcu, 'esp32c3')
        self.assertEqual(hyphen.serial['serial_rx'], plain.serial['serial_rx'])

    def test_status_led_polarity_is_led_red_invert(self):
        self.assertFalse(build({'led': 5}).indicator['active_low'])
        self.assertTrue(build({'led': 5, 'led_red_invert': True}).indicator['active_low'])

    def test_addressable_led_needs_pixel_zero_and_a_level(self):
        with self.assertRaises(tm.TargetError):
            build({'led_rgb': 22})
        with self.assertRaises(tm.TargetError):
            build({'led_rgb': 22, 'ledidx_rgb_status': [1]}, extensions={'indicator_level': 9})
        t = build({'led_rgb': 22, 'led_rgb_isgrb': True}, extensions={'indicator_level': 9})
        self.assertEqual(t.indicator['kind'], 'ws2812_grb')

    def test_one_pin_serves_one_role(self):
        with self.assertRaises(tm.TargetError):
            build({'led': 3})


class Quiescence(unittest.TestCase):
    LAYOUT = {'radio_nss_2': 13, 'power_rxen': 10, 'radio_nss': 27, 'power_enable': 4,
              'radio_rst_2': 21, 'power_txen': 14, 'radio_rst': 26, 'radio_miso': 33,
              'radio_dio1': 37, 'power_lna_gain': 12}

    def test_order_is_the_rule_table_not_the_layout(self):
        self.assertEqual(steps(build(self.LAYOUT)),
                         [(26, 0), (21, 0), (14, 0), (10, 0), (4, 0), (27, 1), (13, 1)])

    def test_inputs_and_configuration_are_never_driven(self):
        pins = [q['pin'] for q in build(self.LAYOUT).quiesce]
        for pin in (33, 37, 12):
            self.assertNotIn(pin, pins)

    def test_an_output_with_no_action_makes_the_target_ineligible(self):
        for key in ('power_apc2', 'ant_ctrl', 'vtx_nss', 'backpack_en'):
            t = build({key: 25})
            self.assertEqual(t.quiesce, [])
            self.assertTrue(any(key in r and 'quiescence' in r for r in t.ineligible), key)

    @staticmethod
    def renamed(layout, to):
        vend = FakeUpstream(layout)
        for key, data in vend.files.items():
            if key.startswith('tag/') and key.endswith('.ini'):
                vend.files[key] = data.replace(b'radio_SX128X', to)
        return tm.compile_target('t', spec(), vend)

    def test_a_radio_family_outside_the_reviewed_set_makes_the_target_ineligible(self):
        reason = 'the RF2 radio family has no reviewed quiescence'
        self.assertNotIn(reason, build(self.LAYOUT).ineligible)
        self.assertIn(reason, self.renamed(self.LAYOUT, b'radio_RF2').ineligible)

    def test_a_radio_on_no_named_family_makes_the_target_ineligible(self):
        def unnamed(t):
            return any('names no radio family' in r for r in t.ineligible)
        self.assertFalse(unnamed(build(self.LAYOUT)))
        self.assertTrue(unnamed(self.renamed(self.LAYOUT, b'rf_SX128X')))
        self.assertFalse(unnamed(self.renamed({'button': 4}, b'rf_SX128X')))

    def test_every_shipped_target_is_on_a_reviewed_radio_family(self):
        for name, t in tm.compile_all().items():
            self.assertFalse([r for r in t.ineligible if 'radio family' in r], name)

    def test_an_override_needs_a_reason_and_is_ordered(self):
        with self.assertRaises(tm.TargetError):
            build({'ant_ctrl': 25}, extensions={'quiesce_overrides': {'ant_ctrl': {'action': 'low'}}})
        t = build({'ant_ctrl': 25, 'radio_nss': 27, 'radio_rst': 26}, extensions={
            'quiesce_overrides': {'ant_ctrl': {'action': 'low', 'reason': 'measured'}},
            'quiesce_extra': [{'pin': 5, 'level': 'high', 'reason': 'measured'}]})
        self.assertEqual(steps(t), [(26, 0), (25, 0), (27, 1), (5, 1)])
        self.assertFalse(t.ineligible[:-2])

    def test_an_override_names_an_output_the_layout_declares(self):
        with self.assertRaises(tm.TargetError):
            build({}, extensions={'quiesce_overrides': {'radio_rst': {'action': 'none', 'reason': 'x'}}})
        with self.assertRaises(tm.TargetError):
            build({'radio_miso': 33}, extensions={
                'quiesce_overrides': {'radio_miso': {'action': 'low', 'reason': 'x'}}})

    def test_a_new_upstream_field_must_be_classified(self):
        table = REAL.read('tag', 'src/lib/OPTIONS/hardware.cpp') + \
            b'\n    {HARDWARE_new, "brand_new_output", INT},\n'
        with self.assertRaises(tm.TargetError) as cm:
            tm.compile_target('t', spec(), FakeUpstream({}, field_table=table))
        self.assertIn('brand_new_output', str(cm.exception))

    def test_every_upstream_field_is_classified_once(self):
        tm.check_classification(tm.field_table(REAL))


class Extensions(unittest.TestCase):
    def test_the_set_is_bounded(self):
        with self.assertRaises(tm.TargetError):
            build({}, extensions={'button': 4})

    def test_a_reservation_constrains_additions_only(self):
        t = build({'button': 9}, extensions={'reserved_pins': {'pins': [9], 'reason': 'strap'}})
        self.assertEqual(t.local_input['pin'], 9)
        with self.assertRaises(tm.TargetError):
            build({}, extensions={'reserved_pins': {'pins': [9], 'reason': 'strap'},
                                  'local_input': {'pin': 9, 'reason': 'added'}})

    def test_a_local_input_can_be_added_replaced_or_removed(self):
        t = build({}, extensions={'local_input': {'pin': 5, 'active_low': False, 'reason': 'added'}})
        self.assertEqual((t.local_input['pin'], t.local_input['active_low']), (5, False))
        self.assertFalse(any('item 8' in r for r in t.ineligible))
        t = build({'button': 4}, extensions={'local_input': {'absent': True, 'reason': 'strap'}})
        self.assertIsNone(t.local_input)

    def test_the_ap_power_is_upstreams_unless_a_ceiling_lowers_it(self):
        t = build({})
        self.assertEqual((t.wifi_tx_power_qdbm, t.wifi_tx_power_note), (78, None))
        self.assertIn('#define CB_WIFI_TX_POWER_QDBM 78', tm.render_header(t))
        t = build({}, extensions={'wifi_tx_power_ceiling': {'dbm': 8.5, 'reason': 'measured'}})
        self.assertEqual(t.wifi_tx_power_qdbm, 34)
        self.assertIn('#define CB_WIFI_TX_POWER_QDBM 34', tm.render_header(t))
        for bad in ({'dbm': 8.5}, {'dbm': 19.5, 'reason': 'not below'}, {'dbm': 20, 'reason': 'raises'},
                    {'dbm': 9, 'reason': 'not a step'}, {'dbm': True, 'reason': 'x'},
                    {'dbm': '8.5', 'reason': 'x'}):
            with self.assertRaises(tm.TargetError):
                build({}, extensions={'wifi_tx_power_ceiling': bad})

    def test_the_ble_level_is_the_parts_own_ordinal_or_the_target_does_not_build(self):
        t = build({}, mcu='esp32')
        self.assertEqual((t.ble_tx_power_dbm, t.ble_tx_power_level), (9, 7))
        self.assertIn('#define CB_BLE_TX_POWER_LEVEL 7', tm.render_header(t))
        t = build({}, mcu='esp32c3')
        self.assertEqual(t.ble_tx_power_level, 11)
        self.assertIn('#define CB_BLE_TX_POWER_LEVEL 11', tm.render_header(t))
        self.assertEqual((t.ble_tx_power_setup_dbm, t.ble_tx_power_setup_level), (9, 11))
        self.assertIn('#define CB_BLE_TX_POWER_SETUP_LEVEL 11', tm.render_header(t))
        self.assertIn('#define CB_BLE_TX_POWER_SETUP_LEVEL 7', tm.render_header(build({}, mcu='esp32')))
        with mock.patch.dict(tm.BLE_TX_LEVELS, {'esp32s3': None}):
            with self.assertRaisesRegex(tm.TargetError, 'BLE transmit levels are not established'):
                build({}, mcu='esp32s3')
        t = build({}, mcu='esp32')
        t.ble_tx_power_dbm = t.ble_tx_power_level = None
        t.ble_sleep_at_init = False
        self.assertIn('#define CB_BLE_TX_POWER 0', tm.render_header(t))
        self.assertIn('#define CB_BLE_SLEEP_AT_INIT 0', tm.render_header(t))

    def test_divergence_is_bounded_and_reasoned(self):
        t = build({}, platform={'board': {'value': 'pico32', 'reason': 'names the part'}})
        self.assertEqual((t.board, t.build_def['board']), ('pico32', 'esp32dev'))
        with self.assertRaises(tm.TargetError):
            build({}, platform={'board': {'value': 'pico32'}})
        with self.assertRaises(tm.TargetError):
            build({}, platform={'radio': {'value': 'x', 'reason': 'x'}})


class IdentityAndGeometry(unittest.TestCase):
    def test_marker_is_the_magic_and_the_identity(self):
        t = build({})
        self.assertEqual(t.marker, tm.MARKER_MAGIC + b't')
        self.assertIn('#define CB_TARGET_MARKER_MAGIC "\\xCB\\xB1\\xD6\\xE5"', tm.render_header(t))

    def test_the_nul_separates_an_identity_from_its_extensions(self):
        superd, bringup = real('superd').marker, real('superd_bringup').marker
        self.assertTrue(bringup.startswith(superd))
        self.assertNotIn(superd + b'\0', bringup + b'\0')

    def test_identity_is_the_file_name_and_a_c_identifier(self):
        with self.assertRaises(tm.TargetError):
            tm.compile_target('t', spec(identity='u'), FakeUpstream({}))
        with self.assertRaises(tm.TargetError):
            tm.compile_target('Super-D', spec(identity='Super-D'), FakeUpstream({}))

    def test_display_name_falls_back_to_the_product_name(self):
        self.assertEqual(build({}).display_name, 'ACME Test 2.4GHz RX')
        self.assertEqual(build({}, display_name='ACME').display_name, 'ACME')
        with self.assertRaises(tm.TargetError):
            tm.compile_target('t', spec(upstream={
                'release': tm.RELEASE, 'layout': 'RX/Test.json', 'platform': 'esp32',
                'build': 'Unified_ESP32_2400_RX'}), FakeUpstream({}))

    def layout_named(self, layout, overlay):
        up = {'release': tm.RELEASE, 'layout': 'RX/Test.json', 'platform': 'esp32',
              'build': 'Unified_ESP32_2400_RX', 'overlay': overlay}
        return tm.compile_target('t', spec(upstream=up, display_name='T'), FakeUpstream(layout))

    def test_a_target_with_no_product_states_its_own_overlay(self):
        t = self.layout_named({'radio_rst': 2, 'radio_nss': 7, 'button': 4},
                              {'radio_rst': None, 'radio_nss': None, 'button': 5})
        self.assertEqual(steps(t), [])
        self.assertEqual(t.local_input['pin'], 5)
        self.assertEqual(steps(self.layout_named({'radio_rst': 2}, {})), [(2, 0)])

    def test_a_target_overlay_names_only_loader_fields(self):
        with self.assertRaises(tm.TargetError):
            self.layout_named({'radio_rst': 2}, {'radio_reset': None})
        with self.assertRaises(tm.TargetError):
            self.layout_named({}, [])

    def test_a_product_target_takes_its_overlay_from_the_mapping_only(self):
        with self.assertRaises(tm.TargetError):
            build({}, upstream={'release': tm.RELEASE, 'product': 'acme.rx_2400.test',
                                'overlay': {'button': 5}})

    def test_the_upstream_hardware_target_name_is_derived_not_written_down(self):
        self.assertEqual(tm.elrs_target_name('env:Unified_ESP32_2400_RX_via_UART'),
                         'UNIFIED_ESP32_2400_RX')
        self.assertEqual(tm.elrs_target_name('env:Unified_ESP32C3_2400_RX_via_UART'),
                         'UNIFIED_ESP32C3_2400_RX')
        self.assertEqual(real('superd').elrs_name, 'UNIFIED_ESP32_2400_RX')
        self.assertIn('#define CB_ELRS_TARGET_NAME "UNIFIED_ESP32_2400_RX"',
                      tm.render_header(real('superd')))
        self.assertIn('#define CB_ELRS_RESTORE 1', tm.render_header(real('superd')))

    def test_a_dedicated_target_announces_no_upstream_name(self):
        c3 = real('c3_supermini')
        self.assertEqual(c3.cls, 'dedicated')
        self.assertTrue(c3.build_def['env'].startswith('env:Unified_ESP32C3'))
        self.assertIsNone(c3.elrs_name)
        header = tm.render_header(c3)
        self.assertIn('#define CB_ELRS_RESTORE 0', header)
        self.assertNotIn('CB_ELRS_TARGET_NAME', header)
        self.assertIsNone(json.loads(tm.render_provenance(c3, header))
                          ['upstream']['build_definition']['hardware_target_name'])

    def test_the_slaves_mcu_facts_are_emitted_rather_than_branched_on(self):
        header = tm.render_header(real('superd'))
        self.assertIn('#define CB_ELRS_FLASH_MAX_SIZE 16777216', header)
        self.assertIn('#define CB_ELRS_SECURITY_INFO_BYTES 0', header)
        self.assertIn('#define CB_ELRS_SECURITY_INFO_ROM 0x00000000', header)
        self.assertIsNone(json.loads(tm.render_provenance(real('superd'), header))
                          ['platform']['serial_update_slave']['security_info'])
        self.assertEqual(tm.SLAVE_CHIP['esp32c3']['security_info'],
                         (20, 0x4004b9da, 0x4004d51e))
        self.assertNotIn('esp8285', tm.SLAVE_CHIP)
        self.assertIn('esp8285', tm.PLATFORMS)
        self.assertLessEqual(set(tm.SLAVE_CHIP), set(tm.PLATFORMS))

    def test_a_dedicated_target_carries_none_of_the_slaves_facts(self):
        c3 = real('c3_supermini')
        header = tm.render_header(c3)
        self.assertNotIn('CB_ELRS_SECURITY_INFO', header)
        self.assertNotIn('CB_ELRS_FLASH_MAX_SIZE', header)
        self.assertIsNone(json.loads(tm.render_provenance(c3, header))
                          ['platform']['serial_update_slave'])

    def test_elrs_derived_keeps_expresslrs_geometry(self):
        with self.assertRaises(tm.TargetError):
            build({}, **{'class': 'elrs-derived', 'geometry': {'table': 'superd_partitions.csv'}})
        t = build({}, **{'class': 'elrs-derived',
                         'geometry': {'table': 'superd_partitions.csv', 'elrs_compatible': True}})
        self.assertEqual(t.geometry['app_slot'], 0x1E0000)

    def test_a_table_that_is_not_expresslrs_geometry_is_refused(self):
        d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, d)
        with open(os.path.join(tm.TARGETS, 'superd_partitions.csv'), encoding='utf-8') as fh:
            text = fh.read().replace('0x3D0000,0x20000', '0x3D0000,0x10000')
        with open(os.path.join(d, 'moved.csv'), 'w', encoding='utf-8') as fh:
            fh.write(text)
        saved, tm.TARGETS = tm.TARGETS, d
        self.addCleanup(setattr, tm, 'TARGETS', saved)
        with self.assertRaises(tm.TargetError):
            build({}, geometry={'table': 'moved.csv', 'elrs_compatible': True})


class Pinning(unittest.TestCase):
    def tree(self, cached=True):
        d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, d)
        pin = os.path.join(d, tm.UPSTREAM_DIR % tm.RELEASE)
        os.makedirs(pin)
        with open(os.path.join(pin, 'MANIFEST.json'), 'w', encoding='utf-8') as fh:
            json.dump(REAL.manifest, fh)
        cache = os.path.join(d, tm.CACHE_DIR % tm.RELEASE)
        if cached:
            shutil.copytree(REAL.dir, cache)
        return d, cache

    def fetcher(self, change=None):
        asked = []

        def fetch(manifest, files):
            out = {}
            for f in files:
                asked.append(f['path'])
                data = REAL.files[f['path']] + (b'\n' if f['path'] == change else b'')
                if tm.sha256(data) != f['sha256']:
                    authority, where = tm.origin_of(manifest, f)
                    raise tm.TargetError('%s mismatch: fetched %s is not byte-identical to %s'
                                         % (authority, f['path'], where))
                out[f['path']] = data
            return out
        return fetch, asked

    def test_the_pinned_release_verifies(self):
        self.assertEqual(REAL.manifest['commit'][:8], 'a9d4a9cb')

    def test_no_upstream_file_is_committed(self):
        pin = os.path.join(tm.ROOT, tm.UPSTREAM_DIR % tm.RELEASE)
        self.assertEqual(os.listdir(pin), ['MANIFEST.json'])

    def test_a_full_cache_fetches_nothing(self):
        root, _ = self.tree()
        fetch, asked = self.fetcher()
        self.assertEqual(tm.Upstream(tm.RELEASE, root=root, fetch=fetch).fetched, 0)
        self.assertEqual(asked, [])

    def test_an_empty_cache_is_fetched_and_written(self):
        root, cache = self.tree(cached=False)
        fetch, asked = self.fetcher()
        up = tm.Upstream(tm.RELEASE, root=root, fetch=fetch)
        self.assertEqual(sorted(asked), sorted(REAL.files))
        self.assertEqual(up.files, REAL.files)
        fetch, asked = self.fetcher()
        tm.Upstream(tm.RELEASE, root=root, fetch=fetch)
        self.assertEqual(asked, [])

    def test_a_changed_cached_byte_is_fetched_again(self):
        root, cache = self.tree()
        rel = 'artifact/firmware/hardware/targets.json'
        with open(os.path.join(cache, *rel.split('/')), 'ab') as fh:
            fh.write(b'\n')
        fetch, asked = self.fetcher()
        up = tm.Upstream(tm.RELEASE, root=root, fetch=fetch)
        self.assertEqual(asked, [rel])
        self.assertEqual(up.files[rel], REAL.files[rel])

    def test_a_changed_fetched_byte_names_the_authority_and_writes_nothing(self):
        for rel, authority in (('tag/src/targets/common.ini', 'source-tag'),
                               ('artifact/firmware/hardware/targets.json', 'release-artifact')):
            root, cache = self.tree(cached=False)
            fetch, _ = self.fetcher(change=rel)
            with self.assertRaisesRegex(tm.TargetError, '^%s mismatch: fetched %s ' % (authority, rel)):
                tm.Upstream(tm.RELEASE, root=root, fetch=fetch)
            self.assertFalse(os.path.exists(cache))

    def test_the_real_fetch_refuses_an_artifact_with_another_digest(self):
        manifest = dict(REAL.manifest, artifact=dict(REAL.manifest['artifact'], url='x'))
        files = [f for f in manifest['files'] if f['source'] == 'artifact'][:1]
        saved, tm.download = tm.download, lambda url: b'not the release'
        self.addCleanup(setattr, tm, 'download', saved)
        with self.assertRaisesRegex(tm.TargetError, '^release-artifact mismatch: x is not '):
            tm.fetch(manifest, files)

    def test_an_unpinned_read_is_refused(self):
        with self.assertRaises(tm.TargetError):
            REAL.read('artifact', 'firmware/hardware/RX/Not Pinned.json')


class BuildOutput(unittest.TestCase):
    @unittest.skipUnless(os.path.exists(os.path.join(tm.ROOT, '.git')), 'not a git checkout')
    def test_no_target_header_is_committed(self):
        tracked = subprocess.run(['git', '-C', tm.ROOT, 'ls-files', 'include/generated'],
                                 check=True, capture_output=True, text=True).stdout.split()
        self.assertEqual([p for p in tracked if os.path.basename(p).startswith('target_')], [])

    def test_each_header_is_the_digest_its_committed_provenance_records(self):
        committed, built = gen_target.artifacts()
        self.assertTrue(built)
        for path, header in built.items():
            name = os.path.basename(path)[len('target_'):-len('.h')]
            record = json.loads(committed[os.path.join(gen_target.PROVENANCE, name + '.json')])
            self.assertEqual(record['output']['sha256'], tm.sha256(header.encode()), name)


if __name__ == '__main__':
    unittest.main()
