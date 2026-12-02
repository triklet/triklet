#!/usr/bin/env python3
"""The target generator: every receiver of an ExpressLRS release, resolved into
triklet target files, with the reason for each one that cannot be; and the
project's own dedicated boards beside them, taken as they stand.

Standalone. It imports the project's target compiler (scripts/target_model.py) so
that a generated target is derived by exactly the rules a hand-written one is,
and it writes only into its own workspace -- never into the project's targets/,
include/ or platformio.ini. The workspace mirrors the project's layout, so the
compiler reads it unchanged:

    <workspace>/targets/upstream/elrs-<release>/ the whole receiver catalogue's manifest
    <workspace>/.cache/elrs-<release>/           its files, fetched from the pinned origins
    <workspace>/targets/<identity>.json          one target file per image
    <workspace>/targets/elrs_partitions_*.csv    the release's flash geometry
    <workspace>/targets/provenance/              what each header was derived from
    <workspace>/include/generated/               the target headers
    <workspace>/catalogue.json                   vendor -> product -> image, for a picker
    <workspace>/report.md                        what is buildable, what is not, and why
    <workspace>/images/<identity>/               what build made: firmware.bin (the app, for an update),
                                                 bootloader.bin, partitions.bin, boot_app0.bin and
                                                 parts.json (a USB flash), firmware.full.bin (from 0x0)
    <workspace>/manifest.json                    the built images, for the installation page

    python targetgen.py fetch    [--artifact <dir>/firmware.zip]
    python targetgen.py generate [--proposed] [--identity image|product]
    python targetgen.py compare                  # against the project's own targets
    python targetgen.py build <product or identity> ...
    python targetgen.py manifest                 # build writes it too

A generated target is BUILDABLE: the compiler resolved it with no judgement left
to a person. It is not SUPPORTED; that takes qualification on hardware, and
nothing here claims it.

The unit of a build is the resolved hardware. Two products share one image
exactly when, with each product's overlay applied to its layout, the generated
target header, the board, the clock and the flash geometry are identical.
"""
import argparse
import collections
import contextlib
import hashlib
import io
import json
import os
import re
import shutil
import subprocess
import sys
import zipfile

import reading

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_PROJECT = os.path.dirname(HERE)
DEFAULT_WORKSPACE = os.path.join(HERE, 'out')

# The S3's build definition, fetched beside the tag files the project pins
# (scripts/pin_elrs.py) although the project does not: a product on the S3
# then fails on the compiler's own finding, not on a missing file.
S3_BUILD_DEFINITION = 'src/targets/esp32s3-rx.ini'

# The drive level of an addressable indicator is extension data the ExpressLRS
# model does not carry. 48 of 255 is the level both benched
# targets use; a generated target takes it as a default, and says so.
INDICATOR_LEVEL = 48

CLASS_REASON = ('generated from the ExpressLRS %s product mapping %s; buildable, '
                'not qualified on hardware')

# A board the project describes itself -- a dedicated target, which
# never shipped with ExpressLRS -- is in no release's catalogue, so its target
# file is the project's own and is taken as it stands. Each is listed under this
# manufacturer, as a product of its own, and nothing is generated for it.
DEDICATED_KEY, DEDICATED_NAME = 'generic', 'Generic'

# The draft row for an antenna control, applied under --proposed, as the
# extension a target file may carry. The draft's other row, the ESP32-S3's BLE
# levels, has no extension and is applied to the compiler in memory
# (compiler_at).
PROPOSED_ANT_CTRL = {'action': 'low', 'reason': 'proposed, not adopted: the level upstream drives at start; '
                                                'the radio it feeds is already held in reset'}

# The two defines that name a target; every other one is a build input.
NAMING = ('CB_TARGET_NAME', 'CB_TARGET_DISPLAY_NAME')

# What a staged build compiles: the project's own product image, on this board
# with this target.
ENV_TEMPLATE = '''
[env:%(identity)s]
extends = env:rr2
board = %(board)s
custom_cb_target = %(identity)s
extra_scripts =
	${env:rr2.extra_scripts}
	pre:%(commit_script)s
	post:%(parts_script)s
'''
# The stage is a copy, not a checkout, so the project's pio_version.py finds no
# git there and names the commit "unknown". This runs after it and writes the
# commit the generator read from the project the stage was copied from.
COMMIT_SCRIPT = 'targetgen_commit.py'
COMMIT_SCRIPT_TEXT = '''"""WRITTEN by targetgen.py build -- DO NOT EDIT. The commit of the project this
stage was copied from, in place of the "unknown" a tree without git yields."""
import os
import sys

Import("env")  # noqa: F821  -- injected by PlatformIO

sys.path.insert(0, os.path.join(env.subst("$PROJECT_DIR"), "scripts"))  # noqa: F821
import build_commit  # noqa: E402

build_commit.write_if_changed(
    os.path.join(env.subst("$BUILD_DIR"), "cb_build", "build_commit.h"),  # noqa: F821
    build_commit.header_text(%r))
'''
STAGED = ('src', 'lib', 'platform', 'app', 'include', 'scripts', 'web')

# An image is a directory, as an ExpressLRS release's firmware is: the app
# (firmware.bin), which every update takes alone (ExpressLRS's web UI writes an
# upload from its first byte), and the parts the platform flashes beside it over
# USB (bootloader.bin, partitions.bin, boot_app0.bin), with where each goes in
# parts.json. And the whole flash the platform merges from them
# (firmware.factory.bin), as firmware.full.bin, for a jig or a recovery: its NVS
# is blank, so writing it is a factory reset. This runs after the platform's
# builder and records the parts it merges, so the generator takes the offsets
# from the platform rather than knowing them per chip.
PARTS_SCRIPT = 'targetgen_parts.py'
PARTS_SCRIPT_TEXT = '''"""WRITTEN by targetgen.py build -- DO NOT EDIT. The parts the platform merges
into firmware.factory.bin, and where each goes, as parts.json beside it."""
import json

Import("env")  # noqa: F821  -- injected by PlatformIO


def record(source, target, env):
    parts = [[env.subst(str(offset)), env.subst(path)] for offset, path in env.get("FLASH_EXTRA_IMAGES", [])]
    parts.append([env.subst("$ESP32_APP_OFFSET") or "0x10000", env.subst("$BUILD_DIR/${PROGNAME}.bin")])
    with open(env.subst("$BUILD_DIR/parts.json"), "w") as fh:
        json.dump(parts, fh)


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", record)  # noqa: F821
'''

# What a staged build appends to the staged compiler, so it reads overlays as
# `generate` does (reading.py, copied beside it as targetgen_reading.py).
STAGED_READING = '''

# ---- appended by targetgen.py build: the generator's reading of an overlay ----
import sys  # noqa: E402
import targetgen_reading  # noqa: E402
targetgen_reading.install(sys.modules[__name__])
'''


class NotBuildable(Exception):
    def __init__(self, *reasons):
        self.reasons = list(reasons)


def load_compiler(project):
    """The project's target compiler, imported from where the project keeps it."""
    scripts = os.path.join(project, 'scripts')
    if not os.path.isfile(os.path.join(scripts, 'target_model.py')):
        sys.exit('targetgen: no scripts/target_model.py under %s' % project)
    sys.path.insert(0, scripts)
    import target_model
    return target_model


@contextlib.contextmanager
def compiler_at(tm, workspace, proposed=False):
    """Aim the compiler at the workspace for the length of the block: it reads
    ROOT and TARGETS at call time. Every overlay is read by reading.py. Under
    --proposed, the ESP32-S3 takes the C3's BLE levels. All of it is in memory,
    and put back."""
    saved = tm.ROOT, tm.TARGETS, tm.BLE_TX_LEVELS
    tm.ROOT, tm.TARGETS = workspace, os.path.join(workspace, 'targets')
    if proposed:
        tm.BLE_TX_LEVELS = dict(tm.BLE_TX_LEVELS, esp32s3=tm.BLE_TX_LEVELS['esp32c3'])
    original = reading.install(tm)
    try:
        yield
    finally:
        tm.ROOT, tm.TARGETS, tm.BLE_TX_LEVELS = saved
        tm.resolve_upstream = original


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write(text)


def read_json(path):
    with open(path, encoding='utf-8') as fh:
        return json.load(fh)


def read_bytes(path):
    with open(path, 'rb') as fh:
        return fh.read()


def load_catalogue(workspace):
    """(the catalogue, {product: its row})."""
    catalogue = read_json(os.path.join(workspace, 'catalogue.json'))
    return catalogue, {p: row for v in catalogue['vendors'].values() for p, row in v['products'].items()}


def slug(text, limit):
    s = re.sub(r'[^a-z0-9]+', '_', text.lower()).strip('_')
    if not s or not s[0].isalpha():
        s = 'x' + s
    return s[:limit].rstrip('_')


# ---- fetch ----------------------------------------------------------------------

def rx_products(targets_json):
    """[(key, vendor name, entry)] for every receiver product, in catalogue order."""
    out = []
    for maker, group in targets_json.items():
        for kind, products in group.items():
            if kind.startswith('rx') and isinstance(products, dict):
                for key, entry in products.items():
                    out.append(('%s.%s.%s' % (maker, kind, key), group.get('name', maker), entry))
    return out


def vendored_rx_products(tm, vend):
    """rx_products of the targets.json in a vendored release (a tm.Upstream)."""
    return rx_products(json.loads(vend.read('artifact', tm.ARTIFACT_HARDWARE + 'targets.json')))


def write_upstream(tm, ws, head, entries):
    """A pinned release as the compiler reads one: each (path, bytes, origin) in the
    workspace's cache, and the manifest that hashes them. Returns the file count."""
    cache = os.path.join(ws, tm.CACHE_DIR % head['release'])
    shutil.rmtree(cache, ignore_errors=True)
    files = []
    for rel, data, origin in entries:
        path = os.path.join(cache, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as fh:
            fh.write(data)
        files.append(dict(path=rel, sha256=tm.sha256(data), **origin))
    manifest = dict(head, files=sorted(files, key=lambda f: f['path']))
    write(os.path.join(ws, tm.UPSTREAM_DIR % head['release'], 'MANIFEST.json'),
          json.dumps(manifest, indent=2) + '\n')
    return len(files)


def cmd_fetch(tm, a):
    """The whole receiver catalogue, from the origins the project's own pin names:
    its tag at the pinned commit and its artifact, held to the pinned hash."""
    import pin_elrs   # the project's own pin: the tag files it takes

    pin = tm.upstream(a.release).manifest
    if a.artifact:
        with open(a.artifact, 'rb') as fh:
            blob = fh.read()
    else:
        blob = tm.download(pin['artifact']['url'])
    if tm.sha256(blob) != pin['artifact']['sha256']:
        sys.exit('targetgen: %s is not the pinned %s %s (sha256 %s)'
                 % (a.artifact or pin['artifact']['url'], a.release,
                    pin['artifact']['name'], pin['artifact']['sha256'][:12]))
    zf = zipfile.ZipFile(io.BytesIO(blob))
    members = set(zf.namelist())

    entries = []
    for path in pin_elrs.TAG_FILES + (S3_BUILD_DEFINITION,):
        entries.append(('tag/' + path, tm.download(pin['tag']['raw'] + path),
                        dict(source='tag', origin=path)))

    targets_name = tm.ARTIFACT_HARDWARE + 'targets.json'
    names = {targets_name}
    names |= {n for n in members
              if n.startswith(tm.ARTIFACT_HARDWARE + 'RX/') and n.endswith('.json')}
    for _, _, entry in rx_products(json.loads(zf.read(targets_name))):
        partitions = tm.ARTIFACT_PARTITIONS % entry['firmware']
        if partitions in members:
            names.add(partitions)
    for name in sorted(names):
        entries.append(('artifact/' + name, zf.read(name), dict(source='artifact', origin=name)))

    head = {k: v for k, v in pin.items() if k != 'files'}
    head['//'] = ('Written by targetgen.py fetch -- DO NOT EDIT. The whole receiver catalogue '
                  'of the pinned release; every file is verified on every run.')
    count = write_upstream(tm, a.workspace, head, entries)
    print('targetgen: fetched %d files of ExpressLRS %s (%s) into %s'
          % (count, a.release, pin['commit'][:8], a.workspace))
    return 0


# ---- generate -------------------------------------------------------------------

def partition_csv(tm, blob):
    """An ESP-IDF partition CSV for a release partitions.bin, in the compiler's names."""
    types = {v: k for k, v in tm._TYPES.items()}
    subtypes = {('app', 0x00): 'factory', ('app', 0x10): 'ota_0', ('app', 0x11): 'ota_1',
                ('data', 0x00): 'ota', ('data', 0x01): 'phy', ('data', 0x02): 'nvs',
                ('data', 0x03): 'coredump', ('data', 0x82): 'spiffs'}
    lines = ['# GENERATED by targetgen.py from the release partitions.bin -- DO NOT EDIT.',
             '# Name, Type, SubType, Offset, Size']
    for name, kind, subtype, offset, size in tm.parse_partition_bin(blob):
        try:
            k = types[kind]
            lines.append('%s, %s, %s, 0x%X, 0x%X,' % (name, k, subtypes[(k, subtype)], offset, size))
        except KeyError:
            raise tm.TargetError('partition %s has a type or subtype the compiler does not map '
                                 '(%d/0x%02X)' % (name, kind, subtype))
    return '\n'.join(lines) + '\n'


def geometry_table(tm, vend, firmware, written):
    """The name of the release's partition table for a firmware family, as a CSV
    in the workspace's targets/, where the compiler reads it. Written once."""
    blob = vend.read('artifact', tm.ARTIFACT_PARTITIONS % firmware)
    table = 'elrs_partitions_%s.csv' % tm.sha256(blob)[:8]
    if table not in written:
        write(os.path.join(tm.TARGETS, table), partition_csv(tm, blob))
        written.add(table)
    return table


def product_spec(tm, vend, product, entry, table, proposed):
    """The target file for one product, yet unnamed: its mapping, the release
    geometry, and the extension data a build cannot go without."""
    merged = json.loads(vend.read('artifact', tm.ARTIFACT_HARDWARE
                                  + tm.layout_path(product, entry['layout_file'])))
    merged.update(reading.read_overlay(entry.get('overlay') or {}))
    extensions = {}
    if merged.get('led_rgb') is not None:
        extensions['indicator_level'] = INDICATOR_LEVEL
    if proposed and 'ant_ctrl' in merged:
        extensions['quiesce_overrides'] = {'ant_ctrl': PROPOSED_ANT_CTRL}
    release = vend.manifest['release']
    return {
        '//': 'GENERATED by targetgen.py -- DO NOT EDIT. Buildable, not supported.',
        'identity': 'probe',
        'display_name': 'probe',
        'class': 'elrs-derived',
        'class_reason': CLASS_REASON % (release, product),
        'upstream': {'release': release, 'product': product},
        'geometry': {'table': table, 'elrs_compatible': True},
        'extensions': extensions,
    }


def _digest(tm, doc):
    return tm.sha256(json.dumps(doc, sort_keys=True).encode())


def _built_for(t):
    """The three facts PlatformIO takes from the target rather than from the header."""
    return {'board': t.board, 'f_cpu': t.f_cpu, 'geometry': t.geometry and t.geometry['rows']}


def image_key(tm, t):
    """What the build consumes of a target, as a digest: every value the header
    defines but the two that name it, and the facts PlatformIO takes."""
    naming = tuple('#define %s ' % n for n in NAMING)
    defines = [line for line in tm.render_header(t).splitlines()
               if line.startswith('#define ') and not line.startswith(naming)]
    return _digest(tm, dict(_built_for(t), defines=defines))


def name_key(tm, t):
    """What an image's name is derived from, as a digest: the hardware, not the
    header. The layout fields the compiler read, after the overlay, and the
    facts the image is built for. A header value the compiler derives from these
    can be added without renaming every image, as ExpressLRS keeps a target's
    name across its own releases (devWIFI.cpp matches the name, nothing else)."""
    return _digest(tm, dict(_built_for(t), hardware=t.inputs, mcu=t.mcu, firmware=t.elrs_name,
                            extensions=t.extensions))


def ascii_name(text):
    s = re.sub(r'["\\]', '', text.encode('ascii', 'ignore').decode()).strip()
    return s or 'ExpressLRS receiver'


def resolve_product(tm, vend, product, entry, tables, proposed):
    """(target, its unnamed target file) for a buildable product; NotBuildable,
    with the reasons, for any other."""
    mcu = entry['platform'].replace('-', '')
    if mcu not in tm.PLATFORMS:
        raise NotBuildable('platform %s has no triklet platform semantics' % entry['platform'])
    if not tm.PLATFORMS[mcu]['ble']:
        raise NotBuildable('the %s carries no BLE' % mcu)
    if 'layout_file' not in entry:
        raise NotBuildable('the product mapping names no hardware layout')
    try:
        spec = product_spec(tm, vend, product, entry,
                            geometry_table(tm, vend, entry['firmware'], tables), proposed)
    except tm.TargetError as exc:
        raise NotBuildable(str(exc))
    return compile_or_refuse(tm, 'probe', spec, vend), spec


def compile_or_refuse(tm, name, spec, vend):
    """The target of a buildable target file; NotBuildable, with the compiler's
    reasons less the file it names, for any other."""
    try:
        t = tm.compile_target(name, spec, vend)
    except tm.TargetError as exc:
        raise NotBuildable(re.sub(r'^targets/%s\.json: ' % re.escape(name), '', str(exc)))
    refuse_unbuildable(tm, t)
    return t


def refuse_unbuildable(tm, t):
    """NotBuildable, with the reasons, for a resolved target no image is made of."""
    if t.ineligible:
        raise NotBuildable(*t.ineligible)
    # Upstream's loader holds an unset pin as -1 (hardware.cpp), and an overlay
    # writes -1 to take a pin away. The compiler reads the -1 as a GPIO, which
    # is its finding to fix; until it does, such a product is refused here
    # rather than built with a pin that does not exist -- all but the one case
    # reading.py reads as upstream does, which never reaches this check.
    unset = sorted(k for k in tm.CONSUMED | tm.QUIESCE_FIELDS
                   if isinstance(t.hw.get(k), int) and not isinstance(t.hw[k], bool) and t.hw[k] < 0)
    if unset:
        raise NotBuildable('the product sets %s to -1, the unset pin of upstream, and the compiler reads it '
                           'as a GPIO (a compiler finding, not a property of the board)' % ', '.join(unset))


def dedicated_targets(tm, project):
    """{identity: target file} for every dedicated target in the project's
    targets/, in name order."""
    specs = tm.read_target_files(os.path.join(project, 'targets'))
    return {name: spec for name, spec in specs.items() if spec.get('class') == 'dedicated'}


def resolve_dedicated(tm, vend, release, project, identity, spec, tdir):
    """The target of one of the project's dedicated targets, its files copied into
    the workspace's targets/ for the compiler and a build to read; NotBuildable,
    with the reasons and nothing left behind, for any other."""
    described = (spec.get('upstream') or {}).get('release')
    if described != release:
        raise NotBuildable('described against ExpressLRS %s, not %s' % (described, release))
    # The compiler reads the partition table from the workspace; the target file
    # follows once the target is buildable.
    table = (spec.get('geometry') or {}).get('table')
    copied = table and shutil.copy2(os.path.join(project, 'targets', table), tdir)
    try:
        t = compile_or_refuse(tm, identity, spec, vend)
    except NotBuildable:
        if copied:
            os.remove(copied)
        raise
    shutil.copy2(os.path.join(project, 'targets', identity + '.json'), tdir)
    return t


def name_images(groups, digests):
    """{key: (identity, display_name)}. An image is named for the layout its
    products share, or for its one product; a name two images would share takes
    four digits of the image's name digest (name_key), so it moves neither when
    the catalogue does nor when the compiler adds a derived value."""
    base = {}
    for key, members in groups.items():
        layouts = sorted({e['layout_file'][:-5] for _, e, _ in members})
        if len(members) == 1:
            product, entry, _ = members[0]
            base[key] = (slug(product.split('.', 1)[0] + '_' + product.rsplit('.', 1)[1], 31),
                         ascii_name(entry['product_name']))
        elif len(layouts) == 1:
            base[key] = (slug(layouts[0], 31), ascii_name(layouts[0]))
        else:
            # Several layouts that resolve alike: the words their names share,
            # or the firmware family when they share none.
            common = os.path.commonprefix(layouts).rpartition(' ')[0].strip()
            shared = common if len(common) >= 4 else members[0][1]['firmware']
            base[key] = (slug(shared, 31), ascii_name(shared))
    counts = collections.Counter(i for i, _ in base.values())
    named, used = {}, set()
    for key in sorted(groups):
        identity, display = base[key]
        if counts[identity] > 1:
            identity = '%s_%s' % (slug(identity, 26), digests[key][:4])
            display = '%s #%s' % (display, digests[key][:4])
        if identity in used:
            raise SystemExit('targetgen: two images resolve to the identity %s' % identity)
        used.add(identity)
        named[key] = (identity, display)
    return named


def emit_image(tm, ws, identity, t, display, digest, name_digest, layouts, products):
    """Writes an image's header and provenance; returns its catalogue record."""
    header = tm.render_header(t)
    write(os.path.join(ws, 'include', 'generated', 'target_%s.h' % identity), header)
    write(os.path.join(ws, 'targets', 'provenance', identity + '.json'), tm.render_provenance(t, header))
    return dict(facts(t), display_name=display, digest=digest[:12], name_digest=name_digest[:12],
                layouts=layouts, products=products)


def facts(t):
    led = 'none'
    if t.indicator:
        led = '%s GPIO%d' % (t.indicator['kind'], t.indicator['pin'])
    return {'mcu': t.mcu, 'board': t.board, 'firmware': t.elrs_name,
            'uart': 'RX %d / TX %d' % (t.serial['serial_rx'][0], t.serial['serial_tx'][0]),
            'button': 'GPIO%d' % t.local_input['pin'], 'indicator': led,
            'quiesce': ' '.join('%d%s' % (q['pin'], 'H' if q['level'] else 'L') for q in t.quiesce)}


def cmd_generate(tm, a):
    with compiler_at(tm, a.workspace, a.proposed):
        return generate(tm, a)


def generate(tm, a):
    ws = a.workspace
    vend = tm.Upstream(a.release, root=ws)
    products = vendored_rx_products(tm, vend)

    # Everything this command owns in the workspace is rewritten, so a target
    # the catalogue no longer yields does not linger.
    tdir = os.path.join(ws, 'targets')
    for f in os.listdir(tdir):
        if f.endswith(('.json', '.csv')):
            os.remove(os.path.join(tdir, f))
    for d in (os.path.join(tdir, 'provenance'), os.path.join(ws, 'include', 'generated')):
        shutil.rmtree(d, ignore_errors=True)

    # A group is the products of one image: [(product, entry, unnamed target file)].
    tables, groups, digests, why = set(), {}, {}, {}
    for product, _, entry in products:
        try:
            t, spec = resolve_product(tm, vend, product, entry, tables, a.proposed)
        except NotBuildable as exc:
            why[product] = exc.reasons
            continue
        key = image_key(tm, t) if a.identity == 'image' else hashlib.sha256(product.encode()).hexdigest()
        groups.setdefault(key, []).append((product, entry, spec))
        nk = name_key(tm, t)
        if digests.setdefault(key, nk) != nk:
            raise SystemExit('targetgen: %s builds the image of %s from other hardware'
                             % (product, groups[key][0][0]))

    named = name_images(groups, digests)
    images, where = {}, {}
    for key in sorted(groups, key=lambda k: named[k][0]):
        identity, display = named[key]
        members = groups[key]
        spec = dict(members[0][2], identity=identity, display_name=display)
        write(os.path.join(tdir, identity + '.json'), json.dumps(spec, indent=4) + '\n')
        t = tm.compile_target(identity, spec, vend)
        images[identity] = emit_image(tm, ws, identity, t, display, key, digests[key],
                                      sorted({e['layout_file'] for _, e, _ in members}),
                                      [p for p, _, _ in members])
        for p, _, _ in members:
            where[p] = identity

    # Every product's catalogue row: [(product, vendor key, vendor name, row)].
    rows = [(product, product.split('.')[0], maker,
             {'product_name': entry['product_name'], 'kind': product.split('.')[1],
              'platform': entry['platform']})
            for product, maker, entry in products]

    # The project's own boards: one image each, under its own identity.
    own = dedicated_targets(tm, a.project)
    if own and any(key == DEDICATED_KEY for _, key, _, _ in rows):
        raise SystemExit("targetgen: ExpressLRS %s has a vendor %r, the key of the project's own boards"
                         % (a.release, DEDICATED_KEY))
    for identity, spec in own.items():
        product = '%s.dedicated.%s' % (DEDICATED_KEY, identity)
        if identity in images:
            raise SystemExit('targetgen: the project target %s has the identity of a generated image'
                             % identity)
        rows.append((product, DEDICATED_KEY, DEDICATED_NAME,
                     {'product_name': spec.get('display_name') or identity, 'kind': 'dedicated',
                      'platform': (spec.get('upstream') or {}).get('platform')}))
        try:
            t = resolve_dedicated(tm, vend, a.release, a.project, identity, spec, tdir)
        except NotBuildable as exc:
            why[product] = exc.reasons
            continue
        images[identity] = emit_image(tm, ws, identity, t, t.display_name, image_key(tm, t),
                                      name_key(tm, t), [os.path.basename(t.layout)], [product])
        where[product] = identity
    write(os.path.join(ws, 'include', 'generated', 'target.h'), tm.render_selection(images))

    rules = 'the proposed rules (ant_ctrl low; ESP32-S3 BLE levels)' if a.proposed \
        else "the project compiler's rules as they stand"
    catalogue = {'//': 'GENERATED by targetgen.py -- DO NOT EDIT. vendor -> product -> image.',
                 'release': a.release, 'commit': vend.manifest['commit'],
                 'rules': rules, 'identity': a.identity, 'images': images, 'vendors': {}}
    for product, key, name, row in rows:
        row['image'] = where.get(product)
        if product in why:
            row['not_buildable'] = why[product]
        catalogue['vendors'].setdefault(key, {'name': name, 'products': {}})['products'][product] = row
    write(os.path.join(ws, 'catalogue.json'), json.dumps(catalogue, indent=2) + '\n')
    write(os.path.join(ws, 'report.md'), render_report(a, vend, rules, rows, images, why, len(own)))

    print("targetgen: %d receiver products in ExpressLRS %s and %d board(s) of the project's own; "
          '%d buildable as %d images; %d not'
          % (len(products), a.release, len(own), len(where), len(images), len(why)))
    print('targetgen: under %s' % rules)
    print('targetgen: wrote %s' % os.path.join(ws, 'report.md'))
    return 0


def render_report(a, vend, rules, rows, images, why, own):
    built = sum(len(i['products']) for i in images.values())
    L = ['# Generated targets, ExpressLRS %s' % a.release, '',
         'Commit `%s`. Rules: %s. Identity: one per %s.' % (vend.manifest['commit'][:12], rules, a.identity),
         '', 'Reading: %s.' % reading.NOTE, '',
         'Every image below is **buildable**, not supported: support is the hardware',
         'qualification, and no row here claims it.', '',
         '| | Count |', '| --- | --- |',
         '| Receiver products in the release | %d |' % (len(rows) - own),
         "| The project's own boards (%s) | %d |" % (DEDICATED_NAME, own),
         '| Buildable products | %d |' % built,
         '| Images | %d |' % len(images),
         '| Products not buildable | %d |' % len(why), '',
         '## Images', '',
         '| Identity | MCU | Layout | Products | FC UART | Button | Indicator | Quiescence (pin, level) |',
         '| --- | --- | --- | --- | --- | --- | --- | --- |']
    for identity, i in images.items():
        L.append('| `%s` | %s | %s | %d | %s | %s | %s | %s |' % (
            identity, i['mcu'], ', '.join(x[:-5] for x in i['layouts']), len(i['products']),
            i['uart'], i['button'], i['indicator'], i['quiesce'] or 'none'))
    L += ['', '## Products per image', '']
    names = {p: row['product_name'] for p, _, _, row in rows}
    for identity, i in images.items():
        L.append('- `%s`: %s' % (identity, '; '.join(names[p] for p in i['products'])))
    L += ['', '## Not buildable, by reason', '']
    by = {}
    for product, reasons in why.items():
        by.setdefault(' / '.join(reasons), []).append(names[product])
    for reason, who in sorted(by.items(), key=lambda kv: -len(kv[1])):
        L += ['- **%d**: %s' % (len(who), reason), '  - ' + '; '.join(who)]
    return '\n'.join(L) + '\n'


# ---- compare --------------------------------------------------------------------

def build_inputs(root, name):
    """({what a build takes of a target: its value}, the divergences the target
    declares), read from the generated header and its provenance under root."""
    out = {}
    with open(os.path.join(root, 'include', 'generated', 'target_%s.h' % name), encoding='utf-8') as fh:
        for line in fh:
            m = re.match(r'#define (\w+)\s*(.*)', line)
            if m and m.group(1) not in NAMING:
                out[m.group(1)] = m.group(2)
    p = read_json(os.path.join(root, 'targets', 'provenance', name + '.json'))
    out['board'] = p['platform']['board']
    out['f_cpu'] = p['platform']['f_cpu']
    out['app slot'] = str(p['geometry'].get('app_slot'))
    out['geometry source'] = str((p['geometry'].get('source') or {}).get('sha256'))
    return out, p['platform'].get('divergences') or {}


def cmd_compare(tm, a):
    """Each of the project's own product-mapped targets against the image the
    generator made for the same product. The header is the whole of per-board
    knowledge, so equal defines, board, clock and geometry are an equal build."""
    catalogue, where = load_catalogue(a.workspace)
    pdir = os.path.join(a.project, 'targets')
    failed = seen = 0
    for f in sorted(os.listdir(pdir)):
        if not f.endswith('.json'):
            continue
        name, product = f[:-5], (read_json(os.path.join(pdir, f)).get('upstream') or {}).get('product')
        if not product:
            print('%-20s no product mapping (a hand-described board): not in the catalogue' % name)
            continue
        seen += 1
        row = where.get(product)
        if row is None or not row['image']:
            failed += 1
            print('%-20s %s: NOT GENERATED -- %s' % (name, product, row and row.get('not_buildable')))
            continue
        ours, declared = build_inputs(a.project, name)
        theirs, _ = build_inputs(a.workspace, row['image'])
        diffs = [k for k in list(ours) + [k for k in theirs if k not in ours]
                 if ours.get(k) != theirs.get(k)]
        unexplained = [k for k in diffs if k not in declared]
        print('%-20s %s -> image %s (%d products): %s' % (
            name, product, row['image'], len(catalogue['images'][row['image']]['products']),
            'SAME BUILD INPUTS' if not diffs else
            'same but for the target file\'s own divergence' if not unexplained else 'DIFFERS'))
        for k in diffs:
            note = ' (the project target declares it: %s)' % declared[k]['reason'] if k in declared else ''
            print('    %-28s project %s | generated %s%s' % (k, ours.get(k), theirs.get(k), note))
        failed += bool(unexplained)
    if not seen:
        print('targetgen: the project has no product-mapped target to compare')
    return 1 if failed else 0


# ---- build ----------------------------------------------------------------------

def project_files(project):
    """The project's files under the staged directories, as relative paths. In a git
    checkout, only the tracked ones, so a developer's untracked bench images and
    logs stay out of the build; in a tree without git (a source archive or a ZIP
    download), every file, since nothing there is untracked."""
    if os.path.exists(os.path.join(project, '.git')):
        return subprocess.run(('git', '-C', project, 'ls-files', '-z', '--') + STAGED,
                              check=True, capture_output=True).stdout.decode().split('\0')
    found = []
    for top in STAGED:
        for dirpath, _, names in os.walk(os.path.join(project, top)):
            found += [os.path.relpath(os.path.join(dirpath, n), project).replace(os.sep, '/') for n in names]
    return found


def sync_stage(project, stage):
    """The project's tracked sources and build scripts, mirrored into the stage: what
    changed is copied, what the project no longer tracks is removed. The
    project's generated target headers stay behind; the stage makes its own.
    Returns the file count."""
    def staged(relpath):
        return not relpath.startswith('include/generated/target') and '__pycache__' not in relpath

    keep = {p for p in project_files(project) if p and staged(p)}
    for relpath in keep:
        src, dst = os.path.join(project, relpath), os.path.join(stage, relpath)
        if os.path.isfile(dst) and os.path.getmtime(dst) == os.path.getmtime(src) \
                and os.path.getsize(dst) == os.path.getsize(src):
            continue
        os.makedirs(os.path.dirname(dst), exist_ok=True)
        shutil.copy2(src, dst)
    for top in STAGED:
        for dirpath, _, names in os.walk(os.path.join(stage, top)):
            for n in names:
                p = os.path.relpath(os.path.join(dirpath, n), stage).replace(os.sep, '/')
                if p not in keep and staged(p):
                    os.remove(os.path.join(stage, p))
    return len(keep)


def project_commit(project):
    """What the project's own build would name: the short hash, '+' if dirty."""
    sys.path.insert(0, os.path.join(project, 'scripts'))
    import build_commit
    return build_commit.commit_string(project)


def stage_reading(stage):
    """The staged compiler reads overlays as `generate` did: reading.py beside it,
    installed by lines appended to the staged copy. The copy then differs from the
    project's in size, so the next sync replaces it and this appends again."""
    scripts = os.path.join(stage, 'scripts')
    shutil.copy2(os.path.join(HERE, 'reading.py'), os.path.join(scripts, 'targetgen_reading.py'))
    with open(os.path.join(scripts, 'target_model.py'), 'a', encoding='utf-8', newline='\n') as fh:
        fh.write(STAGED_READING)


def flash_problem(tm, flash, parts, table_rows):
    """Why flash is not the parts laid at their offsets over the target's
    partition table, with the app in one slot of it, or None. parts: (offset,
    name, bytes) in flash order, the app (firmware.bin) last."""
    laid = bytearray(b'\xff' * max(offset + len(blob) for offset, _, blob in parts))
    for offset, _, blob in parts:
        laid[offset:offset + len(blob)] = blob
    if bytes(laid) != flash:
        return 'it is not its parts laid at their offsets'
    table = [blob for _, name, blob in parts if name == 'partitions.bin']
    if not table or not tm.same_geometry(table_rows, tm.parse_partition_bin(table[0])):
        return "its partition table is not the target's"
    offset, name, app = parts[-1]
    if name != 'firmware.bin' or offset != min(r[3] for r in table_rows if r[1] == 'app'):
        return "the app is not at the table's first app slot"
    import check_slot   # the project's own reading of a table's application slots
    findings = check_slot.check_table(table_rows)
    if findings:
        return 'its partition table: ' + '; '.join(findings)
    slot = min(r[4] for r in table_rows if r[1] == 'app')
    if len(app) > slot:
        return 'the app is %d bytes, over its %d-byte slot' % (len(app), slot)
    return None


def build_image(tm, stage, identity, elrs_name, jobs, images, table_rows):
    """(exit code, what to say) for one PlatformIO build of a staged target. A
    built image is copied out only if it names itself, once, and names its
    hardware's ExpressLRS target, `elrs_name`, once as that project's updater
    reads it, or none where `elrs_name` is None, and only with
    the whole flash the platform merged from exactly its parts, over the
    target's partition table."""
    import check_marker   # the project's own reading of an image's ExpressLRS names
    log = os.path.join(images, identity + '.log')
    with open(log, 'w', encoding='utf-8') as fh:
        rc = subprocess.run(('pio', 'run', '-d', stage, '-e', identity, '-j', str(jobs)),
                            stdout=fh, stderr=subprocess.STDOUT).returncode
    if rc:
        return rc, 'exit %d, see %s' % (rc, log)
    build = os.path.join(stage, '.pio', 'build', identity)
    binary = os.path.join(build, 'firmware.bin')
    with open(binary, 'rb') as fh:
        data = fh.read()
    found = [n.decode() for _, n in tm.names_behind(tm.MARKER_MAGIC, data)]
    if found != [identity]:
        return 1, 'the image names %r behind the target marker, expected one %r' % (found, identity)
    problem = check_marker.elrs_problem(data, elrs_name)
    if problem:
        return 1, 'the image ' + problem
    merged = os.path.join(build, 'firmware.factory.bin')
    listing = os.path.join(build, 'parts.json')
    if not (os.path.exists(merged) and os.path.exists(listing)):
        return 1, 'the platform merged no whole flash (firmware.factory.bin, parts.json)'
    parts = [(int(offset, 0), os.path.basename(path), read_bytes(path)) for offset, path in read_json(listing)]
    flash = read_bytes(merged)
    problem = flash_problem(tm, flash, parts, table_rows)
    if problem:
        return 1, 'firmware.factory.bin: ' + problem
    out = os.path.join(images, identity)
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    for _, name, blob in parts:
        with open(os.path.join(out, name), 'wb') as fh:
            fh.write(blob)
    shutil.copy2(merged, os.path.join(out, 'firmware.full.bin'))
    write(os.path.join(out, 'parts.json'),
          json.dumps([{'file': name, 'offset': '0x%X' % offset} for offset, name, _ in parts], indent=1) + '\n')
    return 0, '%d bytes (whole flash %d), marker %s, sha256 %s' % (len(data), len(flash), identity,
                                                                   tm.sha256(data)[:16])


def manifest(tm, ws):
    """The installation page's image list: every image built into <ws>/images,
    with its SHA-256 and the products behind it, each with its manufacturer and
    the device name an ExpressLRS receiver configured as that product reports
    (its lua_name). `file` is the app, which every update takes; `parts` is what
    a USB flash writes, each at its offset; `full` is the whole flash from 0x0."""
    catalogue, products = load_catalogue(ws)
    vend = tm.Upstream(catalogue['release'], root=ws)
    lua = {key: entry.get('lua_name') for key, _, entry in vendored_rx_products(tm, vend)}
    makers = {p: v['name'] for v in catalogue['vendors'].values() for p in v['products']}

    def described(name, rel):
        data = read_bytes(os.path.join(ws, 'images', name, rel))
        return {'file': 'images/%s/%s' % (name, rel), 'size': len(data), 'sha256': tm.sha256(data)}

    images = []
    for name, image in sorted(catalogue['images'].items()):
        listing = os.path.join(ws, 'images', name, 'parts.json')
        if not os.path.exists(listing):
            continue
        entry = dict(described(name, 'firmware.bin'), name=name, mcu=image['mcu'])
        entry['products'] = [{'id': pid, 'manufacturer': makers[pid],
                              'product_name': products[pid]['product_name'], 'device_name': lua.get(pid)}
                             for pid in image['products']]
        # Hardware ExpressLRS names can be first installed through the FC, over
        # ExpressLRS's resident stub. A board with no ExpressLRS hardware name never
        # carried ExpressLRS, so it has no stub and is first installed by USB;
        # every later update goes through the FC.
        entry['first_install'] = 'passthrough' if image['firmware'] else 'usb'
        entry['parts'] = [dict(described(name, p['file']), offset=p['offset']) for p in read_json(listing)]
        entry['full'] = described(name, 'firmware.full.bin')
        images.append(entry)
    return {'//': 'GENERATED by targetgen.py -- DO NOT EDIT. The built images, for the installation page.',
            'release': catalogue['release'], 'commit': catalogue['commit'], 'images': images}


def write_manifest(tm, ws):
    m = manifest(tm, ws)
    write(os.path.join(ws, 'manifest.json'), json.dumps(m, indent=1) + '\n')
    print('targetgen: manifest.json lists %d built image(s)' % len(m['images']))


def cmd_manifest(tm, a):
    write_manifest(tm, a.workspace)
    return 0


def stage_ini(ini, identities, envs):
    """The project's platformio.ini with the generator's envs appended. A project
    env that has the name of an image being built -- one of the project's own
    boards, built under its own identity -- is renamed in the stage, so the image
    is the generator's template build, the route the distributed files take."""
    if identities:
        ini = re.sub(r'^\[env:(%s)\]' % '|'.join(map(re.escape, identities)),
                     r'[env:\1_project]', ini, flags=re.M)
    return ini + '\n; ---- appended by targetgen.py build ----\n' + envs


def cmd_build(tm, a):
    """Build generated targets from a staged copy of the project, so the project
    tree is never written. The stage is the project's sources and build scripts with the
    workspace's targets in place of its own."""
    ws = a.workspace
    catalogue, where = load_catalogue(ws)
    identities = []
    for want in a.targets:
        identity = want if want in catalogue['images'] else (where.get(want) or {}).get('image')
        if not identity:
            sys.exit('targetgen: %s is neither a generated image nor a buildable product' % want)
        if identity not in identities:
            identities.append(identity)

    stage = os.path.join(ws, 'stage')
    count = sync_stage(a.project, stage)
    stage_reading(stage)

    # The stage's targets/ is the workspace's pinned release and only the
    # targets being built. The staged compiler is the project's as it stands: a
    # target file carries its own draft antenna row, but an ESP32-S3 target
    # generated under --proposed does not compile here.
    sdir = os.path.join(stage, 'targets')
    shutil.rmtree(sdir, ignore_errors=True)
    shutil.copytree(os.path.join(ws, 'targets', 'upstream'), os.path.join(sdir, 'upstream'))
    cache = os.path.join(stage, '.cache')
    shutil.rmtree(cache, ignore_errors=True)
    shutil.copytree(os.path.join(ws, '.cache'), cache)
    envs = ''
    tables = {}
    for identity in identities:
        target = os.path.join(ws, 'targets', identity + '.json')
        table = os.path.join(ws, 'targets', read_json(target)['geometry']['table'])
        shutil.copy2(target, sdir)
        shutil.copy2(table, sdir)
        tables[identity] = tm.parse_partition_csv(table)
        envs += ENV_TEMPLATE % {'identity': identity, 'board': catalogue['images'][identity]['board'],
                                'commit_script': COMMIT_SCRIPT, 'parts_script': PARTS_SCRIPT}
    commit = project_commit(a.project)
    write(os.path.join(stage, COMMIT_SCRIPT), COMMIT_SCRIPT_TEXT % commit)
    write(os.path.join(stage, PARTS_SCRIPT), PARTS_SCRIPT_TEXT)
    with open(os.path.join(a.project, 'platformio.ini'), encoding='utf-8') as fh:
        ini = fh.read()
    write(os.path.join(stage, 'platformio.ini'), stage_ini(ini, identities, envs))
    print('targetgen: staged %d project files at commit %s and %d target(s) in %s'
          % (count, commit, len(identities), stage))
    if a.stage_only:
        return 0

    images = os.path.join(ws, 'images')
    os.makedirs(images, exist_ok=True)
    results = []
    for identity in identities:
        print('targetgen: building %s' % identity, flush=True)
        results.append((identity,) + build_image(tm, stage, identity, catalogue['images'][identity]['firmware'],
                                                 a.jobs, images, tables[identity]))
    for identity, rc, note in results:
        print('targetgen: %-32s %s  %s' % (identity, 'BUILT ' if rc == 0 else 'FAILED', note))
    write_manifest(tm, ws)
    return 1 if any(rc for _, rc, _ in results) else 0


def workspace_problem(workspace, project):
    """Why the workspace cannot be one, or None. The commands rewrite what they own
    in it, so a workspace that holds the project, or any git checkout, would lose
    tracked files: an unset --workspace "$CB_GEN" names the current directory."""
    ws, proj = os.path.normcase(workspace), os.path.normcase(project)
    if proj == ws or proj.startswith(ws.rstrip(os.sep) + os.sep):
        return 'the workspace %s holds the project; name a directory of its own' % workspace
    if os.path.exists(os.path.join(workspace, '.git')):
        return 'the workspace %s is a git checkout; name a directory of its own' % workspace
    return None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--project', default=DEFAULT_PROJECT, help='the triklet checkout')
    ap.add_argument('--workspace', default=DEFAULT_WORKSPACE,
                    help='where everything is written (a short path if you will build on Windows)')
    ap.add_argument('--release', default=None, help="default: the project compiler's release")
    sub = ap.add_subparsers(dest='cmd', required=True)
    f = sub.add_parser('fetch', help="fetch the whole receiver catalogue of the project's pinned release")
    f.add_argument('--artifact', help="a local copy of the release's firmware.zip, held to the pinned hash")
    g = sub.add_parser('generate', help='one target file per image, the catalogue and the report')
    g.add_argument('--proposed', action='store_true',
                   help='apply the proposed rows: ant_ctrl low in each target file, '
                        'ESP32-S3 BLE levels in memory')
    g.add_argument('--identity', choices=('image', 'product'), default='image',
                   help='one identity per distinct image (default) or per product')
    sub.add_parser('compare', help="the project's product-mapped targets against the generated ones")
    b = sub.add_parser('build', help='build generated targets from a staged copy of the project')
    b.add_argument('targets', nargs='+', help='a generated identity, or a product key like bayckrc.rx_2400.rr2')
    b.add_argument('--stage-only', action='store_true', help='stage, do not run PlatformIO')
    b.add_argument('--jobs', type=int, default=3)
    sub.add_parser('manifest', help="write manifest.json: the built images, for the installation page")
    a = ap.parse_args(argv)
    a.project, a.workspace = os.path.abspath(a.project), os.path.abspath(a.workspace)
    problem = workspace_problem(a.workspace, a.project)
    if problem:
        print('targetgen: %s' % problem, file=sys.stderr)
        return 2
    tm = load_compiler(a.project)
    a.release = a.release or tm.RELEASE
    try:
        return {'fetch': cmd_fetch, 'generate': cmd_generate,
                'compare': cmd_compare, 'build': cmd_build, 'manifest': cmd_manifest}[a.cmd](tm, a)
    except tm.TargetError as exc:
        print('targetgen: %s' % exc, file=sys.stderr)
        return 2


if __name__ == '__main__':
    sys.exit(main())
