import argparse
import contextlib
import hashlib
import io
import json
import os
import subprocess
import tempfile
import unittest

import test_targetgen as T
from test_targetgen import tg, tm, product, C3

import assemble
import assemble_vectors
import integrated as ig

ELRS = os.environ.get('TRIKLET_ELRS') or os.path.join(os.path.dirname(T.PROJECT), 'triklet-elrs')
BOTH = ('FCC', 'LBT')
FW = 'Unified_ESP32C3_2400_RX'
ENV = ig.ENV_FORMAT % FW


esp_image = assemble_vectors.esp_image


def family_binary(name, trailer=b'upstream-trailer', mark=ig.TRIKLET_MARK + bytes((0, 3, 8))):
    image = esp_image((100, 37, 64), b'\xBE\xEF\xCA\xFE' + name.encode() + b'\0' + mark)
    end = assemble.firmware_end(image)
    return image + b'\0' * (end - len(image)) + trailer


def quiet():
    return contextlib.redirect_stdout(io.StringIO())


class Run:
    def __init__(self, fork, ancestor=True, parts=ig.PARTS, firmware=None):
        self.fork, self.ancestor, self.parts, self.firmware = fork, ancestor, parts, firmware
        self.calls = []

    def __call__(self, argv, **kw):
        self.calls.append((argv, kw))
        if argv[0] == 'git':
            out = b'f00dfeed\n' if 'rev-parse' in argv else b''
            return subprocess.CompletedProcess(argv, 0 if self.ancestor or 'rev-parse' in argv else 1, out, b'')
        env = argv[argv.index('-e') + 1]
        made = os.path.join(self.fork, 'src', '.pio', 'build', env)
        os.makedirs(made, exist_ok=True)
        for p in self.parts:
            with open(os.path.join(made, p), 'wb') as fh:
                fh.write(self.firmware(env) if p == 'firmware.bin' else p.encode())
        return subprocess.CompletedProcess(argv, 0)


class Case(unittest.TestCase):
    def workspace(self, layouts, makers, variants=None):
        ws = T.Workspace(layouts, makers, variants=variants)
        self.addCleanup(ws.close)
        return ws

    def args(self, ws, **kw):
        return argparse.Namespace(workspace=ws.dir, project=ws.project, release=tm.RELEASE, **kw)

    def families(self, ws):
        with quiet():
            self.assertEqual(ig.cmd_families(tm, self.args(ws)), 0)
        return tg.read_json(os.path.join(ig.build_dir(ws.dir, tm.RELEASE), 'families.json'))

    def fork(self, ws, envs):
        fork = os.path.join(ws.dir, 'fork')
        os.makedirs(os.path.join(fork, 'src', 'targets'))
        tg.write(os.path.join(fork, 'src', 'targets', 'triklet.ini'),
                 ''.join('[env:%s]\nextends = x\n\n' % e for e in envs))
        return fork


ACME = {'acme': {'name': 'ACME', 'rx_2400': {
    'a': dict(product('Generic C3.json', 'ACME A'), lua_name='ACME A RX', upload_methods=['wifi', 'uart', 'betaflight']),
    'old': dict(product('Generic C3.json', 'ACME Old'), lua_name='ACME Old', prior_target_name='Acme_Old_RX',
                upload_methods=['uart', 'wifi']),
    'vtx': product('Generic C3.json', 'ACME VTX', vtx_nss=5),
    'novtx': product('Generic C3.json', 'ACME no VTX', vtx_nss=-1),
    '8285': product('Generic C3.json', 'ACME 8285', platform='esp8285', firmware='Unified_ESP8285_2400_RX')}}}


class Families(Case):
    def test_the_regulatory_table_follows_the_release_workflow(self):
        rules = tg.read_json(ig.REGULATORY)
        self.assertEqual(sorted(ig.regulatory_variants(rules, 'Unified_ESP32C3_2400_RX')), ['FCC', 'LBT'])
        self.assertEqual(ig.regulatory_variants(rules, 'Unified_ESP32_LR1121_RX')['LBT'],
                         '-DRegulatory_Domain_EU_CE_2400 -DRegulatory_Domain_FCC_915')
        self.assertEqual(ig.regulatory_variants(rules, 'Unified_ESP32_900_RX'),
                         {'FCC': '-DRegulatory_Domain_FCC_915'})
        takes = [ig.takes_domain(f) for fw in ('Unified_ESP32_LR1121_RX', 'Unified_ESP32_2400_RX')
                 for f in ig.regulatory_variants(rules, fw).values()]
        self.assertEqual(takes, [True, True, False, False], 'a sub-GHz band takes a domain, in either variant')
        self.assertEqual(sorted(ig.regulatory_variants(rules, 'fm30_rx')), ['FCC'],
                         'the match is as a shell case matches: case and all')

    def test_products_group_by_family_with_the_refusals_reasoned(self):
        ws = self.workspace({'Generic C3.json': C3}, ACME, {FW: BOTH})
        d = self.families(ws)
        self.assertEqual(sorted(d['products']), ['acme.rx_2400.a', 'acme.rx_2400.novtx', 'acme.rx_2400.old'])
        fam = d['families'][FW]
        self.assertEqual(fam['env'], ENV)
        self.assertEqual(fam['target_name'], 'UNIFIED_ESP32C3_2400_RX', "the stock family's name (ruling g)")
        self.assertEqual(sorted(fam['variants']), ['FCC', 'LBT'])
        self.assertIn('SPI video transmitter', d['refused']['acme.rx_2400.vtx'][0])
        self.assertIn('no BLE', d['refused']['acme.rx_2400.8285'][0])
        a = d['products']['acme.rx_2400.a']
        self.assertEqual((a['manufacturer'], a['device_name'], a['family']),
                         ('ACME', 'ACME A RX', FW))

    def test_a_family_whose_variants_are_not_the_releases_is_refused(self):
        ws = self.workspace({'Generic C3.json': C3}, ACME, {FW: ('FCC',)})
        d = self.families(ws)
        self.assertEqual(d['products'], {})
        self.assertIn('the release ships FCC of it, regulatory.json yields FCC/LBT', d['refused']['acme.rx_2400.a'][0])


class Assemble(unittest.TestCase):
    LAYOUT = {'serial_rx': 20, 'serial_tx': 21, 'led_rgb': 8}

    def test_the_end_is_upstreams(self):
        image = esp_image((100, 37, 64))
        last = 24 + 3 * 8 + 100 + 37 + 64
        self.assertEqual(assemble.firmware_end(image), ((last + 16) & ~15) + 32)

    def test_a_two_segment_image_is_refused(self):
        with self.assertRaises(assemble.AssemblyError):
            assemble.firmware_end(esp_image((10, 10)))

    def test_it_reads_back_and_keeps_upstreams_order_and_separators(self):
        fw = family_binary('X')
        image = assemble.assemble(fw, 'ACME A', 'ACME A RX', {'rcvr-uart-baud': 420000, 'uid': [1, 2, 3, 4, 5, 6]},
                                  self.LAYOUT, {'led_rgb': 9, 'button': 0}, 7)
        end = assemble.firmware_end(fw)
        self.assertEqual(image[:end], fw[:end])
        back = assemble.decode(image)
        self.assertEqual(back['layout'], {'serial_rx': 20, 'serial_tx': 21, 'led_rgb': 9, 'button': 0})
        opts = image[end + 144:end + 144 + 512].rstrip(b'\0')
        self.assertEqual(opts, b'{"uid": [1, 2, 3, 4, 5, 6], "rcvr-uart-baud": 420000, "flash-discriminator": 7}')
        lay = image[end + 656:end + 656 + 2048].rstrip(b'\0')
        self.assertEqual(lay, b'{"serial_rx": 20, "serial_tx": 21, "led_rgb": 9, "button": 0}')

    def test_a_prior_target_name_follows_upper_cased(self):
        image = assemble.assemble(family_binary('X', b''), 'P', 'D', {}, self.LAYOUT, None, 1, 'Acme_Old_RX')
        self.assertTrue(image.endswith(b'\xBE\xEF\xCA\xFEACME_OLD_RX\0'))

    def test_over_width_json_is_refused_and_names_are_cut(self):
        big = {'k%d' % i: i for i in range(400)}
        with self.assertRaises(assemble.AssemblyError):
            assemble.assemble(family_binary('X'), 'P', 'D', {}, big)
        with self.assertRaises(assemble.AssemblyError):
            assemble.assemble(family_binary('X'), 'P', 'D', {'bogus': 1}, self.LAYOUT)
        back = assemble.decode(assemble.assemble(family_binary('X'), 'P', 'a device name too long', {}, self.LAYOUT))
        self.assertEqual(back['device_name'], 'a device name to')

    def test_uid(self):
        self.assertEqual(assemble.uid('1,2,3,4'), [0, 0, 1, 2, 3, 4])
        self.assertEqual(assemble.uid('phrase'),
                         list(hashlib.md5(b'-DMY_BINDING_PHRASE="phrase"').digest()[:6]))

    @unittest.skipUnless(os.path.isfile(os.path.join(ELRS, 'src', 'python', 'UnifiedConfiguration.py')),
                         'no triklet-elrs checkout at %s (TRIKLET_ELRS)' % ELRS)
    def test_it_is_upstreams_appendToFirmware_byte_for_byte(self):
        upstream = ig.Upstream(ELRS, self.enterContext(tempfile.TemporaryDirectory()))
        fw = family_binary('X', b'')
        prod = {'product_name': 'ACME A', 'device_name': 'ACME A RX', 'overlay': {'led_rgb': 9, 'button': 0},
                'prior_target_name': 'Acme_Old_RX'}
        opts = {'uid': assemble.uid('a phrase'), 'wifi-on-interval': 60, 'rcvr-uart-baud': 420000,
                'lock-on-first-connection': True, 'domain': 1}
        ours = assemble.assemble(fw, prod['product_name'], prod['device_name'], opts, self.LAYOUT,
                                 prod['overlay'], 123456, prod['prior_target_name'])
        theirs = upstream.image(fw, prod, json.dumps(self.LAYOUT), assemble.options_json(opts, 123456))
        self.assertEqual(ours, theirs)
        for case in assemble_vectors.CASES:
            try:
                ours = assemble_vectors.image(case)
            except assemble.AssemblyError:
                continue
            with self.subTest(case['name']):
                theirs = upstream.image(assemble_vectors.FIRMWARES[case['firmware']], case,
                                        json.dumps(case['layout']),
                                        assemble.options_json(case['options'], case['discriminator']))
                self.assertEqual(ours, theirs)
        for phrase in assemble_vectors.PHRASES:
            self.assertEqual(assemble.uid(phrase), list(upstream.uid(phrase)), phrase)

    def test_the_web_flashers_vectors_are_current(self):
        with open(assemble_vectors.OUT, encoding='utf-8', newline='') as fh:
            self.assertTrue(fh.read() == assemble_vectors.text(),
                            'run python targetgen/assemble_vectors.py and commit web-flasher/test/assemble_vectors.json')


class Build(Case):
    def setUp(self):
        self.ws = self.workspace({'Generic C3.json': C3}, ACME, {FW: BOTH})
        self.families(self.ws)

    def build(self, fork, run, *families):
        a = self.args(self.ws, fork=fork, families=list(families))
        with quiet() as out, contextlib.redirect_stderr(io.StringIO()):
            rc = ig.cmd_family_build(tm, a, run=run)
        return rc, out.getvalue()

    def test_each_variant_builds_with_its_flags_and_no_input(self):
        fork = self.fork(self.ws, [ENV])
        run = Run(fork, firmware=lambda env: family_binary('UNIFIED_ESP32C3_2400_RX'))
        rc, _ = self.build(fork, run)
        self.assertEqual(rc, 0)
        pio = [(argv, kw) for argv, kw in run.calls if argv[0] == 'pio']
        self.assertEqual([kw['env']['PLATFORMIO_BUILD_FLAGS'] for _, kw in pio],
                         ['-DRegulatory_Domain_ISM_2400', '-DRegulatory_Domain_EU_CE_2400'])
        self.assertTrue(all(kw['stdin'] is subprocess.DEVNULL for _, kw in run.calls))
        self.assertEqual(pio[0][0], ('pio', 'run', '-d', os.path.join(fork, 'src'),
                                     '-e', ENV))
        kept = os.path.join(ig.build_dir(self.ws.dir, tm.RELEASE), 'LBT', FW)
        self.assertEqual(sorted(os.listdir(kept)), sorted(ig.PARTS + ('build.json', 'build.log')))
        self.assertEqual(tg.read_json(os.path.join(kept, 'build.json'))['fork_commit'], 'f00dfeed')

    def test_a_fork_not_on_the_release_is_refused(self):
        fork = self.fork(self.ws, [ENV])
        rc, _ = self.build(fork, Run(fork, ancestor=False))
        self.assertEqual(rc, 2)

    def test_a_family_with_no_env_in_the_fork_is_reported_not_built(self):
        fork = self.fork(self.ws, [])
        run = Run(fork)
        rc, out = self.build(fork, run)
        self.assertEqual(rc, 1)
        self.assertIn('the fork declares no env Unified_ESP32C3_2400_RX_TRIKLET_via_UART', out)
        self.assertFalse([c for c in run.calls if c[0][0] == 'pio'])

    def test_a_build_missing_a_part_is_not_kept(self):
        fork = self.fork(self.ws, [ENV])
        rc, out = self.build(fork, Run(fork, parts=('firmware.bin',), firmware=lambda e: b'x'))
        self.assertEqual(rc, 1)
        self.assertIn('the build made no bootloader.bin', out)


class Publish(Case):
    def setUp(self):
        self.ws = self.workspace({'Generic C3.json': C3}, ACME, {FW: BOTH})
        self.families(self.ws)
        self.fork_dir = self.fork(self.ws, [ENV])

    def built(self, name='UNIFIED_ESP32C3_2400_RX', trailer=b'one', table=None, **kw):
        def firmware(env):
            return family_binary(name, trailer, **kw)
        run = Run(self.fork_dir, firmware=firmware)
        with quiet():
            ig.cmd_family_build(tm, self.args(self.ws, fork=self.fork_dir, families=[]), run=run)
        for v in BOTH:
            tg.write_bytes(os.path.join(ig.build_dir(self.ws.dir, tm.RELEASE), v, FW, 'partitions.bin'),
                           self.ws.partitions if table is None else table)

    def publish(self):
        with quiet() as out:
            rc = ig.cmd_integrated(tm, self.args(self.ws, fork=None))
        path = os.path.join(ig.publish_dir(self.ws.dir), 'integrated.json')
        return rc, out.getvalue(), tg.read_json(path) if os.path.exists(path) else None

    def test_it_publishes_the_families_and_products_for_the_page(self):
        self.built()
        rc, out, m = self.publish()
        self.assertEqual(rc, 0, out)
        self.assertEqual((m['kind'], m['schema']), ('triklet-elrs', 1))
        (rel,) = m['releases']
        self.assertEqual((rel['release'], rel['assembly']), (tm.RELEASE, 'elrs-unified-1'))
        self.assertEqual(rel['default_options'],
                         {'wifi-on-interval': 60, 'rcvr-uart-baud': 420000, 'lock-on-first-connection': True})
        self.assertEqual([(f['name'], f['variant']) for f in rel['families']],
                         [(FW, 'FCC'), (FW, 'LBT')])
        fam = rel['families'][0]
        self.assertFalse(fam['takes_domain'], 'a 2.4 GHz family has no domain to choose')
        self.assertEqual([(p['file'].rsplit('/', 1)[1], p['offset']) for p in fam['parts']],
                         [('bootloader.bin', '0x0'), ('partitions.bin', '0x8000'), ('boot_app0.bin', '0xE000'),
                          ('firmware.bin', '0x10000')])
        self.assertEqual(sorted(p['id'] for p in rel['products']),
                         ['acme.rx_2400.a', 'acme.rx_2400.novtx', 'acme.rx_2400.old'])
        a = next(p for p in rel['products'] if p['id'] == 'acme.rx_2400.a')
        self.assertEqual(sorted(a['check']), ['FCC', 'LBT'])
        methods = {p['id']: p['upload_methods'] for p in rel['products']}
        self.assertEqual(methods, {'acme.rx_2400.a': ['betaflight', 'uart', 'wifi'],
                                   'acme.rx_2400.old': ['uart', 'wifi'], 'acme.rx_2400.novtx': []},
                         "upstream's flashing methods, per product, for the page's paths")
        for f in rel['families']:
            self.assertEqual(f['parts'][-1]['file'], f['file'], 'the app part is the family binary the page assembles')
        layout = os.path.join(ig.publish_dir(self.ws.dir), a['layout']['file'])
        with open(layout, encoding='utf-8') as fh:
            self.assertEqual(fh.read(), assemble.encode(C3), 'the block as the image carries it')
        novtx = next(p for p in rel['products'] if p['id'] == 'acme.rx_2400.novtx')
        with open(os.path.join(ig.publish_dir(self.ws.dir), novtx['layout']['file']), encoding='utf-8') as fh:
            self.assertEqual(fh.read(), assemble.encode(dict(C3, vtx_nss=-1)), 'with its overlay applied')
        self.assertNotIn('overlay', novtx)
        self.assertFalse(os.path.exists(os.path.join(self.ws.dir, 'manifest.json')), 'the standalone list is untouched')

    def test_the_builds_own_trailer_is_cut(self):
        self.built(trailer=b'one')
        _, _, first = self.publish()
        self.built(trailer=b'another, longer trailer')
        _, _, second = self.publish()
        self.assertEqual([f['sha256'] for f in first['releases'][0]['families']],
                         [f['sha256'] for f in second['releases'][0]['families']])

    def test_a_family_naming_another_target_is_not_published(self):
        self.built(name='UNIFIED_ESP32C3_2400_RX_TRIKLET')
        rc, out, m = self.publish()
        self.assertEqual(rc, 1)
        self.assertIn('expected exactly', out)
        self.assertEqual(m['releases'][0]['families'], [])
        self.assertEqual(m['releases'][0]['products'], [], 'a product of an unpublished family is absent')

    def test_a_foreign_partition_table_is_not_published(self):
        rows = tm.parse_partition_bin(self.ws.partitions)
        other = bytearray(self.ws.partitions)
        other[32 * (len(rows) - 1) + 8] ^= 0x10
        self.built(table=bytes(other))
        rc, out, _ = self.publish()
        self.assertEqual(rc, 1)
        self.assertIn("partition table is not the release's", out)

    def test_a_family_without_triklets_mark_is_not_published(self):
        self.built(mark=b'')
        rc, out, m = self.publish()
        self.assertEqual(rc, 1)
        self.assertIn('no triklet mark', out)
        self.assertEqual(m['releases'][0]['families'], [])

    def test_a_republish_keeps_the_other_releases(self):
        pub = ig.publish_dir(self.ws.dir)
        ig.write_manifest(pub, {'release': '4.0.0', 'families': [], 'products': []})
        self.built()
        _, _, m = self.publish()
        self.assertEqual([r['release'] for r in m['releases']], [tm.RELEASE, '4.0.0'])


if __name__ == '__main__':
    unittest.main()
