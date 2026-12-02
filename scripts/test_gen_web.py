"""gen_web's suite: python -m unittest discover -s scripts -p "test_*.py"."""
import gzip
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from gen_web import (PAGE, PRODUCTS, ROOT, Refused, check_dictionaries, check_omitted, cut_regions,  # noqa: E402
                     gzip_bytes, load_dictionaries, shipped_page, strip_comments)

RAW = b'<!doctype html><title>Camera Bridge</title>' * 64


class GzipBytes(unittest.TestCase):
    def test_the_stream_is_gzip_and_gives_the_source_back(self):
        self.assertEqual(gzip.decompress(gzip_bytes(RAW)), RAW)

    def test_the_header_fields_that_vary_by_machine_are_fixed(self):
        gz = gzip_bytes(RAW)
        self.assertEqual(gz[:4], bytes([0x1f, 0x8b, 0x08, 0x00]))   # magic, deflate, no flags
        self.assertEqual(gz[4:8], bytes(4))                         # modification time
        self.assertEqual(gz[9], 255)                                # OS: unknown, on every OS

    def test_the_same_source_gives_the_same_bytes(self):
        self.assertEqual(gzip_bytes(RAW), gzip_bytes(RAW))


class StripComments(unittest.TestCase):
    PAGE = (b'<!doctype html>\n<!-- the overview -->\n<style>\n/* the look */\n.a{color:red} /* trailing */\n</style>\n'
            b'<body>\n  <!-- a card -->\n  <div>kept</div>\n<script>\n/* ---- tabs ---- */\nvar a=1;   /* after code */\n'
            b"var s='a/*b*/c';\n</script>\n</body>")

    def test_html_and_block_comments_go_and_code_stays(self):
        out = strip_comments(self.PAGE)
        self.assertNotIn(b'<!--', out)
        self.assertNotIn(b'the overview', out)
        self.assertNotIn(b'the look', out)
        self.assertNotIn(b'trailing', out)
        self.assertNotIn(b'tabs', out)
        self.assertNotIn(b'after code', out)
        self.assertIn(b'.a{color:red}', out)
        self.assertIn(b'<div>kept</div>', out)
        self.assertIn(b'var a=1;', out)

    def test_a_delimiter_inside_a_string_literal_is_left_alone(self):
        self.assertIn(b"var s='a/*b*/c';", strip_comments(self.PAGE))
        page = b"<script>var t='<!-- not a comment --> /* nor this */';\nvar u=\"a/*b\";</script>"
        self.assertEqual(strip_comments(page), page)

    def test_a_comment_that_follows_a_string_on_its_line_goes(self):
        self.assertEqual(strip_comments(b"<script>var a='x'; /* gone */\nvar b=1;</script>"), b"<script>var a='x';var b=1;</script>")

    def test_a_page_with_no_comments_is_unchanged(self):
        plain = b'<style>.a{}</style><script>var a=1;</script>'
        self.assertEqual(strip_comments(plain), plain)


class CutRegions(unittest.TestCase):
    PAGE = (b'<body>\n  <!-- @only standalone -->\n  <div id="s"></div>\n  <!-- @end -->\n'
            b'  <!-- @only receiver -->\n  <div id="r"></div>\n  <!-- @end -->\n  <div id="both"></div>\n'
            b'<script>\nvar a=1;\n/* @only receiver */\nvar r=2;\n/* @end */\nf(a/* @only standalone */,s/* @end */);\n</script>\n</body>')

    def test_a_region_is_kept_for_its_product_and_cut_for_the_other(self):
        standalone, receiver = cut_regions(self.PAGE, 'standalone'), cut_regions(self.PAGE, 'receiver')
        self.assertIn(b'id="s"', standalone)
        self.assertNotIn(b'id="r"', standalone)
        self.assertNotIn(b'var r=2;', standalone)
        self.assertIn(b'id="r"', receiver)
        self.assertIn(b'var r=2;', receiver)
        self.assertNotIn(b'id="s"', receiver)
        for cut in (standalone, receiver):
            self.assertIn(b'id="both"', cut)
            self.assertIn(b'var a=1;', cut)

    def test_a_marker_line_strips_to_nothing_and_one_inside_a_line_leaves_the_line(self):
        self.assertEqual(cut_regions(self.PAGE, 'standalone'),
                         b'<body>\n  <div id="s"></div>\n  <div id="both"></div>\n<script>\nvar a=1;\nf(a,s);\n</script>\n</body>')
        self.assertEqual(cut_regions(self.PAGE, 'receiver'),
                         b'<body>\n  <div id="r"></div>\n  <div id="both"></div>\n<script>\nvar a=1;\nvar r=2;\nf(a);\n</script>\n</body>')

    def test_a_page_with_no_regions_is_unchanged(self):
        plain = b'<body>\n<!-- a card -->\n<script>\n/* tabs */\nvar a=1;\n</script></body>'
        self.assertEqual(cut_regions(plain, 'receiver'), plain)

    def test_a_marker_inside_a_string_literal_is_text(self):
        page = b"<script>var s='/* @only receiver */';</script>"
        self.assertEqual(cut_regions(page, 'standalone'), page)

    def refused(self, page, why):
        with self.assertRaises(Refused) as e:
            cut_regions(page, 'standalone')
        self.assertIn(why, str(e.exception))

    def test_an_unclosed_region_is_refused(self):
        self.refused(b'<body>\n<!-- @only receiver -->\n<div></div>\n</body>', 'line 2: the region opened here is never closed')
        self.refused(b'<script>\n/* @only receiver */\nvar a;\n</script>', 'never closed')

    def test_a_nested_region_is_refused(self):
        self.refused(b'<!-- @only receiver -->\n<!-- @only standalone -->\n<!-- @end -->\n<!-- @end -->', 'regions do not nest')

    def test_an_end_that_closes_nothing_is_refused(self):
        self.refused(b'<script>var a;/* @end */</script>', '@end closes no region')

    def test_a_region_closed_outside_its_section_is_refused(self):
        self.refused(b'<!-- @only receiver -->\n<script>\n/* @end */\n</script>', 'closed outside the section')

    def test_a_product_nobody_builds_is_refused(self):
        self.refused(b'<!-- @only reciever --><!-- @end -->', 'reciever, which is not a product')

    def test_a_marker_that_does_not_parse_is_refused(self):
        self.refused(b'<!-- @only -->', 'is not a region marker')


class ProductKeys(unittest.TestCase):
    PAGE = (b'<!-- @only receiver -->\n<p data-t="rx.only"></p>\n<!-- @end -->\n<p data-t="both.key"></p>\n'
            b'<script>var LANGS=__LANGS__;</script>')
    EN = {'rx.only': 'Receiver', 'both.key': 'Both'}

    def test_a_key_only_a_cut_region_names_is_dropped_from_that_product(self):
        page, _ = shipped_page('standalone', self.PAGE, {'en': self.EN})
        self.assertIn(b'"both.key":"Both"', page)
        self.assertNotIn(b'rx.only', page)
        page, _ = shipped_page('receiver', self.PAGE, {'en': self.EN})
        self.assertIn(b'"rx.only":"Receiver"', page)

    def test_a_language_owes_a_product_only_the_keys_its_page_names(self):
        dicts = {'en': self.EN, 'es': {'both.key': 'Ambos'}}
        page, _ = shipped_page('standalone', self.PAGE, dicts)
        self.assertIn(b'"es":{"both.key":"Ambos"}', page)
        with self.assertRaises(Refused) as e:
            shipped_page('receiver', self.PAGE, dicts)
        self.assertIn('es: rx.only is missing', str(e.exception))

    def test_a_key_the_page_names_and_the_reference_lacks_is_refused_for_that_product(self):
        with self.assertRaises(Refused) as e:
            shipped_page('receiver', self.PAGE, {'en': {'both.key': 'Both'}})
        self.assertIn('names rx.only, which en.json lacks', str(e.exception))
        shipped_page('standalone', self.PAGE, {'en': {'both.key': 'Both'}})

    def test_a_key_no_product_names_is_refused(self):
        with self.assertRaises(Refused) as e:
            shipped_page('standalone', self.PAGE, {'en': dict(self.EN, stray='Nobody')})
        self.assertIn("holds stray, which no product's page names", str(e.exception))

    def test_a_key_the_reference_lacks_is_refused_whatever_the_product_names(self):
        self.assertEqual(check_dictionaries({'en': self.EN, 'es': {'both.key': 'Ambos', 'extra': 'x'}}, {'both.key'}),
                         ['es: extra is not in en'])


class OmittedNames(unittest.TestCase):
    def test_a_read_of_a_name_the_receivers_snapshot_omits_is_found(self):
        page = b'<script>var a=S.fc.state, b=S.cameras.list, c=S.fcSupported;</script>'
        self.assertEqual(check_omitted(page, 'standalone'), [])
        problems = check_omitted(page, 'receiver')
        self.assertEqual(len(problems), 2)
        self.assertIn('reads S.fc,', problems[0])
        self.assertIn('reads S.fcSupported,', problems[1])

    def test_a_name_that_only_starts_like_an_omitted_one_is_not(self):
        self.assertEqual(check_omitted(b'<script>var a=S.rcx, b=S.osdSend, c=MS.rc;</script>', 'receiver'), [])

    def test_a_planted_read_refuses_the_receivers_page_and_not_the_standalones(self):
        page = b'<script>var LANGS=__LANGS__;\n/* @only standalone */\nvar m=S.monitor;\n/* @end */\nvar u=S.update;</script>'
        with self.assertRaises(Refused) as e:
            shipped_page('receiver', page, {'en': {}})
        self.assertIn("reads S.update, which the receiver's snapshot leaves out", str(e.exception))
        self.assertNotIn('S.monitor', str(e.exception))
        shipped_page('standalone', page, {'en': {}})

    def test_the_receivers_omitted_names_are_the_snapshots_sections(self):
        # A section's key in the document is its name with the first letter lowered; All is
        # the mask of every one.
        with open(os.path.join(ROOT, 'lib', 'Setup', 'SnapshotJson.h'), encoding='utf-8') as fh:
            header = fh.read()
        block = re.search(r'namespace SnapshotSection\s*\{(.*?)\}', header, re.S)
        self.assertTrue(block, 'SnapshotJson.h holds no SnapshotSection namespace')
        sections = [name[0].lower() + name[1:] for name in re.findall(r'\b(\w+)\s*=', block.group(1)) if name != 'All']
        self.assertTrue(sections)
        self.assertEqual(sorted(PRODUCTS['receiver'].omits), sorted(sections))


class TheRealPage(unittest.TestCase):
    """web/index.html itself, as each product ships it. The receiver carries English alone
    until its words are translated."""
    LANGS = {'standalone': None, 'receiver': ['en']}

    @classmethod
    def setUpClass(cls):
        with open(os.path.join(ROOT, PAGE), 'rb') as fh:
            raw = fh.read()
        cls.pages = {product: shipped_page(product, raw, load_dictionaries(cls.LANGS[product]))[0] for product in PRODUCTS}

    def test_each_product_ships_a_page_of_its_own(self):
        self.assertNotEqual(self.pages['standalone'], self.pages['receiver'])
        for page in self.pages.values():
            self.assertNotIn(b'@only', page)
            self.assertNotIn(b'@end', page)

    def test_a_products_own_words_are_in_its_page_alone(self):
        for word, mine, other in ((b'"rxreset.title"', 'receiver', 'standalone'), (b'"ctl.overlap"', 'receiver', 'standalone'),
                                  (b'"tab.status"', 'standalone', 'receiver'), (b'"fw.upload"', 'standalone', 'receiver')):
            self.assertIn(word, self.pages[mine])
            self.assertNotIn(word, self.pages[other])

    @unittest.skipUnless(shutil.which('node'), 'node is not installed')
    def test_each_cuts_scripts_parse(self):
        for product, page in self.pages.items():
            scripts = re.findall(rb'<script>(.*?)</script>', page, re.S)
            self.assertTrue(scripts)
            for script in scripts:
                with tempfile.TemporaryDirectory() as tmp:
                    path = os.path.join(tmp, product + '.js')
                    with open(path, 'wb') as fh:
                        fh.write(script)
                    done = subprocess.run(['node', '--check', path], capture_output=True, text=True)
                self.assertEqual(done.returncode, 0, '%s: %s' % (product, done.stderr))


if __name__ == '__main__':
    unittest.main()
