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
REFERENCE = 'en'

PAGE = 'web/index.html'
LICENCE = 'LICENSE'


Product = collections.namedtuple('Product', 'prefix omits codes out', defaults=((), None, None))

PRODUCTS = {
    'standalone': Product('Web', out=OUT),
    'receiver': Product('TrikletWeb', omits=(
        'rc', 'entry', 'identify', 'monitor', 'osd', 'network', 'update'),
        codes=('model', 'maker', 'support', 'presence', 'kind')),
}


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
    pass


class Refused(Exception):
    pass


_MARKER = re.compile(rb'(?:@only[ \t]+(\w+)|@end)\Z')
_ALONE_AFTER = re.compile(rb'[ \t]*(?:\r?\n|\Z)')


def _line(raw, pos):
    return raw.count(b'\n', 0, pos) + 1


def _markers(raw):
    found = []

    def take(m, opener, closer, segment):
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
    line = raw.rfind(b'\n', 0, start) + 1
    after = _ALONE_AFTER.match(raw, end)
    if raw[line:start].strip(b' \t') == b'' and after:
        return line, after.end()
    return start, end


def cut_regions(raw, product):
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


PLURALS = {'zero', 'one', 'two', 'few', 'many', 'other'}
PLACEHOLDER = re.compile(r'\{(\w+)\}')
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
    return {a or b or c for a, b, c in PAGE_KEY.findall(page.decode('utf-8'))}


def check_page_keys(named, ref, named_by_any):
    return (['%s names %s, which %s.json lacks' % (PAGE, k, REFERENCE) for k in sorted(named - set(ref))]
            + ["%s.json holds %s, which no product's page names" % (REFERENCE, k) for k in sorted(set(ref) - named_by_any)])


def check_omitted(page, product):
    omits = PRODUCTS[product].omits
    if not omits:
        return []
    reads = re.findall(r'\bS\.(%s)\b' % '|'.join(omits), page.decode('utf-8'))
    return ["%s reads S.%s, which the %s's snapshot leaves out" % (PAGE, name, product) for name in sorted(set(reads))]


def load_dictionaries(langs=None):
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


def _embed_literal(page, token, value, what):
    if page.count(token) != 1:
        raise Refused('web/index.html holds %s %d times; the %s go in once' % (token.decode(), page.count(token), what))
    blob = json.dumps(value, ensure_ascii=False, separators=(',', ':'))
    return page.replace(token, blob.replace('</', '<\\/').encode('utf-8'))


def embed(page, dicts):
    return _embed_literal(page, TOKEN, dicts, 'dictionaries')


CODE_TABLES = (
    ('model', 'CameraModel', 'lib/Camera/CameraModel.h', 'kRows[]', 'lib/Camera/CameraProfile.cpp'),
    ('maker', 'CameraMaker', 'lib/Camera/CameraDriver.h', 'cameraMakerName', 'lib/Camera/CameraProfile.cpp'),
    ('support', 'CameraSupport', 'lib/Camera/CameraProfile.h', 'cameraSupportName', 'lib/Camera/CameraProfile.h'),
    ('presence', 'CameraPresence', 'lib/Camera/CameraSet.h', 'cameraPresenceName', 'lib/Camera/CameraSet.h'),
    ('kind', 'ControlKind', 'lib/Config/ConfigDocument.h', 'controlKindName', 'lib/Config/ConfigDocument.h'),
    ('c', 'Condition', 'lib/Diag/Diagnostics.h', 'conditionName', 'lib/Diag/Diagnostics.h'),
    ('state', 'CapabilityState', 'lib/Diag/Diagnostics.h', 'capabilityStateName', 'lib/Diag/Diagnostics.h'),
)
CODES_TOKEN = b'__CODES__'

_CPP_TOKEN = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|(?P<c>//[^\n]*|/\*.*?\*/)', re.S)
_CPP_NAME = r'"([^"\\\n]*)"'


def _cpp_code(src):
    return _CPP_TOKEN.sub(lambda m: ' ' if m.group('c') is not None else m.group(0), src)


def _braced(src, pos, where):
    if pos >= len(src) or src[pos] != '{':
        raise Refused('%s: no body where one was expected' % where)
    depth = 0
    i = pos
    while i < len(src):
        token = _CPP_TOKEN.match(src, i)
        if token:
            i = token.end()
            continue
        if src[i] == '{':
            depth += 1
        elif src[i] == '}':
            depth -= 1
            if depth == 0:
                return src[pos + 1:i], i + 1
        i += 1
    raise Refused('%s: a body is never closed' % where)


def enum_values(src, enum, where):
    m = re.search(r'\benum\s+class\s+%s\s*(?::\s*\w+\s*)?(?=\{)' % enum, src)
    if not m:
        raise Refused('%s defines no enum class %s' % (where, enum))
    body, _ = _braced(src, m.end(), where)
    values = {}
    value = 0
    for item in (i.strip() for i in body.split(',')):
        if not item:
            continue
        e = re.fullmatch(r'(\w+)(?:\s*=\s*(0[xX][0-9A-Fa-f]+|\d+))?', item)
        if not e:
            raise Refused('%s: %s holds "%s", which is not an enumerator' % (where, enum, item))
        if e.group(2):
            value = int(e.group(2), 0)
        values[e.group(1)] = value
        value += 1
    if not values:
        raise Refused('%s: %s has no enumerators' % (where, enum))
    return values


def _function_names(src, enum, function, where):
    m = re.search(r'\bconst\s+char\s*\*\s*%s\s*\(\s*%s\s+\w+\s*\)\s*(?=\{)' % (function, enum), src)
    if not m:
        raise Refused('%s defines no const char *%s(%s)' % (where, function, enum))
    body, _ = _braced(src, m.end(), where)
    s = re.match(r'\s*switch\s*\(\s*\w+\s*\)\s*(?=\{)', body)
    if not s:
        raise Refused('%s: %s does not open with a switch' % (where, function))
    cases, end = _braced(body, s.end(), where)
    after = re.fullmatch(r'\s*(?:return\s+%s\s*;\s*)?' % _CPP_NAME, body[end:])
    if not after:
        raise Refused('%s: %s does more after its switch than return a name' % (where, function))
    group = re.compile(r'\s*((?:case\s+%s::\w+\s*:\s*)+)(?:return\s+%s\s*;|break\s*;)' % (enum, _CPP_NAME))
    names = {}
    pos = 0
    while pos < len(cases.rstrip()):
        g = group.match(cases, pos)
        if not g:
            raise Refused('%s: %s has a case that is not a returned name: "%s"' % (
                where, function, cases[pos:].strip().split('\n')[0]))
        name = g.group(2) if g.group(2) is not None else after.group(1)
        if name is None:
            raise Refused('%s: %s breaks out of its switch and returns no name after it' % (where, function))
        for label in re.findall(r'::(\w+)', g.group(1)):
            if label in names:
                raise Refused('%s: %s names %s twice' % (where, function, label))
            names[label] = name
        pos = g.end()
    return names


def _row_names(src, enum, table, where):
    m = re.search(r'\b%s\s*=\s*(?=\{)' % re.escape(table), src)
    if not m:
        raise Refused('%s defines no table %s' % (where, table))
    body, _ = _braced(src, m.end(), where)
    names = {}
    for row in re.finditer(r'\{\s*%s::(\w+)\s*,[^{}"]*%s' % (enum, _CPP_NAME), body):
        if row.group(1) in names:
            raise Refused('%s: %s has two rows for %s' % (where, table, row.group(1)))
        names[row.group(1)] = row.group(2)
    return names


def code_table(enum, enum_src, namer, namer_src, where):
    values = enum_values(enum_src, enum, where[0])
    names = (_row_names if namer.endswith('[]') else _function_names)(namer_src, enum, namer, where[1])
    missing = sorted(set(values) - set(names), key=values.get)
    stray = sorted(set(names) - set(values))
    if missing or stray:
        raise Refused('%s: %s %s' % (where[1], namer, '; '.join(
            (['names no %s' % ', '.join(missing)] if missing else []) +
            (['names %s, which %s does not define' % (', '.join(stray), enum)] if stray else []))))
    by_value = {}
    for label, value in values.items():
        if value in by_value:
            raise Refused('%s: %s gives %s and %s the same value' % (where[0], enum, by_value[value], label))
        by_value[value] = label
    if sorted(by_value) != list(range(len(by_value))):
        raise Refused('%s: %s does not number its values 0 to %d' % (where[0], enum, len(by_value) - 1))
    return [names[by_value[v]] for v in range(len(by_value))]


def load_codes(root=ROOT, keys=None):
    sources = {}

    def source(path):
        if path not in sources:
            with open(os.path.join(root, path), encoding='utf-8') as fh:
                sources[path] = _cpp_code(fh.read())
        return sources[path]

    return {table: code_table(enum, source(enum_path), namer, source(namer_path), (enum_path, namer_path))
            for table, enum, enum_path, namer, namer_path in CODE_TABLES if keys is None or table in keys}


def embed_codes(page, codes):
    return _embed_literal(page, CODES_TOKEN, codes, 'code tables')


def gzip_bytes(raw):
    gz = zlib.compress(raw, 9, wbits=31)
    return gz[:4] + bytes(4) + gz[8:9] + bytes([255]) + gz[10:]


def shipped_page(product, raw, dicts, codes=None):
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
    mine = {lang: {k: v for k, v in d.items() if k in named} for lang, d in dicts.items()}
    if codes is None:
        codes = load_codes(keys=PRODUCTS[product].codes)
    return embed_codes(embed(stripped, mine), codes), len(stripped)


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
