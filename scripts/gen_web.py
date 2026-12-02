"""Compile the Setup page into the image.

Reads web/index.html, the page's dictionaries under web/lang/ and a licence
text, gzips the page and the licence, and writes a header of byte arrays the
server sends with Content-Encoding: gzip. Committed, and CI rebuilds and diffs
it (--check), ExpressLRS's rule for generated artifacts.

One page source serves two products, each a cut of it (cut_regions):

  python scripts/gen_web.py
      the standalone bridge: every language, the repository's LICENSE,
      include/generated/web_assets.h.
  python scripts/gen_web.py --product receiver --langs en --licence <text> --out <header>
      triklet inside an ExpressLRS receiver. The header is the caller's, and its
      symbols carry their own prefix, so an image may include either or both.

Exit codes: 0 ok, 1 the artifact is stale (--check) or a source is refused.
"""
import argparse
import collections
import glob
import hashlib
import json
import os
import re
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'include', 'generated', 'web_assets.h')
LANG_DIR = os.path.join(ROOT, 'web', 'lang')
# The language every other is checked against, and the page's own.
REFERENCE = 'en'

PAGE = 'web/index.html'
# The licence text the About sheet shows is served by the device. The standalone's is
# the repository's own, one copy, so the image cannot carry a text the repository does
# not; the receiver's is the text of the image it is built into (--licence).
LICENCE = 'LICENSE'


# prefix: the header's symbols are k<prefix>IndexHtmlGz, k<prefix>LicenceTxtGz and each
#   one's ...Len.
# omits: the top-level names the product's snapshot document leaves out. Its cut of the
#   page may not read one: check_omitted().
# out: the header the repository keeps for the product, built from its own LICENSE, or
#   None when the header belongs to the image that includes it.
Product = collections.namedtuple('Product', 'prefix omits out', defaults=((), None))

PRODUCTS = {
    'standalone': Product('Web', out=OUT),
    'receiver': Product('TrikletWeb', omits=(
        'fc', 'rc', 'entry', 'identify', 'monitor', 'fcSupported', 'osd', 'network', 'update')),
}


# The page's comments stay in web/; the image carries none of them. The markup's HTML comments go, and the style and script sections are tokenised: a
# string literal is copied through whole, so a delimiter inside one is never read as a
# comment, and a block comment is dropped with the line it stood on. render() then refuses
# a shipped page in which either delimiter survives, so the rule is checked against the
# real page at every generation and every --check, not only in the suite.
_HTML_COMMENT = re.compile(rb'[ \t]*<!--(?P<body>.*?)-->[ \t]*\n?', re.S)
_SECTION = re.compile(rb'<(style|script)>(.*?)</\1>', re.S)
_TOKEN = re.compile(rb"'(?:\\.|[^'\\\n])*'|\"(?:\\.|[^\"\\\n])*\"|(?P<c>[ \t]*/\*(?P<body>.*?)\*/[ \t]*\n?)", re.S)


def _strip_section(body):
    return _TOKEN.sub(lambda m: b'' if m.group('c') is not None else m.group(0), body)


def strip_comments(raw):
    out = []
    pos = 0
    for m in _SECTION.finditer(raw):
        out.append(_HTML_COMMENT.sub(b'', raw[pos:m.start(2)]))
        out.append(_strip_section(m.group(2)))
        pos = m.end(2)
    out.append(_HTML_COMMENT.sub(b'', raw[pos:]))
    return b''.join(out)


class CommentSurvived(Exception):
    """A comment delimiter is still in the shipped page: the strip did not understand it."""


class Refused(Exception):
    """A dictionary or the page's use of it would show the user a missing or wrong string,
    or the page's regions or its reads of the snapshot do not fit the product."""


# A region of the page that only one product ships:
#
#   <!-- @only receiver --> ... <!-- @end -->     in the markup
#   /* @only receiver */ ... /* @end */           in a style or a script section
#
# The product named keeps the region's content and every other product loses it. The
# markers themselves ship in none: one alone on its line goes with the line, and one
# inside a line goes alone, leaving the text either side of it as it stood. So a page
# with its markers and the other products' regions taken out is byte for byte what the
# product's page would be had it been written alone. Regions do not nest, and one is
# closed in the section, or the stretch of markup, that opened it.
_MARKER = re.compile(rb'(?:@only[ \t]+(\w+)|@end)\Z')
_ALONE_AFTER = re.compile(rb'[ \t]*(?:\r?\n|\Z)')


def _line(raw, pos):
    return raw.count(b'\n', 0, pos) + 1


def _markers(raw):
    """The page's markers in order: (start, end, product or None for @end, segment). A
    segment is one section or one stretch of markup between sections."""
    found = []

    def take(m, opener, closer, segment):
        """`m` is a comment whose `body` group stands between `opener` and `closer`."""
        start, end = m.start('body') - len(opener), m.end('body') + len(closer)
        text = m.group('body').strip()
        if not text.startswith(b'@'):
            return
        mark = _MARKER.match(text)
        if not mark:
            raise Refused('%s line %d: "%s" is not a region marker' % (PAGE, _line(raw, start), text.decode('utf-8', 'replace')))
        product = mark.group(1).decode() if mark.group(1) else None
        if product is not None and product not in PRODUCTS:
            raise Refused('%s line %d: @only names %s, which is not a product' % (PAGE, _line(raw, start), product))
        found.append((start, end, product, segment))

    def markup(start, end, segment):
        for m in _HTML_COMMENT.finditer(raw, start, end):
            take(m, b'<!--', b'-->', segment)

    pos = 0
    segment = 0
    for section in _SECTION.finditer(raw):
        markup(pos, section.start(2), segment)
        for m in _TOKEN.finditer(raw, section.start(2), section.end(2)):
            if m.group('c') is not None:
                take(m, b'/*', b'*/', segment + 1)
        pos = section.end(2)
        segment += 2
    markup(pos, len(raw), segment)
    return found


def _extent(raw, start, end):
    """What goes with a marker: its line when it stands alone on one, else itself."""
    line = raw.rfind(b'\n', 0, start) + 1
    after = _ALONE_AFTER.match(raw, end)
    if raw[line:start].strip(b' \t') == b'' and after:
        return line, after.end()
    return start, end


def cut_regions(raw, product):
    """The page as `product` ships it: the other products' regions and every marker gone."""
    drop = []
    opened = None
    for start, end, only, segment in _markers(raw):
        if only is not None:
            if opened:
                raise Refused('%s line %d: a region opens inside the one opened on line %d; regions do not nest' % (
                    PAGE, _line(raw, start), _line(raw, opened[0])))
            opened = (start, end, only, segment)
            continue
        if not opened:
            raise Refused('%s line %d: @end closes no region' % (PAGE, _line(raw, start)))
        if opened[3] != segment:
            raise Refused('%s line %d: the region opened on line %d is closed outside the section that opened it' % (
                PAGE, _line(raw, start), _line(raw, opened[0])))
        first, last = _extent(raw, opened[0], opened[1]), _extent(raw, start, end)
        drop += [first, last] if opened[2] == product else [(first[0], last[1])]
        opened = None
    if opened:
        raise Refused('%s line %d: the region opened here is never closed' % (PAGE, _line(raw, opened[0])))
    out = []
    pos = 0
    for start, end in drop:
        out.append(raw[pos:start])
        pos = end
    out.append(raw[pos:])
    return b''.join(out)


# The page's words (web/lang/<lang>.json): one flat object of key to text, or to a plural,
# an object of CLDR categories that has at least `other`. A {name} is filled in by the page.
# Every language holds the keys its product's page names, each with the reference's
# placeholders, and none the reference lacks, so a key missing from one is refused here
# rather than shown as its English or as the key.
PLURALS = {'zero', 'one', 'two', 'few', 'many', 'other'}
PLACEHOLDER = re.compile(r'\{(\w+)\}')
# Where the page names a key: an attribute the page fills (data-t, data-h, data-t-title,
# data-t-aria-label), a call tr('key') in the script, or a dotted literal ('cond.PairingLost')
# a table holds for tr().
PAGE_KEY = re.compile(r'''data-(?:t|h|t-title|t-aria-label)="([^"]+)"|\btr\('([^']+)'[,)]|'([a-z][A-Za-z]*(?:\.[A-Za-z0-9]+)+)\'''')
TOKEN = b'__LANGS__'


def _forms(value):
    return value.values() if isinstance(value, dict) else [value]


def _placeholders(value):
    return {name for form in _forms(value) for name in PLACEHOLDER.findall(form)}


def _value_problem(value):
    if isinstance(value, str):
        return None
    if not isinstance(value, dict) or 'other' not in value:
        return 'is neither a string nor a plural with an "other" form'
    if set(value) - PLURALS:
        return 'has plural forms that are not CLDR categories: %s' % ', '.join(sorted(set(value) - PLURALS))
    if not all(isinstance(f, str) for f in value.values()):
        return 'has a plural form that is not a string'
    return None


def check_dictionaries(dicts, keys=None):
    """The problems with a {lang: {key: value}} set, checked against the reference. Each
    language holds every one of `keys`, the keys a product's page names; with none given,
    every key of the reference. A language may lack a reference key outside `keys`: it is
    another product's."""
    if REFERENCE not in dicts:
        return ['web/lang/%s.json is missing; it is the reference' % REFERENCE]
    ref = dicts[REFERENCE]
    wanted = set(ref) if keys is None else set(ref) & set(keys)
    problems = []
    for lang in sorted(dicts):
        d = dicts[lang]
        for key in sorted(d):
            why = _value_problem(d[key])
            if why:
                problems.append('%s: %s %s' % (lang, key, why))
        if lang == REFERENCE:
            continue
        for key in sorted(wanted - set(d)):
            problems.append('%s: %s is missing' % (lang, key))
        for key in sorted(set(d) - set(ref)):
            problems.append('%s: %s is not in %s' % (lang, key, REFERENCE))
        for key in sorted(set(ref) & set(d)):
            if _value_problem(d[key]) or _value_problem(ref[key]):
                continue
            mine, theirs = _placeholders(d[key]), _placeholders(ref[key])
            if mine != theirs:
                problems.append('%s: %s has placeholders %s, %s has %s' % (
                    lang, key, sorted(mine), REFERENCE, sorted(theirs)))
    return problems


def page_keys(page):
    """The keys a page names."""
    return {a or b or c for a, b, c in PAGE_KEY.findall(page.decode('utf-8'))}


def check_page_keys(named, ref, named_by_any):
    """The problems between a product's keys and the reference: a key its page names that
    the dictionary lacks, and a dictionary key no product's page names."""
    return (['%s names %s, which %s.json lacks' % (PAGE, k, REFERENCE) for k in sorted(named - set(ref))]
            + ["%s.json holds %s, which no product's page names" % (REFERENCE, k) for k in sorted(set(ref) - named_by_any)])


def check_omitted(page, product):
    """The page's reads of the snapshot that `product`'s document cannot answer. The page
    holds the snapshot in S, so a read is S.<name>."""
    omits = PRODUCTS[product].omits
    if not omits:
        return []
    reads = re.findall(r'\bS\.(%s)\b' % '|'.join(omits), page.decode('utf-8'))
    return ["%s reads S.%s, which the %s's snapshot leaves out" % (PAGE, name, product) for name in sorted(set(reads))]


def load_dictionaries(langs=None):
    """{lang: {key: value}}, in language order: every language, or those of `langs`."""
    have = [os.path.splitext(os.path.basename(path))[0] for path in sorted(glob.glob(os.path.join(LANG_DIR, '*.json')))]
    for lang in langs or []:
        if lang not in have:
            raise Refused('web/lang/%s.json is not there; the languages are %s' % (lang, ', '.join(have)))
    dicts = {}
    for lang in have:
        if langs and lang not in langs:
            continue
        try:
            with open(os.path.join(LANG_DIR, lang + '.json'), encoding='utf-8') as fh:
                dicts[lang] = json.load(fh)
        except ValueError as e:
            raise Refused('web/lang/%s.json: %s' % (lang, e))
        if not isinstance(dicts[lang], dict):
            raise Refused('web/lang/%s.json is not one object of key to text' % lang)
    return dicts


def embed(page, dicts):
    """The page with its one TOKEN replaced by the dictionaries, as a script literal."""
    if page.count(TOKEN) != 1:
        raise Refused('web/index.html holds %s %d times; the dictionaries go in once' % (
            TOKEN.decode(), page.count(TOKEN)))
    blob = json.dumps(dicts, ensure_ascii=False, separators=(',', ':'))
    # Inside a <script>, `</` would end it; `<\/` is the same JSON string.
    return page.replace(TOKEN, blob.replace('</', '<\\/').encode('utf-8'))


def gzip_bytes(raw):
    # The same source must give the same bytes on every machine. zlib writes the gzip
    # header, and stamps it with the OS it was built for: 3 on Linux, 10 on Windows.
    # gzip.compress(mtime=0) keeps that byte up to Python 3.12 and forces it to 255 from
    # 3.13, so the artifact depended on who generated it. Both variable fields are fixed
    # here: the modification time to 0, the OS to 255, "unknown".
    gz = zlib.compress(raw, 9, wbits=31)
    return gz[:4] + bytes(4) + gz[8:9] + bytes([255]) + gz[10:]


def shipped_page(product, raw, dicts):
    """`product`'s page as the image holds it, and its size before the dictionaries go
    in. Refuses a page the product cannot ship."""
    cuts = {name: strip_comments(cut_regions(raw, name)) for name in PRODUCTS}
    stripped = cuts[product]
    for mark in (b'/*', b'<!--'):
        if mark in stripped:
            raise CommentSurvived('%s: %r survives in the shipped page' % (PAGE, mark))
    keys = {name: page_keys(cut) for name, cut in cuts.items()}
    named = keys[product]
    problems = (check_dictionaries(dicts, named)
                + check_page_keys(named, dicts.get(REFERENCE, {}), set().union(*keys.values()))
                + check_omitted(stripped, product))
    if problems:
        raise Refused('; '.join(problems))
    # The dictionaries go in after the strip: they are text a translator writes, and
    # a "/*" in one is a string, not a comment. Each holds the product's keys only.
    mine = {lang: {k: v for k, v in d.items() if k in named} for lang, d in dicts.items()}
    return embed(stripped, mine), len(stripped)


def _read(path):
    with open(path, 'rb') as fh:
        return fh.read()


def render(product='standalone', langs=None, licence=None):
    dicts = load_dictionaries(langs)
    prefix = PRODUCTS[product].prefix
    own = PRODUCTS[product].out is not None
    lines = ['// Generated by scripts/gen_web.py from web/ and LICENSE. Do not edit; edit the source and rerun.' if own
             else '// Generated by scripts/gen_web.py --product %s from web/ and a licence text. Do not edit; '
                  'edit the source and rerun.' % product,
             '#pragma once', '', '#include <stddef.h>', '#include <stdint.h>', '']

    def emit(ident, gz):
        lines.append('static const size_t k%sGzLen = %d;' % (ident, len(gz)))
        lines.append('static const uint8_t k%sGz[] = {' % ident)
        for i in range(0, len(gz), 16):
            chunk = gz[i:i + 16]
            lines.append('    ' + ' '.join('0x%02x,' % b for b in chunk))
        lines.append('};')
        lines.append('')

    raw = _read(os.path.join(ROOT, PAGE))
    shipped, stripped = shipped_page(product, raw, dicts)
    gz = gzip_bytes(shipped)
    lines.append('// %s: %d bytes, %d without comments, %d with the dictionaries, %d gzipped, sha256 %s' % (
        PAGE if own else '%s cut for the %s (%s)' % (PAGE, product, ', '.join(dicts)),
        len(raw), stripped, len(shipped), len(gz), hashlib.sha256(raw).hexdigest()[:16]))
    emit(prefix + 'IndexHtml', gz)

    # A checkout may hold the text with either line ending; the image holds one.
    shipped = _read(licence or os.path.join(ROOT, LICENCE)).replace(b'\r\n', b'\n')
    gz = gzip_bytes(shipped)
    lines.append('// %s: %d bytes, %d gzipped, sha256 %s' % (
        LICENCE if own else 'the licence text', len(shipped), len(gz), hashlib.sha256(shipped).hexdigest()[:16]))
    emit(prefix + 'LicenceTxt', gz)
    return '\n'.join(lines)


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true',
                    help='exit 1 if the committed header does not match its sources')
    ap.add_argument('--product', choices=sorted(PRODUCTS), default='standalone',
                    help='the product whose cut of the page is compiled (default: standalone)')
    ap.add_argument('--langs', help='the languages to carry, comma-separated (default: every one under web/lang)')
    ap.add_argument('--out', help='the header to write or check (default, standalone only: include/generated/web_assets.h)')
    ap.add_argument('--licence', help="the licence text to carry (default: the repository's LICENSE)")
    args = ap.parse_args(argv)
    own = PRODUCTS[args.product].out
    if not (args.out or own):
        ap.error('--product %s needs --out: its header belongs to the image that includes it' % args.product)
    out = os.path.abspath(args.out or own)
    name = os.path.relpath(out, ROOT).replace(os.sep, '/') if out.startswith(ROOT + os.sep) else out
    langs = [code for code in args.langs.split(',') if code] if args.langs else None

    try:
        text = render(args.product, langs, args.licence)
    except CommentSurvived as e:
        print('::error title=Comment left in the shipped page::' + str(e), file=sys.stderr)
        return 1
    except Refused as e:
        print('::error title=Page refused::' + str(e), file=sys.stderr)
        return 1
    except OSError as e:
        print('::error title=Page source not read::' + str(e), file=sys.stderr)
        return 1
    current = None
    if os.path.exists(out):
        with open(out, encoding='utf-8', newline='') as fh:
            current = fh.read()
    if current == text:
        if args.check:
            print('gen_web: %s up to date' % name)
        return 0
    if args.check:
        argued = args.product != 'standalone' or args.langs or args.out or args.licence
        print('::error title=Stale generated web assets::%s does not match web/. Run  python scripts/gen_web.py%s  '
              'and commit the result.' % (name, ' with the same arguments' if argued else ''), file=sys.stderr)
        return 1
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write(text)
    print('gen_web: wrote %s' % name)
    return 0


if __name__ == '__main__':
    sys.exit(main())
