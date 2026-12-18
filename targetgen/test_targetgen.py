import argparse
import configparser
import contextlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
PROJECT = os.environ.get('TARGETGEN_PROJECT') or os.path.dirname(HERE)
sys.path.insert(0, HERE)
import targetgen as tg  # noqa: E402

tm = tg.load_compiler(PROJECT)
PROJECT_UPSTREAM = tm.Upstream(tm.RELEASE, root=PROJECT)

C3 = {'serial_rx': 20, 'serial_tx': 21, 'radio_nss': 7, 'radio_rst': 2, 'button': 9, 'led_rgb': 8,
      'led_rgb_isgrb': True, 'power_values': [1, 2]}


def product(layout, name, platform='esp32-c3', firmware='Unified_ESP32C3_2400_RX', **overlay):
    e = {'product_name': name, 'layout_file': layout, 'platform': platform, 'firmware': firmware}
    if overlay:
        e['overlay'] = overlay
    return e


class Workspace:
    def __init__(self, layouts, makers, own=(), variants=None):
        self.dir = tempfile.mkdtemp(prefix='targetgen-')
        self.project = os.path.join(self.dir, 'project')
        os.makedirs(os.path.join(self.project, 'targets'))
        own_layouts = []
        for name in own:
            src = os.path.join(PROJECT, 'targets', name + '.json')
            spec = tg.read_json(src)
            shutil.copy2(src, os.path.join(self.project, 'targets'))
            table = spec['geometry'].get('table')
            if table:
                shutil.copy2(os.path.join(PROJECT, 'targets', table), os.path.join(self.project, 'targets'))
            if spec['upstream'].get('layout'):
                own_layouts.append(spec['upstream']['layout'])
        entries = [(f['path'], PROJECT_UPSTREAM.files[f['path']], dict(source='tag', origin=f['origin']))
                   for f in PROJECT_UPSTREAM.manifest['files'] if f['source'] == 'tag']

        def artifact(origin, data):
            entries.append(('artifact/' + origin, data, dict(source='artifact', origin=origin)))

        partitions = PROJECT_UPSTREAM.read('artifact', tm.ARTIFACT_PARTITIONS % 'Unified_ESP32C3_2400_RX')
        variants = variants or {fw: ('FCC',) for fw in ('Unified_ESP32C3_2400_RX', 'Unified_ESP32C3_LR1121_RX',
                                                       'Unified_ESP32_2400_RX', 'Unified_ESP32S3_2400_RX')}
        for fw, shipped in variants.items():
            for v in shipped:
                artifact(tg.ARTIFACT_VARIANT_PARTITIONS % (v, fw), partitions)
        self.partitions = partitions
        entries.append(('tag/' + tg.S3_BUILD_DEFINITION,
                        b'[env_common_esp32s3rx]\nextends = env_common_esp32rx\nboard = esp32-s3-devkitc-1\n'
                        b'[env:Unified_ESP32S3_2400_RX_via_UART]\nextends = env_common_esp32s3rx, radio_SX128X\n',
                        dict(source='tag', origin=tg.S3_BUILD_DEFINITION)))
        for name, layout in layouts.items():
            artifact(tm.ARTIFACT_HARDWARE + 'RX/' + name, json.dumps(layout).encode())
        for origin in sorted(set(own_layouts)):
            artifact(tm.ARTIFACT_HARDWARE + origin, PROJECT_UPSTREAM.read('artifact', tm.ARTIFACT_HARDWARE + origin))
        artifact(tm.ARTIFACT_HARDWARE + 'targets.json', json.dumps(makers).encode())
        tg.write_upstream(tm, self.dir, PROJECT_UPSTREAM.manifest, entries)

    def generate(self, **kw):
        a = argparse.Namespace(workspace=self.dir, project=self.project, release=tm.RELEASE,
                               proposed=False, identity='image')
        a.__dict__.update(kw)
        with open(os.devnull, 'w') as null, contextlib.redirect_stdout(null):
            assert tg.cmd_generate(tm, a) == 0
        return tg.read_json(os.path.join(self.dir, 'catalogue.json'))

    def header(self, identity):
        with open(os.path.join(self.dir, 'include', 'generated', 'target_%s.h' % identity),
                  encoding='utf-8') as fh:
            return fh.read()

    def close(self):
        shutil.rmtree(self.dir, ignore_errors=True)


def rows(catalogue):
    return {p: r for v in catalogue['vendors'].values() for p, r in v['products'].items()}


class Generate(unittest.TestCase):
    def workspace(self, layouts, makers, own=()):
        ws = Workspace(layouts, makers, own)
        self.addCleanup(ws.close)
        return ws

    def test_an_s3_receiver_is_refused_only_while_its_processor_is_unconfirmed(self):
        s3 = dict(C3, serial_rx=44, serial_tx=43, button=0, led_rgb=48)
        makers = {'acme': {'name': 'ACME', 'rx_2400': {
            's3': product('Generic S3.json', 'ACME S3', platform='esp32-s3',
                          firmware='Unified_ESP32S3_2400_RX')}}}
        self.assertEqual(len(self.workspace({'Generic S3.json': s3}, makers).generate()['images']), 1)
        with mock.patch.dict(tm.PROCESSOR_CONFIRMED, {'esp32s3': False}):
            c = self.workspace({'Generic S3.json': s3}, makers).generate()
            self.assertEqual(c['images'], {})
            self.assertEqual(rows(c)['acme.rx_2400.s3']['not_buildable'],
                             ['the esp32s3 is not yet confirmed on a board'])

    def test_an_overlay_the_bridge_does_not_read_shares_the_image(self):
        ws = self.workspace({'Generic C3.json': C3}, {
            'acme': {'name': 'ACME', 'rx_2400': {
                'a': product('Generic C3.json', 'ACME A'),
                'b': product('Generic C3.json', 'ACME B', power_values=[3], radio_dcdc=True,
                             serial1_rx=18, serial1_tx=19)}}})
        c = ws.generate()
        self.assertEqual(list(c['images']), ['generic_c3'])
        self.assertEqual(c['images']['generic_c3']['products'], ['acme.rx_2400.a', 'acme.rx_2400.b'])
        self.assertEqual({r['image'] for r in rows(c).values()}, {'generic_c3'})

    def test_an_overlay_that_moves_a_pin_the_bridge_reads_is_another_image(self):
        ws = self.workspace({'Generic C3.json': C3}, {
            'acme': {'name': 'ACME', 'rx_2400': {
                'a': product('Generic C3.json', 'ACME A'),
                'b': product('Generic C3.json', 'ACME B'),
                'c': product('Generic C3.json', 'ACME C', radio_nss=0),
                'd': product('Generic C3.json', 'ACME D', radio_nss=0)}}})
        c = ws.generate()
        self.assertEqual(len(c['images']), 2)
        r = rows(c)
        self.assertEqual(r['acme.rx_2400.a']['image'], r['acme.rx_2400.b']['image'])
        self.assertEqual(r['acme.rx_2400.c']['image'], r['acme.rx_2400.d']['image'])
        self.assertNotEqual(r['acme.rx_2400.a']['image'], r['acme.rx_2400.c']['image'])
        for identity, image in c['images'].items():
            self.assertRegex(identity, r'^generic_c3_[0-9a-f]{4}$')
            self.assertTrue(identity.endswith(image['name_digest'][:4]))
            self.assertTrue(tm.IDENTITY.match(identity))
        moved = c['images'][r['acme.rx_2400.c']['image']]
        self.assertEqual(moved['quiesce'], '2L 0H')
        self.assertIn('#define CB_QUIESCE_STEPS { 2, 0 }, { 0, 1 }', ws.header(r['acme.rx_2400.c']['image']))

    def test_a_value_the_compiler_adds_to_the_header_moves_no_name(self):
        layouts = {'Generic C3.json': C3}
        makers = {'acme': {'name': 'ACME', 'rx_2400': {
            'a': product('Generic C3.json', 'ACME A'),
            'c': product('Generic C3.json', 'ACME C', radio_nss=0)}}}
        before = self.workspace(layouts, makers).generate()['images']
        render = tm.render_header
        tm.render_header = lambda t: render(t) + '#define CB_DERIVED_LATER 1\n'
        self.addCleanup(setattr, tm, 'render_header', render)
        after = self.workspace(layouts, makers).generate()['images']
        self.assertEqual(sorted(after), sorted(before))
        for identity in before:
            self.assertNotEqual(after[identity]['digest'], before[identity]['digest'])
            self.assertEqual(after[identity]['name_digest'], before[identity]['name_digest'])

    def test_a_field_the_compiler_does_not_read_moves_no_name(self):
        makers = {'acme': {'name': 'ACME', 'rx_2400': {
            'a': product('Generic C3.json', 'ACME A'),
            'b': product('Generic C3.json', 'ACME B', led=5),
            'c': product('Generic C3.json', 'ACME C', radio_nss=0)}}}
        c = self.workspace({'Generic C3.json': C3}, makers).generate()
        r = rows(c)
        self.assertEqual(r['acme.rx_2400.a']['image'], r['acme.rx_2400.b']['image'])
        makers['acme']['rx_2400']['b'] = product('Generic C3.json', 'ACME B')
        self.assertEqual(sorted(self.workspace({'Generic C3.json': C3}, makers).generate()['images']),
                         sorted(c['images']))

    def test_the_firmware_family_keeps_equal_pins_apart(self):
        ws = self.workspace({'A.json': C3, 'B.json': C3}, {
            'acme': {'name': 'ACME', 'rx_2400': {'a': product('A.json', 'ACME A')},
                     'rx_dual': {'b': product('B.json', 'ACME B', firmware='Unified_ESP32C3_LR1121_RX')}}})
        self.assertEqual(len(ws.generate()['images']), 2)

    def test_a_single_product_image_is_named_for_the_product(self):
        ws = self.workspace({'Generic C3.json': C3}, {
            'acme': {'name': 'ACME', 'rx_2400': {'nano': product('Generic C3.json', 'ACME "Nano" RX')}}})
        c = ws.generate()
        self.assertEqual(list(c['images']), ['acme_nano'])
        self.assertEqual(c['images']['acme_nano']['display_name'], 'ACME Nano RX')

    def test_identity_per_product_builds_every_product_apart(self):
        ws = self.workspace({'Generic C3.json': C3}, {
            'acme': {'name': 'ACME', 'rx_2400': {'a': product('Generic C3.json', 'ACME A'),
                                                 'b': product('Generic C3.json', 'ACME B')}}})
        self.assertEqual(sorted(ws.generate(identity='product')['images']), ['acme_a', 'acme_b'])

    def test_every_refusal_carries_its_reason(self):
        no_button = {k: v for k, v in C3.items() if k != 'button'}
        ws = self.workspace({'Generic C3.json': C3, 'PWM.json': no_button,
                             'Div.json': dict(C3, ant_ctrl=10)}, {
            'acme': {'name': 'ACME', 'rx_2400': {
                'ok': product('Generic C3.json', 'ACME OK'),
                'pwm': product('PWM.json', 'ACME PWM'),
                'div': product('Div.json', 'ACME Diversity'),
                'noled': product('Generic C3.json', 'ACME No LED', led_rgb=-1),
                'old': product('Generic C3.json', 'ACME 8285', platform='esp8285',
                               firmware='Unified_ESP8285_2400_RX'),
                'stm': {'product_name': 'ACME STM', 'platform': 'stm32', 'firmware': 'X'}}}})
        c = ws.generate()
        r = rows(c)
        self.assertEqual(r['acme.rx_2400.ok']['image'], 'acme_ok')
        why = {p.rsplit('.', 1)[1]: ' '.join(row.get('not_buildable', [])) for p, row in r.items()}
        self.assertEqual(why['ok'], '')
        self.assertIn('no local physical-presence Setup input', why['pwm'])
        self.assertIn('no quiescence action is specified for ant_ctrl 10', why['div'])
        self.assertIn('sets led_rgb to -1', why['noled'])
        self.assertIn('carries no BLE', why['old'])
        self.assertIn('no triklet platform semantics', why['stm'])
        self.assertTrue(all(r[p]['image'] is None for p in r if not p.endswith('.ok')))
        with open(os.path.join(ws.dir, 'report.md'), encoding='utf-8') as fh:
            report = fh.read()
        self.assertIn('| Buildable products | 1 |', report)
        self.assertIn('| Products not buildable | 5 |', report)

    def test_the_draft_rules_admit_antenna_control_and_leave_the_compiler_as_it_was(self):
        ws = self.workspace({'Div.json': dict(C3, ant_ctrl=10)}, {
            'acme': {'name': 'ACME', 'rx_2400': {'div': product('Div.json', 'ACME Diversity')}}})
        self.assertEqual(ws.generate()['images'], {})
        c = ws.generate(proposed=True)
        self.assertEqual(c['images']['acme_div']['quiesce'], '2L 10L 7H')
        self.assertIn('proposed rules', c['rules'])
        spec = tg.read_json(os.path.join(ws.dir, 'targets', 'acme_div.json'))
        self.assertEqual(spec['extensions']['quiesce_overrides'], {'ant_ctrl': tg.PROPOSED_ANT_CTRL})
        self.assertEqual(os.path.normpath(tm.ROOT), os.path.normpath(PROJECT))

    def test_an_overlay_that_swaps_the_addressable_led_for_a_plain_one_builds_a_gpio_indicator(self):
        ws = self.workspace({'Generic C3.json': C3}, {
            'acme': {'name': 'ACME', 'rx_2400': {
                'plain': product('Generic C3.json', 'ACME Plain', led_rgb=-1, led=19),
                'noled': product('Generic C3.json', 'ACME No LED', led_rgb=-1),
                'rxen': product('Generic C3.json', 'ACME RXEN', power_rxen=-1)}}})
        c = ws.generate()
        r = rows(c)
        image = r['acme.rx_2400.plain']['image']
        self.assertEqual(image, 'acme_plain')
        header = ws.header(image)
        self.assertIn('#define CB_INDICATOR_KIND_GPIO 1', header)
        self.assertIn('#define CB_INDICATOR_PIN 19', header)
        self.assertNotIn('WS2812', header)
        spec = tg.read_json(os.path.join(ws.dir, 'targets', image + '.json'))
        self.assertEqual(spec['extensions'], {})
        self.assertIn('sets led_rgb to -1', ' '.join(r['acme.rx_2400.noled']['not_buildable']))
        self.assertIn('sets power_rxen to -1', ' '.join(r['acme.rx_2400.rxen']['not_buildable']))
        self.assertEqual(tm.resolve_upstream.__module__, 'target_model')
        with open(os.path.join(ws.dir, 'report.md'), encoding='utf-8') as fh:
            self.assertIn('Reading: ' + tg.reading.NOTE, fh.read())

    def test_the_staged_compiler_reads_the_overlay_as_generate_did(self):
        ws = self.workspace({'Generic C3.json': C3}, {
            'acme': {'name': 'ACME', 'rx_2400': {
                'plain': product('Generic C3.json', 'ACME Plain', led_rgb=-1, led=19)}}})
        ws.generate()
        stage = tempfile.mkdtemp(prefix='targetgen-stage-')
        self.addCleanup(shutil.rmtree, stage, True)
        os.makedirs(os.path.join(stage, 'scripts'))
        shutil.copytree(os.path.join(ws.dir, 'targets'), os.path.join(stage, 'targets'))
        shutil.copytree(os.path.join(ws.dir, '.cache'), os.path.join(stage, '.cache'))
        shutil.copy2(os.path.join(PROJECT, 'scripts', 'target_model.py'), os.path.join(stage, 'scripts'))
        tg.stage_reading(stage)
        import importlib.util
        sys.path.insert(0, os.path.join(stage, 'scripts'))
        self.addCleanup(sys.path.remove, os.path.join(stage, 'scripts'))
        self.addCleanup(sys.modules.pop, 'targetgen_reading', None)
        spec = importlib.util.spec_from_file_location('staged_target_model',
                                                      os.path.join(stage, 'scripts', 'target_model.py'))
        staged = importlib.util.module_from_spec(spec)
        sys.modules['staged_target_model'] = staged
        self.addCleanup(sys.modules.pop, 'staged_target_model', None)
        spec.loader.exec_module(staged)
        t = staged.compile_named('acme_plain')
        self.assertEqual(t.indicator, {'kind': 'gpio', 'pin': 19, 'active_low': False})
        self.assertEqual(staged.render_header(t), ws.header('acme_plain'))
        with open(os.path.join(stage, 'scripts', 'target_model.py'), encoding='utf-8') as fh:
            self.assertEqual(fh.read().count('targetgen_reading.install'), 1)

    def test_a_generated_target_file_is_one_the_project_compiler_accepts(self):
        ws = self.workspace({'Generic C3.json': C3}, {
            'acme': {'name': 'ACME', 'rx_2400': {'a': product('Generic C3.json', 'ACME A')}}})
        ws.generate()
        spec = tg.read_json(os.path.join(ws.dir, 'targets', 'acme_a.json'))
        self.assertEqual(spec['upstream'], {'release': tm.RELEASE, 'product': 'acme.rx_2400.a'})
        self.assertEqual(spec['extensions'], {'indicator_level': tg.INDICATOR_LEVEL})
        self.assertTrue(spec['geometry']['elrs_compatible'])
        prov = tg.read_json(os.path.join(ws.dir, 'targets', 'provenance', 'acme_a.json'))
        self.assertEqual(prov['build_time_eligibility'], 'the eligibility items a build can check are met')
        self.assertEqual(prov['output']['sha256'], tm.sha256(ws.header('acme_a').encode()))

    def test_a_rerun_removes_what_the_catalogue_no_longer_yields(self):
        ws = self.workspace({'Generic C3.json': C3}, {
            'acme': {'name': 'ACME', 'rx_2400': {'a': product('Generic C3.json', 'ACME A')}}})
        ws.generate()
        stale = os.path.join(ws.dir, 'targets', 'gone.json')
        with open(stale, 'w') as fh:
            fh.write('{}')
        ws.generate()
        self.assertFalse(os.path.exists(stale))


class ProjectBoards(unittest.TestCase):
    def workspace(self, own):
        ws = Workspace({'Generic C3.json': C3}, {'acme': {'name': 'ACME', 'rx_2400': {
            'a': product('Generic C3.json', 'ACME A')}}}, own)
        self.addCleanup(ws.close)
        return ws

    def test_an_eligible_board_is_an_image_of_its_own_under_generic(self):
        ws = self.workspace(('c3_supermini', 'c3_supermini_boot'))
        c = ws.generate()
        self.assertEqual(c['vendors']['generic']['name'], 'Generic')
        r = rows(c)
        self.assertEqual(r['generic.dedicated.c3_supermini_boot']['image'], 'c3_supermini_boot')
        self.assertEqual(c['images']['c3_supermini_boot']['products'], ['generic.dedicated.c3_supermini_boot'])
        self.assertEqual(r['acme.rx_2400.a']['image'], 'acme_a', 'the release is read as before')
        with open(os.path.join(PROJECT, 'targets', 'c3_supermini_boot.json'), 'rb') as a, \
                open(os.path.join(ws.dir, 'targets', 'c3_supermini_boot.json'), 'rb') as b:
            self.assertEqual(a.read(), b.read())
        self.assertEqual(ws.header('c3_supermini_boot'), tm.render_header(tm.compile_named('c3_supermini_boot')))
        self.assertIn('#define CB_QUIESCE_COUNT 0', ws.header('c3_supermini_boot'))
        self.assertTrue(os.path.exists(os.path.join(ws.dir, 'targets', 'c3_supermini_partitions.csv')))

    def test_an_authored_board_is_listed_and_held_while_its_processor_is_unconfirmed(self):
        ws = self.workspace(('s3_zero',))
        c = ws.generate()
        self.assertEqual(c['images']['s3_zero']['products'], ['generic.dedicated.s3_zero'])
        self.assertEqual(ws.header('s3_zero'), tm.render_header(tm.compile_named('s3_zero')))
        with mock.patch.dict(tm.PROCESSOR_CONFIRMED, {'esp32s3': False}):
            r = rows(self.workspace(('s3_zero',)).generate())
            self.assertEqual(r['generic.dedicated.s3_zero']['not_buildable'],
                             ['the esp32s3 is not yet confirmed on a board'])

    def test_an_ineligible_board_is_listed_with_its_reason_and_leaves_nothing(self):
        c = self.workspace(('c3_supermini',)).generate()
        row = rows(c)['generic.dedicated.c3_supermini']
        self.assertIsNone(row['image'])
        self.assertTrue(any('Setup input' in reason for reason in row['not_buildable']))
        self.assertNotIn('c3_supermini', c['images'])

    def test_nothing_of_an_ineligible_board_is_left_for_a_build(self):
        ws = self.workspace(('c3_supermini',))
        ws.generate()
        self.assertFalse(os.path.exists(os.path.join(ws.dir, 'targets', 'c3_supermini.json')))

    def test_a_board_described_against_another_release_is_refused(self):
        ws = self.workspace(('c3_supermini_boot',))
        path = os.path.join(ws.project, 'targets', 'c3_supermini_boot.json')
        spec = tg.read_json(path)
        spec['upstream']['release'] = '3.5.3'
        tg.write(path, json.dumps(spec))
        row = rows(ws.generate())['generic.dedicated.c3_supermini_boot']
        self.assertIsNone(row['image'])
        self.assertEqual(row['not_buildable'], ['described against ExpressLRS 3.5.3, not %s' % tm.RELEASE])

    def test_an_elrs_derived_project_target_is_the_releases_to_yield(self):
        c = self.workspace(('superd',)).generate()
        self.assertNotIn('generic', c['vendors'])


class Manifest(unittest.TestCase):
    def test_it_lists_built_images_with_their_hash_makers_and_device_names(self):
        a = product('Generic C3.json', 'ACME A')
        a['lua_name'] = 'ACME A RX'
        ws = Workspace({'Generic C3.json': C3}, {'acme': {'name': 'ACME', 'rx_2400': {'a': a}}})
        self.addCleanup(ws.close)
        c = ws.generate()
        (identity,) = c['images']
        out = os.path.join(ws.dir, 'images', identity)
        os.makedirs(out)
        for name, data in (('firmware.bin', b'image bytes'), ('bootloader.bin', b'boot'),
                           ('firmware.full.bin', b'whole flash')):
            with open(os.path.join(out, name), 'wb') as fh:
                fh.write(data)
        tg.write(os.path.join(out, 'parts.json'), json.dumps(
            [{'file': 'bootloader.bin', 'offset': '0x0'}, {'file': 'firmware.bin', 'offset': '0x10000'}]))
        with open(os.devnull, 'w') as null, contextlib.redirect_stdout(null):
            self.assertEqual(tg.cmd_manifest(tm, argparse.Namespace(workspace=ws.dir)), 0)
        m = tg.read_json(os.path.join(ws.dir, 'manifest.json'))
        (image,) = m['images']
        self.assertEqual(image['name'], identity)
        self.assertEqual(image['file'], 'images/%s/firmware.bin' % identity, 'an update takes the app alone')
        self.assertEqual(image['sha256'], tm.sha256(b'image bytes'))
        self.assertEqual(image['products'],
                         [{'id': 'acme.rx_2400.a', 'manufacturer': 'ACME', 'product_name': 'ACME A',
                           'device_name': 'ACME A RX'}])
        self.assertEqual([(p['file'], p['offset'], p['size']) for p in image['parts']],
                         [('images/%s/bootloader.bin' % identity, '0x0', 4),
                          ('images/%s/firmware.bin' % identity, '0x10000', 11)])
        self.assertEqual(image['full'], {'file': 'images/%s/firmware.full.bin' % identity, 'size': 11,
                                         'sha256': tm.sha256(b'whole flash')})
        self.assertEqual(image['first_install'], 'passthrough', 'ExpressLRS hardware has its stub')

    def test_the_projects_own_board_is_first_installed_by_usb(self):
        ws = Workspace({}, {}, own=('c3_supermini_boot',))
        self.addCleanup(ws.close)
        ws.generate()
        out = os.path.join(ws.dir, 'images', 'c3_supermini_boot')
        os.makedirs(out)
        for name in ('firmware.bin', 'firmware.full.bin'):
            with open(os.path.join(out, name), 'wb') as fh:
                fh.write(b'x')
        tg.write(os.path.join(out, 'parts.json'), json.dumps([{'file': 'firmware.bin', 'offset': '0x10000'}]))
        (image,) = tg.manifest(tm, ws.dir)['images']
        self.assertEqual(image['first_install'], 'usb')
        self.assertEqual(image['products'],
                         [{'id': 'generic.dedicated.c3_supermini_boot', 'manufacturer': 'Generic',
                           'product_name': 'ESP32-C3 Super Mini', 'device_name': None}])

    def test_an_image_not_built_is_not_listed(self):
        ws = Workspace({'Generic C3.json': C3}, {'acme': {'name': 'ACME', 'rx_2400': {
            'a': product('Generic C3.json', 'ACME A')}}})
        self.addCleanup(ws.close)
        ws.generate()
        self.assertEqual(tg.manifest(tm, ws.dir)['images'], [])


class Geometry(unittest.TestCase):
    def test_the_csv_is_the_release_table(self):
        blob = PROJECT_UPSTREAM.read('artifact', tm.ARTIFACT_PARTITIONS % 'Unified_ESP32C3_2400_RX')
        d = tempfile.mkdtemp(prefix='targetgen-')
        self.addCleanup(shutil.rmtree, d, True)
        path = os.path.join(d, 't.csv')
        with open(path, 'w', encoding='utf-8') as fh:
            fh.write(tg.partition_csv(tm, blob))
        with tg.compiler_at(tm, d):
            self.assertTrue(tm.same_geometry(tm.parse_partition_csv(path), tm.parse_partition_bin(blob)))


TABLE = PROJECT_UPSTREAM.read('artifact', tm.ARTIFACT_PARTITIONS % 'Unified_ESP32C3_2400_RX')


def parts(bootloader_at=0x0, table=TABLE, app=b'app', app_at=0x10000):
    return [(bootloader_at, 'bootloader.bin', b'boot'), (0x8000, 'partitions.bin', table),
            (0xE000, 'boot_app0.bin', b'ota0'), (app_at, 'firmware.bin', app)]


def merged(laid_out):
    *rest, (app_at, _, app) = laid_out
    blob = bytearray(b'\xff' * app_at)
    for offset, _, data in rest:
        blob[offset:offset + len(data)] = data
    return bytes(blob) + app


class WholeFlash(unittest.TestCase):
    def setUp(self):
        d = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, d)
        csv = os.path.join(d, 'table.csv')
        tg.write(csv, tg.partition_csv(tm, TABLE))
        self.rows = tm.parse_partition_csv(csv)

    def problem(self, flash, laid_out):
        return tg.flash_problem(tm, flash, laid_out, self.rows)

    def test_the_parts_at_the_platforms_offsets_pass_on_either_chip(self):
        self.assertIsNone(self.problem(merged(parts()), parts()))
        self.assertIsNone(self.problem(merged(parts(0x1000)), parts(0x1000)))

    def test_a_merge_of_other_parts_is_refused(self):
        self.assertIn('parts', self.problem(merged(parts(app=b'old')), parts()))
        self.assertIn('parts', self.problem(merged(parts()) + b'\xff', parts()))
        self.assertIn('parts', self.problem(merged(parts(0x1000)), parts()))

    def test_the_table_is_the_targets(self):
        moved = bytearray(TABLE)
        moved[32 + 4:32 + 8] = struct.pack('<I', 0xA000)
        laid_out = parts(table=bytes(moved))
        self.assertIn('partition table', self.problem(merged(laid_out), laid_out))

    def test_the_app_is_at_the_first_app_slot(self):
        laid_out = parts(app_at=0x1F0000)
        self.assertIn('first app slot', self.problem(merged(laid_out), laid_out))

    def test_the_app_fits_one_slot(self):
        slot = min(r[4] for r in self.rows if r[1] == 'app')
        self.assertIsNone(self.problem(merged(parts(app=b'\0' * slot)), parts(app=b'\0' * slot)))
        over = parts(app=b'\0' * (slot + 1))
        self.assertIn('over its', self.problem(merged(over), over))


class Commit(unittest.TestCase):
    def test_the_staged_script_carries_the_commit_it_was_given(self):
        text = tg.COMMIT_SCRIPT_TEXT % 'abc1234+'
        compile(text, tg.COMMIT_SCRIPT, 'exec')
        self.assertIn("header_text('abc1234+')", text)

    def test_the_stage_env_runs_it_after_the_projects_own_scripts(self):
        env = tg.ENV_TEMPLATE % {'identity': 'x', 'board': 'b', 'flash': '4MB', 'mcu_settings': '',
                                 'commit_script': tg.COMMIT_SCRIPT, 'parts_script': tg.PARTS_SCRIPT}
        scripts = env.split('extra_scripts =')[1].split()
        self.assertEqual(scripts, ['${env:rr2.extra_scripts}', 'pre:' + tg.COMMIT_SCRIPT,
                                   'post:' + tg.PARTS_SCRIPT])

    def test_a_project_env_of_an_images_name_gives_way_to_the_generators(self):
        ini = '[env:rr2]\nboard = r\n\n[env:own]\nboard = o\n\n[env:own_bench]\nextends = env:own\n'
        staged = tg.stage_ini(ini, ['own'], '\n[env:own]\nboard = g\n')
        self.assertEqual(staged.count('[env:own]'), 1)
        self.assertIn('[env:own_project]', staged)
        self.assertIn('[env:own_bench]', staged, 'only the exact name gives way')
        self.assertIn('[env:rr2]', staged)
        self.assertTrue(staged.endswith('[env:own]\nboard = g\n'))

    def test_the_parts_script_compiles(self):
        compile(tg.PARTS_SCRIPT_TEXT, tg.PARTS_SCRIPT, 'exec')


class StageEnv(unittest.TestCase):
    def test_the_flash_size_is_the_tables_not_the_boards(self):
        rows = tm.parse_partition_csv(os.path.join(PROJECT, 'targets', 'c3_supermini_partitions.csv'))
        self.assertEqual(tg.flash_size(rows), '4MB')
        self.assertEqual(tg.flash_size([('a', 'app', 'ota_0', 0x10000, 0x400000)]), '8MB')

    def test_an_s3_image_takes_the_s3_settings_and_a_c3_image_none(self):
        def env(mcu):
            return tg.ENV_TEMPLATE % {'identity': 'x', 'board': 'b', 'flash': '4MB',
                                      'mcu_settings': tg.MCU_SETTINGS.get(mcu, ''),
                                      'commit_script': tg.COMMIT_SCRIPT, 'parts_script': tg.PARTS_SCRIPT}
        self.assertIn('board_upload.flash_size = 4MB', env('esp32c3'))
        self.assertIn('${s3_common.custom_sdkconfig}', env('esp32s3'))
        self.assertNotIn('s3_common', env('esp32c3'))

    def test_an_s3_image_takes_every_option_the_projects_s3_boards_extend(self):
        ini = configparser.ConfigParser(interpolation=None)
        ini.read(os.path.join(PROJECT, 'platformio.ini'), encoding='utf-8')
        for option in ini['s3_common']:
            if option != 'extends':
                self.assertIn('${s3_common.%s}' % option, tg.MCU_SETTINGS['esp32s3'], option)


class WorkspaceGuard(unittest.TestCase):
    def test_the_project_or_a_directory_above_it_is_refused(self):
        self.assertIn('holds the project', tg.workspace_problem(PROJECT, PROJECT))
        self.assertIn('holds the project', tg.workspace_problem(os.path.dirname(PROJECT), PROJECT))

    def test_a_git_checkout_is_refused(self):
        with tempfile.TemporaryDirectory() as d:
            os.mkdir(os.path.join(d, '.git'))
            self.assertIn('git checkout', tg.workspace_problem(d, PROJECT))

    def test_a_directory_of_its_own_or_one_inside_the_project_is_a_workspace(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertIsNone(tg.workspace_problem(d, PROJECT))
        self.assertIsNone(tg.workspace_problem(tg.DEFAULT_WORKSPACE, PROJECT))

    def test_main_refuses_before_it_loads_anything(self):
        def unreached(project):
            raise AssertionError('main went past the guard')
        load, tg.load_compiler = tg.load_compiler, unreached
        try:
            with open(os.devnull, 'w') as null, contextlib.redirect_stderr(null):
                self.assertEqual(tg.main(['--project', PROJECT, '--workspace', PROJECT, 'generate']), 2)
        finally:
            tg.load_compiler = load


class ProjectFiles(unittest.TestCase):
    def tree(self, root, paths):
        for rel in paths:
            path = os.path.join(root, rel)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, 'w') as fh:
                fh.write(rel)

    def test_a_tree_without_git_stages_every_file_under_the_staged_directories(self):
        with tempfile.TemporaryDirectory() as project, tempfile.TemporaryDirectory() as stage:
            self.tree(project, ('src/main.cpp', 'lib/Msp/Msp.h', 'scripts/__pycache__/x.pyc',
                                'include/generated/target_x.h', 'docs/notes.md'))
            self.assertEqual(tg.sync_stage(project, stage), 2)
            self.assertTrue(os.path.isfile(os.path.join(stage, 'src', 'main.cpp')))
            self.assertTrue(os.path.isfile(os.path.join(stage, 'lib', 'Msp', 'Msp.h')))
            self.assertFalse(os.path.exists(os.path.join(stage, 'docs')))
            self.assertFalse(os.path.exists(os.path.join(stage, 'include')))

    def test_a_git_checkout_stages_only_its_tracked_files(self):
        if not shutil.which('git'):
            self.skipTest('git is not installed')
        with tempfile.TemporaryDirectory() as project, tempfile.TemporaryDirectory() as stage:
            self.tree(project, ('src/main.cpp', 'src/bench.log'))
            run = dict(cwd=project, check=True, capture_output=True)
            subprocess.run(('git', 'init', '-q'), **run)
            subprocess.run(('git', 'add', 'src/main.cpp'), **run)
            self.assertEqual(sorted(p for p in tg.project_files(project) if p), ['src/main.cpp'])
            self.assertEqual(tg.sync_stage(project, stage), 1)
            self.assertFalse(os.path.exists(os.path.join(stage, 'src', 'bench.log')))


class Names(unittest.TestCase):
    def test_slug(self):
        self.assertEqual(tg.slug('Generic C3 LR1121 True Diversity', 31), 'generic_c3_lr1121_true_diversit')
        self.assertEqual(tg.slug('2400 PA', 31), 'x2400_pa')
        self.assertTrue(tm.IDENTITY.match(tg.slug('Generic C3 LR1121 True Diversity', 31)))


if __name__ == '__main__':
    unittest.main()
