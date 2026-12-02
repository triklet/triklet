"""The target compiler: a target file plus the pinned ExpressLRS hardware model,
resolved into one board-specific target.

Reads targets/ and the pinned ExpressLRS files, fetching any the git-ignored
.cache/ lacks, and returns values. scripts/gen_target.py renders and writes
the generated artifacts; scripts/pio_gen_target.py reads the same resolution,
so nothing downstream re-derives a property.

What is derived here, centrally, and never stored per board:
  * which upstream keys exist: only those in the pinned loader's field table,
    so a slash-prefixed key or one the loader does not know is absent;
  * the FC UART pins, from the layout or else the platform's primary UART;
  * the local input's pull-up and polarity;
  * the ordered RF-quiescence sequence, from one rule table;
  * the static eligibility items a compiler can see.
"""
import configparser
import functools
import hashlib
import io
import json
import os
import re
import struct
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TARGETS = os.path.join(ROOT, 'targets')

RELEASE = '4.1.0'
UPSTREAM_DIR = 'targets/upstream/elrs-%s'   # the pin, committed
CACHE_DIR = '.cache/elrs-%s'                # the pinned files, fetched
ARTIFACT_HARDWARE = 'firmware/hardware/'
ARTIFACT_PARTITIONS = 'firmware/FCC/%s/partitions.bin'

# The image's target marker is this prefix and the identity, NUL-ended,
# in the shape of elrs/src/lib/OPTIONS/options.cpp:7. Deliberately not upstream's
# \xBE\xEF\xCA\xFE: a receiver image then carries no triklet marker at all,
# which the update can report as such rather than as a bridge for another board.
MARKER_MAGIC = b'\xCB\xB1\xD6\xE5'


def names_behind(prefix, data):
    """[(offset of the name, name)] for each place `data` names a target behind
    `prefix`: graphic ASCII up to a NUL, which is what the update's scan reads."""
    return [(m.start(1), m.group(1))
            for m in re.finditer(re.escape(prefix) + rb'([\x21-\x7E]+)\x00', data)]

IDENTITY = re.compile(r'^[a-z][a-z0-9_]{0,30}$')


class TargetError(Exception):
    pass


# Each processor's BLE transmit levels in dBm, indexed by the esp_power_level_t
# ordinal the controller takes. A level in dBm names a different
# ordinal on each part, which is why the ordinal is emitted per target rather
# than written once in C++. None is not established: reading the part's
# esp_bt.h is what adds a row, and a target on that processor does not build
# until someone does.
BLE_TX_LEVELS = {
    'esp32':   (-12, -9, -6, -3, 0, 3, 6, 9),
    'esp32c3': (-24, -21, -18, -15, -12, -9, -6, -3, 0, 3, 6, 9, 12, 15, 18, 21),
    'esp32s3': None,
}

# Platform semantics. The primary UART is the part's UART0, as (RX, TX).
PLATFORMS = {
    'esp32':   {'uart': (3, 1),   'ble': True,  'wifi_ap': True},
    'esp32c3': {'uart': (20, 21), 'ble': True,  'wifi_ap': True},
    'esp32s3': {'uart': (44, 43), 'ble': True,  'wifi_ap': True},
    'esp8285': {'uart': (3, 1),   'ble': False, 'wifi_ap': True},
}

# The chip facts the serial restore's esptool slave needs. The slave itself is
# ExpressLRS source, vendored verbatim in platform/SerialRestore; upstream spells
# these as #if branches on its platform macro, and lib/ holds no branch on
# board or target identity, so the target compiler emits them and the
# borrowed code reads a value. Both are properties of the MCU, like the
# primary UART above.
#
#   security_info  (response bytes, ROM GetSecurityInfo, ROM entry for ECO7+)
#                  from [ELRS] src/lib/SerialUpdate/stub_commands.cpp and
#                  soc_support.h. None before the ESP32-S2, whose ROM has no
#                  such call and whose esptool never asks for one.
#   flash_max      the addressing ceiling, from [ELRS] stub_flasher.h.
#
# No esp8285 row, and that is the finding rather than an omission: upstream's
# ESP8266 branch does not serve esptool at all -- it calls
# ESP.rebootIntoUartDownloadMode() and lets the ROM answer -- so an
# ELRS-derived esp8285 target needs a different mechanism, and this compiler
# refuses to pretend otherwise.
SLAVE_CHIP = {
    'esp32':   {'security_info': None,                         'flash_max': 16 * 1024 * 1024},
    'esp32c3': {'security_info': (20, 0x4004b9da, 0x4004d51e), 'flash_max': 16 * 1024 * 1024},
    'esp32s3': {'security_info': (20, 0x40048174, 0),          'flash_max': 64 * 1024 * 1024},
}

# The BLE transmit power every supported target starts at in RUN: the level
# ExpressLRS gives its own BLE, the top of the ESP32's ladder. Not a selection
# -- it is where the requirement starts, and a target moves lower only on
# evidence at the lower level.
BLE_TX_POWER_DBM = 9

# SETUP's level: the one ExpressLRS gives its own BLE, read from
# `git show 4.1.0:src/lib/BLE/devBLE.cpp` (setTXPowerLevel(9)). Setup is where
# a camera is found and bound, on the ground, with the Setup AP already at
# ExpressLRS's power. It equals RUN's level and is kept apart from it, so
# that RUN can move lower alone.
BLE_TX_POWER_SETUP_DBM = 9

# Where each processor's Bluetooth controller gets its modem sleep from. The
# pinned core compiles it into the ESP32's controller, which sleeps between
# events with nothing asked of the image. The ESP32-C3's is compiled without it
# and takes a sleep mode and a sleep clock in the configuration it is started
# with, so the image has to ask.
# None is not established, as with the levels above.
BLE_SLEEP_AT_INIT = {
    'esp32':   False,
    'esp32c3': True,
    'esp32s3': None,
}

# What the FC UART's auto-baud block counts in, and where its RX FIFO write
# address sits in mem_rx_status (ElrsRestore::noteWireBaud). IDF 5.5.5's
# uart_detect_bitrate_stop: the ESP32 counts the 80 MHz peripheral bus whatever
# clock its UART runs from, every later part counts its UART's own source,
# which arduino-esp32 sets to the 40 MHz crystal on the C3. Read on the bench as
# 190/694 (ESP32) and 94/346 (C3) for one bit at 420000/115200, on the SuperD
# and the RR2. The address fields are each part's uart_struct.h: wr_addr at bit 13 on the ESP32, rx_waddr at bit 11 on the C3.
# None is not established.
UART_PULSE = {
    'esp32':   {'clock_hz': 80000000, 'rx_waddr_shift': 13},
    'esp32c3': {'clock_hz': 40000000, 'rx_waddr_shift': 11},
    'esp32s3': None,
}

# The CPU clock the bridge runs RUN at, and SETUP and the update with it: the
# lowest clock every supported processor runs its radio stacks at. Not a
# selection either -- it is the floor, taken because the loop is the largest
# term in the RUN draw and no requirement names a clock. BOOT keeps the build
# clock, which is ExpressLRS's (f_cpu). The
# ladder is each part's PLL-derived set, on which the peripheral bus stays at
# 80 MHz so the UART's baud is untouched by the change; below it the bus follows
# the core and neither radio runs, so nothing lower is a value here.
RUN_CPU_MHZ = 80
CPU_MHZ_LADDER = {
    'esp32':   (80, 160, 240),
    'esp32c3': (80, 160),
    'esp32s3': (80, 160, 240),
}

# RF-hardware quiescence: one row per electrical-output class, in execution order.
# An action of None is a class with no specified safe state: a target whose
# layout declares it is ineligible until extension data supplies one on evidence.
QUIESCE_RULES = (
    (1, 'radio_rst',    'low'),
    (1, 'radio_rst_2',  'low'),
    (2, 'power_txen',   'low'),   # RFAMP_hal.cpp:62-90 drives every enable low for off
    (2, 'power_txen_2', 'low'),
    (2, 'power_rxen',   'low'),
    (2, 'power_rxen_2', 'low'),
    (2, 'power_enable', 'low'),
    (3, 'power_apc2',   None),    # a DAC (POWERMGNT.cpp:267); no safe level is specified
    (4, 'ant_ctrl',     None),
    (5, 'radio_nss',    'high'),
    (5, 'radio_nss_2',  'high'),
)
QUIESCE_FIELDS = {f for _, f, _ in QUIESCE_RULES}
# The radio families the rule table was reviewed against: each one's HAL holds
# its chip select high and asserts its reset low, the two radio rows above
# (SX127xHal.cpp:37-75, SX1280_hal.cpp:63-102, LR1121_hal.cpp:43-91). Upstream
# names a build's family by the radio_<FAMILY> section its build definition
# extends; a layout that drives a radio on any other family, or on none named,
# has no reviewed quiescence, so its target is ineligible until it does.
RADIO_FAMILIES = {'SX127X', 'SX128X', 'LR1121'}
RADIO_ROWS = {f for f in QUIESCE_FIELDS if f.startswith('radio_')}
LEVELS = {'low': 0, 'high': 1}
QUIESCE_STEP_NAMES = {
    1: 'assert radio resets',
    2: 'PA, transmit, receive and common enables off',
    3: 'analog PA control safe',
    4: 'antenna control safe',
    5: 'radio chip selects high',
    6: 'target-qualified actions',
}

# Every field of the pinned loader's table belongs to exactly one class, so a
# release that adds a field fails here until someone decides what it is.
CONSUMED = {'serial_rx', 'serial_tx', 'button', 'led', 'led_red_invert',
            'led_rgb', 'led_rgb_isgrb', 'ledidx_rgb_status'}
# RF-related outputs outside the rule table: a video transmitter and a backpack
# radio. No action is specified, so a layout declaring one is ineligible.
RF_UNSPECIFIED = {'vtx_nss', 'vtx_amp_pwm', 'vtx_amp_vref', 'backpack_en', 'backpack_boot'}
# Inputs, SPI data lines, radio and power configuration values, and outputs that
# drive no radio. Never quiesced, never read by the bridge.
NOT_QUIESCED = {
    'customised', 'serial1_rx', 'serial1_tx',
    'radio_busy', 'radio_busy_2', 'radio_dio0', 'radio_dio0_2', 'radio_dio1', 'radio_dio1_2',
    'radio_miso', 'radio_mosi', 'radio_sck', 'radio_dcdc', 'radio_rfo_hf', 'radio_rfsw_ctrl',
    'ant_group', 'power_lna_gain', 'power_min', 'power_max', 'power_default', 'power_pdet',
    'power_pdet_intercept', 'power_pdet_slope', 'power_control', 'power_values',
    'power_values2', 'power_values_dual',
    'joystick', 'joystick_values', 'five_way1', 'five_way2', 'five_way3',
    'button_led_index', 'button2', 'button2_led_index',
    'led_blue', 'led_blue_invert', 'led_green', 'led_green_invert', 'led_green_red',
    'led_red', 'led_red_green', 'ledidx_rgb_vtx', 'ledidx_rgb_boot',
    'screen_cs', 'screen_dc', 'screen_mosi', 'screen_rst', 'screen_sck', 'screen_sda',
    'screen_type', 'screen_reversed', 'screen_mirror', 'screen_bl',
    'use_backpack', 'debug_backpack_baud', 'debug_backpack_rx', 'debug_backpack_tx',
    'passthrough_baud', 'i2c_scl', 'i2c_sda', 'misc_gsensor_int', 'misc_buzzer',
    'misc_fan_en', 'misc_fan_pwm', 'misc_fan_tacho', 'misc_fan_speeds',
    'gsensor_stk8xxx', 'thermal_lm75a', 'pwm_outputs', 'pwm_out_only',
    'vbat', 'vbat_offset', 'vbat_scale', 'vbat_atten', 'vbat_noreading', 'vbat_cal_min',
    'vbat_cal_max', 'vsrc1', 'vsrc1_offset', 'vsrc1_scale', 'vsrc1_atten', 'vsrc1_noreading',
    'vsrc1_cal_min', 'vsrc1_cal_max', 'vsrc2', 'vsrc2_offset', 'vsrc2_scale', 'vsrc2_atten',
    'vsrc2_noreading', 'vsrc2_cal_min', 'vsrc2_cal_max', 'vsrc3', 'vsrc3_offset',
    'vsrc3_scale', 'vsrc3_atten', 'vsrc3_noreading', 'vsrc3_cal_min', 'vsrc3_cal_max',
    'vtx_amp_vpd', 'vtx_miso', 'vtx_mosi', 'vtx_sck', 'vtx_amp_vpd_25mW',
    'vtx_amp_vpd_100mW', 'vtx_amp_pwm_25mW', 'vtx_amp_pwm_100mW',
}

TOP_KEYS = {'//', 'identity', 'display_name', 'class', 'class_reason', 'upstream',
            'platform', 'geometry', 'extensions'}
CLASSES = ('elrs-derived', 'dedicated')
DIVERGENCES = {'board', 'f_cpu', 'usb_console'}
# The bounded set of extensions a target file may carry.
EXTENSIONS = {'reserved_pins', 'indicator_level', 'local_input',
              'quiesce_overrides', 'quiesce_extra', 'wifi_tx_power_ceiling'}

# The Setup AP's transmit power: ExpressLRS raises its AP at
# 19.5 dBm on every ESP32 (devWIFI.cpp:1306), so the bridge does, not at the
# core's 20 dBm default. A target may lower it to one of the core's wifi_power_t
# steps, in quarter-dBm, on bench evidence.
WIFI_TX_POWER_QDBM = 78
WIFI_TX_POWER_STEPS_QDBM = (78, 76, 74, 68, 60, 52, 44, 34, 28, 20, 8, -4)


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def rel(path):
    return os.path.relpath(path, ROOT).replace(os.sep, '/')


# The two authorities a pinned file answers to; a mismatch names the one that failed.
AUTHORITY = {'tag': 'source-tag', 'artifact': 'release-artifact'}


def origin_of(manifest, f):
    """(authority, where) for a manifest entry: the file at the tag, or in the artifact."""
    if f.get('source') not in AUTHORITY:
        raise TargetError('%s names no known source: %r' % (f['path'], f.get('source')))
    if f['source'] == 'tag':
        return AUTHORITY['tag'], '%s at ExpressLRS tag %s' % (f['origin'], manifest['tag']['ref'])
    a = manifest['artifact']
    return AUTHORITY['artifact'], '%s in the %s %s (sha256 %s)' % (
        f['origin'], manifest['release'], a['name'], a['sha256'][:12])


# ---- the pinned upstream model -------------------------------------------------
#
# The repository carries the pin, not the files: targets/upstream/elrs-<release>/
# MANIFEST.json names each file, where it comes from and its SHA-256. The files
# are fetched from those origins into the git-ignored .cache/elrs-<release>/ and
# verified there on every load, because ExpressLRS/targets, where the layouts
# live, carries no licence to redistribute them.

def download(url):
    import urllib.request
    # The artifactory refuses urllib's default agent (403); curl's is let through.
    req = urllib.request.Request(url, headers={'User-Agent': 'triklet-target-compiler'})
    try:
        with urllib.request.urlopen(req, timeout=60) as r:
            return r.read()
    except OSError as exc:
        raise TargetError('cannot fetch %s: %s. The pinned ExpressLRS files need the network '
                          'once per checkout (python scripts/fetch_elrs.py)' % (url, exc))


def fetch(manifest, files):
    """{path: bytes} for the manifest entries given, each from its own origin."""
    out, artifact = {}, None
    for f in files:
        if f['source'] == 'tag':
            data = download(manifest['tag']['raw'] + f['origin'])
        else:
            if artifact is None:
                a = manifest['artifact']
                blob = download(a['url'])
                if sha256(blob) != a['sha256']:
                    raise TargetError('release-artifact mismatch: %s is not the %s %s (sha256 %s)'
                                      % (a['url'], manifest['release'], a['name'], a['sha256'][:12]))
                artifact = zipfile.ZipFile(io.BytesIO(blob))
            data = artifact.read(f['origin'])
        if sha256(data) != f['sha256']:
            authority, where = origin_of(manifest, f)
            raise TargetError('%s mismatch: fetched %s is not byte-identical to %s'
                              % (authority, f['path'], where))
        out[f['path']] = data
    return out


class Upstream:
    """The pinned release: its manifest, and its files from the cache, verified on load.

    A file the cache lacks, or holds with other bytes, is fetched again; what is
    fetched must match the manifest or nothing is written."""

    def __init__(self, release, root=ROOT, fetch=fetch):
        path = os.path.join(root, UPSTREAM_DIR % release, 'MANIFEST.json')
        if not os.path.isfile(path):
            raise TargetError('no pinned ExpressLRS %s: %s is missing '
                              '(scripts/pin_elrs.py)' % (release, rel(path)))
        with open(path, encoding='utf-8') as fh:
            self.manifest = json.load(fh)
        if self.manifest.get('release') != release:
            raise TargetError('%s says release %r, expected %r'
                              % (rel(path), self.manifest.get('release'), release))
        self.dir = os.path.join(root, CACHE_DIR % release)
        self.files, stale = {}, []
        for f in self.manifest['files']:
            origin_of(self.manifest, f)
            try:
                with open(os.path.join(self.dir, f['path']), 'rb') as fh:
                    data = fh.read()
            except OSError:
                data = None
            if data is not None and sha256(data) == f['sha256']:
                self.files[f['path']] = data
            else:
                stale.append(f)
        if stale:
            for rel_path, data in fetch(self.manifest, stale).items():
                dest = os.path.join(self.dir, rel_path)
                os.makedirs(os.path.dirname(dest), exist_ok=True)
                with open(dest + '.part', 'wb') as fh:
                    fh.write(data)
                os.replace(dest + '.part', dest)
                self.files[rel_path] = data
        self.fetched = len(stale)

    def read(self, source, origin):
        key = '%s/%s' % (source, origin)
        if key not in self.files:
            raise TargetError('ExpressLRS %s material %s is not pinned'
                              % (self.manifest['release'], key))
        return self.files[key]

    def digest(self, source, origin):
        return sha256(self.read(source, origin))


@functools.lru_cache(maxsize=None)
def upstream(release):
    return Upstream(release)


FIELD = re.compile(r'\{\s*HARDWARE_\w+\s*,\s*"(\w+)"\s*,\s*(INT|BOOL|FLOAT|ARRAY|COUNT)\s*\}')


def field_table(vend):
    """The upstream loader's own table (hardware.cpp, fields[]): name -> type."""
    fields = {}
    for name, kind in FIELD.findall(vend.read('tag', 'src/lib/OPTIONS/hardware.cpp').decode()):
        if kind != 'COUNT':
            fields[name] = kind
    if not fields:
        raise TargetError('no field table found in the pinned hardware.cpp')
    return fields


def check_classification(fields):
    classes = [CONSUMED, RF_UNSPECIFIED, NOT_QUIESCED, QUIESCE_FIELDS]
    unclassified = sorted(f for f in fields if sum(f in c for c in classes) != 1)
    if unclassified:
        raise TargetError('upstream field(s) %s are in no class, or in more than one: '
                          'classify each in scripts/target_model.py before building'
                          % ', '.join(unclassified))


def find_product(targets_json, product):
    try:
        maker, kind, key = product.split('.')
        return targets_json[maker][kind][key]
    except (ValueError, KeyError):
        raise TargetError('no product mapping %r in targets.json' % product)


def layout_path(product, layout_file):
    kind = product.split('.')[1]
    return ('TX/' if kind.startswith('tx') else 'RX/') + layout_file


def resolve_upstream(where, up, targets_json):
    """(product, product_name, layout, overlay, mcu, build) named by a target's upstream key."""
    if 'product' in up:
        if set(up) != {'release', 'product'}:
            raise TargetError('%s: a product mapping carries the platform and build; '
                              'upstream names only release and product' % where)
        entry = find_product(targets_json, up['product'])
        return (up['product'], entry['product_name'],
                layout_path(up['product'], entry['layout_file']),
                entry.get('overlay', {}), entry['platform'], entry['firmware'])
    # With no product mapping the target states its own overlay:
    # what upstream's mapping would have carried, applied the same way.
    if set(up) - {'overlay', '//'} == {'release', 'layout', 'platform', 'build'}:
        overlay = up.get('overlay', {})
        if not isinstance(overlay, dict):
            raise TargetError('%s: upstream.overlay is an object of layout fields' % where)
        return None, None, up['layout'], overlay, up['platform'], up['build']
    raise TargetError('%s: upstream names a product, or a layout, platform and build '
                      'with an optional overlay' % where)


# ---- PlatformIO-style ini files ------------------------------------------------

def read_ini(path):
    cfg = configparser.ConfigParser(strict=False, interpolation=None)
    cfg.read(path, encoding='utf-8')
    return cfg


def ini_chain(cfg, section):
    """This section and every section it extends, nearest first: PlatformIO's order."""
    chain = []

    def walk(s):
        if s in chain or not cfg.has_section(s):
            return
        chain.append(s)
        for parent in cfg.get(s, 'extends', fallback='').replace(',', ' ').split():
            walk(parent)
    walk(section)
    return chain


def ini_get(cfg, section, key):
    """A value from this section or the nearest section it extends."""
    for s in ini_chain(cfg, section):
        if cfg.has_option(s, key):
            return cfg.get(s, key).strip()
    return None


def build_definition(vend, build):
    """Upstream's env for a firmware name, resolved along its extends chain."""
    cfg = configparser.ConfigParser(strict=False, interpolation=None)
    files = []
    for f in vend.manifest['files']:
        if f['source'] == 'tag' and f['origin'].endswith('.ini'):
            cfg.read_string(vend.read('tag', f['origin']).decode(), source=f['origin'])
            files.append(f['origin'])
    env = 'env:%s_via_UART' % build
    if not cfg.has_section(env):
        raise TargetError('no build definition %s in the pinned %s' % (env, ', '.join(files)))
    return {'env': env, 'chain': ini_chain(cfg, env), 'files': sorted(files),
            'board': ini_get(cfg, env, 'board'), 'f_cpu': ini_get(cfg, env, 'board_build.f_cpu')}


def elrs_target_name(env):
    """The upstream hardware-target name a standard ExpressLRS flashing tool expects
    the board to announce, for the serial restore's receiver.

    Upstream's host uppercases the line the board prints and cuts the upload-method
    suffix off the firmware it is about to flash -- rx_target = read_line().upper()
    against re.sub("_VIA_.*", "", target.upper()), in BFinitPassthrough's
    reset_to_bootloader -- so the same two steps on the build definition's env yield
    the value that compares equal. It names the hardware, never the resident firmware,
    and nothing branches on it.
    """
    return re.sub('_VIA_.*', '', env.split(':', 1)[-1].upper())


# ---- partition tables ----------------------------------------------------------

_TYPES = {'app': 0, 'data': 1}
_SUBTYPES = {'factory': 0x00, 'ota_0': 0x10, 'ota_1': 0x11, 'ota': 0x00, 'phy': 0x01,
             'nvs': 0x02, 'coredump': 0x03, 'spiffs': 0x82}


def parse_partition_csv(path):
    """Rows of (name, type, subtype, offset, size) from an ESP-IDF CSV."""
    rows = []
    with open(path, encoding='utf-8') as fh:
        for lineno, raw in enumerate(fh, 1):
            line = raw.split('#', 1)[0].strip()
            if not line:
                continue
            parts = [p.strip() for p in line.split(',')]
            if len(parts) < 5:
                raise TargetError('%s:%d: expected 5 fields, got %d' % (rel(path), lineno, len(parts)))
            name, kind, subtype, offset, size = parts[:5]
            rows.append((name, kind, subtype, int(offset, 0), int(size, 0)))
    return rows


def parse_partition_bin(blob):
    """Rows of (name, type, subtype, offset, size) from a partitions.bin."""
    rows = []
    for off in range(0, len(blob), 32):
        e = blob[off:off + 32]
        if len(e) < 32 or e[:2] != b'\xaa\x50':
            break
        kind, subtype, offset, size = struct.unpack('<BBII', e[2:12])
        rows.append((e[12:28].rstrip(b'\0').decode('latin-1'), kind, subtype, offset, size))
    return rows


def same_geometry(csv_rows, bin_rows):
    try:
        want = [(n, _TYPES[t], _SUBTYPES[s], o, z) for n, t, s, o, z in csv_rows]
    except KeyError as exc:
        raise TargetError('partition type or subtype %s is not one the compiler maps' % exc)
    return sorted(want) == sorted(bin_rows)


# ---- the target file -----------------------------------------------------------

def read_target_files(tdir):
    """{name: target file} for every target file in tdir, in name order."""
    specs = {}
    for f in sorted(os.listdir(tdir)):
        if f.endswith('.json'):
            with open(os.path.join(tdir, f), encoding='utf-8') as fh:
                try:
                    specs[f[:-5]] = json.load(fh)
                except ValueError as exc:
                    raise TargetError('targets/%s: %s' % (f, exc))
    return specs


def load_target_files():
    specs = read_target_files(TARGETS)
    if not specs:
        raise TargetError('no target files in targets/')
    return specs


def _reasoned(where, obj, *required):
    if not isinstance(obj, dict) or not str(obj.get('reason', '')).strip():
        raise TargetError('%s needs a "reason": extension data is justified, never bare' % where)
    for key in required:
        if key not in obj:
            raise TargetError('%s needs %r' % (where, key))
    return obj


def _pin(where, value):
    if isinstance(value, bool) or not isinstance(value, int) or not 0 <= value <= 48:
        raise TargetError('%s: %r is not a GPIO number' % (where, value))
    return value


class Target:
    """One resolved target. Every field is a value; nothing here is re-derived later."""


class _ReadLayout(dict):
    """The layout as compile_target holds it, noting every key it asks about,
    present or not: what the target was derived from (Target.inputs)."""

    def __init__(self):
        super().__init__()
        self.asked = set()

    def __contains__(self, key):
        self.asked.add(key)
        return super().__contains__(key)

    def __getitem__(self, key):
        self.asked.add(key)
        return super().__getitem__(key)

    def get(self, key, default=None):
        self.asked.add(key)
        return super().get(key, default)

    def inputs(self):
        """{key: value} for every key asked about; None for one the layout lacks."""
        return {k: dict.get(self, k) for k in sorted(self.asked)}


def compile_target(name, spec, vend=None):
    where = 'targets/%s.json' % name
    unknown = sorted(set(spec) - TOP_KEYS)
    if unknown:
        raise TargetError('%s: unknown key(s) %s' % (where, ', '.join(unknown)))
    t = Target()
    t.name, t.file = name, where

    if spec.get('identity') != name:
        raise TargetError('%s: identity is %r, expected %r' % (where, spec.get('identity'), name))
    if not IDENTITY.match(name):
        raise TargetError('%s: identity must match %s' % (where, IDENTITY.pattern))

    t.cls = spec.get('class')
    t.class_reason = str(spec.get('class_reason', '')).strip()
    if t.cls not in CLASSES or not t.class_reason:
        raise TargetError('%s: class must be one of %s, with a class_reason'
                          % (where, ', '.join(CLASSES)))

    up = spec.get('upstream') or {}
    t.release = up.get('release')
    vend = vend or upstream(t.release)
    t.upstream = vend
    fields = field_table(vend)
    check_classification(fields)
    targets_json = json.loads(vend.read('artifact', ARTIFACT_HARDWARE + 'targets.json'))
    t.product, t.product_name, t.layout, t.overlay, t.mcu, build = \
        resolve_upstream(where, up, targets_json)

    # The layout as upstream's loader would read it: the overlay applied, then
    # only the names in its field table. A slash-prefixed key or any other name
    # the loader does not know is absent, whatever its value.
    raw = json.loads(vend.read('artifact', ARTIFACT_HARDWARE + t.layout))
    # A target's own overlay names only fields the loader knows: a misspelt key
    # would be read as absent and change nothing.
    if t.product is None:
        unknown = sorted(k for k in t.overlay if k not in fields)
        if unknown:
            raise TargetError('%s: upstream.overlay names %s, not a field of upstream\'s loader'
                              % (where, ', '.join(unknown)))
    merged = dict(raw)
    merged.update(t.overlay)
    hw = _ReadLayout()
    for key, value in merged.items():
        if key.startswith('/') or key not in fields:
            continue
        # A product overlay nulls a field to take it away: bayckrc.rx_2400.rr2
        # nulls power_values on a receiver with no PA. The loader ends up in the
        # same place either way -- an absent key leaves array_value nullptr and
        # the COUNT field 0, and a null one reads as a JsonArray of size 0
        # (hardware.cpp:190-239) -- so the model reads it as absent.
        if value is None:
            continue
        kind = fields[key]
        ok = {'INT': isinstance(value, int) and not isinstance(value, bool),
              'BOOL': isinstance(value, bool),
              'FLOAT': isinstance(value, (int, float)) and not isinstance(value, bool),
              'ARRAY': isinstance(value, list)}[kind]
        if not ok:
            raise TargetError('%s: layout key %s is %r, not upstream\'s %s' % (t.layout, key, value, kind))
        hw[key] = value
    t.hw = hw

    # Platform properties: only the ones the bridge needs. Upstream
    # spells the same part two ways -- targets.json says esp32-c3 and esp32-s3,
    # its build definitions and PlatformIO say esp32c3 and esp32s3 -- so a
    # product-mapped target and a hand-written one would name one MCU differently.
    # One row per part, and the hyphen is not part of the identity.
    t.mcu = t.mcu.replace('-', '')
    if t.mcu not in PLATFORMS:
        raise TargetError('%s: platform %r has no triklet platform semantics' % (where, t.mcu))
    platform = PLATFORMS[t.mcu]
    t.build_def = build_definition(vend, build)
    t.board, t.f_cpu = t.build_def['board'], t.build_def['f_cpu']
    # Only ELRS-derived hardware has an upstream hardware-target name to
    # announce. A dedicated target has none -- the field's absence is the class
    # boundary, so no code needs to ask which class it is on.
    t.elrs_name = elrs_target_name(t.build_def['env']) if t.cls == 'elrs-derived' else None
    # The serial restore's slave is compiled from the MCU's own
    # facts, and a platform this compiler has none for is a finding.
    if t.elrs_name and t.mcu not in SLAVE_CHIP:
        raise TargetError('%s: %s is ELRS-derived, but the serial restore has no update slave '
                          'for the %s' % (where, t.name, t.mcu))
    t.slave = SLAVE_CHIP[t.mcu] if t.elrs_name else None
    t.divergences = {}
    for key, obj in (spec.get('platform') or {}).items():
        if key == '//':
            continue
        if key not in DIVERGENCES:
            raise TargetError('%s: platform divergence %r is not one of %s'
                              % (where, key, ', '.join(sorted(DIVERGENCES))))
        _reasoned('%s platform.%s' % (where, key), obj, 'value')
        t.divergences[key] = obj
    if 'board' in t.divergences:
        t.board = t.divergences['board']['value']
    if 'f_cpu' in t.divergences:
        t.f_cpu = t.divergences['f_cpu']['value']

    ext = t.extensions = spec.get('extensions') or {}
    unknown = sorted(set(ext) - EXTENSIONS - {'//'})
    if unknown:
        raise TargetError('%s: extension(s) %s are outside the bounded set %s'
                          % (where, ', '.join(unknown), ', '.join(sorted(EXTENSIONS))))
    t.reserved, t.reserved_reason = [], None
    if 'reserved_pins' in ext:
        r = _reasoned(where + ' reserved_pins', ext['reserved_pins'], 'pins')
        t.reserved = [_pin(where + ' reserved_pins', p) for p in r['pins']]
        t.reserved_reason = r['reason']
    added = []   # pins the bridge allocates itself; the only ones a reservation constrains

    # FC UART: the layout's, else the platform's primary UART, as numbers.
    t.serial = {}
    for key, idx in (('serial_rx', 0), ('serial_tx', 1)):
        if key in hw:
            t.serial[key] = (hw[key], 'layout %s' % key)
        else:
            t.serial[key] = (platform['uart'][idx], '%s primary UART default' % t.mcu)

    # Local physical-presence Setup input: upstream's button is
    # pulled up and asserted low (button.h:43, devButton.cpp:71), unless replaced.
    t.local_input, t.local_input_note = None, None
    if 'button' in hw:
        t.local_input = {'pin': hw['button'], 'pull_up': True, 'active_low': True,
                         'source': 'layout button; pull-up and active-low derived'}
    li = ext.get('local_input')
    if li is not None:
        _reasoned(where + ' local_input', li)
        if 'absent' in li:
            t.local_input, t.local_input_note = None, li['reason']
        else:
            pin = _pin(where + ' local_input', li.get('pin'))
            t.local_input = {'pin': pin, 'pull_up': bool(li.get('pull_up', True)),
                             'active_low': bool(li.get('active_low', True)),
                             'source': 'extension: %s' % li['reason']}
            if pin != hw.get('button'):
                added.append(('local_input', pin))

    # Indicator: an addressable LED, or upstream's status LED, whose
    # invert flag is led_red_invert (Unified_ESP_RX.h:56-57).
    t.indicator = None
    if 'led_rgb' in hw:
        if hw.get('ledidx_rgb_status', [0]) != [0]:
            raise TargetError('%s: the status pixel is %r; the indicator drives pixel 0 only'
                              % (t.layout, hw['ledidx_rgb_status']))
        if 'indicator_level' not in ext:
            raise TargetError('%s: an addressable indicator needs extensions.indicator_level' % where)
        level = ext['indicator_level']
        if isinstance(level, bool) or not isinstance(level, int) or not 1 <= level <= 255:
            raise TargetError('%s: indicator_level %r is not 1..255' % (where, level))
        t.indicator = {'kind': 'ws2812_grb' if hw.get('led_rgb_isgrb') else 'ws2812_rgb',
                       'pin': hw['led_rgb'], 'level': level}
    elif 'led' in hw:
        if 'indicator_level' in ext:
            raise TargetError('%s: indicator_level is for an addressable LED' % where)
        t.indicator = {'kind': 'gpio', 'pin': hw['led'],
                       'active_low': bool(hw.get('led_red_invert', False))}

    # RF-hardware quiescence: the rule table over what the layout declares.
    overrides = ext.get('quiesce_overrides') or {}
    for key, obj in overrides.items():
        _reasoned('%s quiesce_overrides.%s' % (where, key), obj, 'action')
        if key not in hw or key not in QUIESCE_FIELDS | RF_UNSPECIFIED:
            raise TargetError('%s: quiesce_overrides.%s names no RF output this layout declares'
                              % (where, key))
        if obj['action'] not in ('low', 'high', 'none'):
            raise TargetError('%s: quiesce_overrides.%s action must be low, high or none' % (where, key))
    t.quiesce, t.ineligible = [], []
    rules = list(QUIESCE_RULES) + [(6, f, None) for f in sorted(RF_UNSPECIFIED)]
    for step, key, action in rules:
        if key not in hw:
            continue
        note = None
        if key in overrides:
            action, note = overrides[key]['action'], overrides[key]['reason']
        if action is None:
            t.ineligible.append('no quiescence action is specified for %s %d' % (key, hw[key]))
        elif action != 'none':
            t.quiesce.append({'step': step, 'field': key, 'pin': hw[key],
                              'level': LEVELS[action], 'note': note})
    families = [s[len('radio_'):] for s in t.build_def['chain'] if s.startswith('radio_')]
    for family in families:
        if family not in RADIO_FAMILIES:
            t.ineligible.append('the %s radio family has no reviewed quiescence' % family)
    if not families and RADIO_ROWS & hw.keys():
        t.ineligible.append('the build definition names no radio family, so its radio has no '
                            'reviewed quiescence')
    for i, obj in enumerate(ext.get('quiesce_extra') or []):
        _reasoned('%s quiesce_extra[%d]' % (where, i), obj, 'pin', 'level')
        if obj['level'] not in LEVELS:
            raise TargetError('%s quiesce_extra[%d]: level must be low or high' % (where, i))
        pin = _pin('%s quiesce_extra[%d]' % (where, i), obj['pin'])
        t.quiesce.append({'step': 6, 'field': 'extension', 'pin': pin,
                          'level': LEVELS[obj['level']], 'note': obj['reason']})
        added.append(('quiesce_extra', pin))
    t.quiesce.sort(key=lambda q: q['step'])   # stable: the table's order within a step

    # A reservation constrains only what the bridge adds, and no
    # pin serves two of the bridge's own roles.
    for role, pin in added:
        if pin in t.reserved:
            raise TargetError('%s: %s on GPIO%d, which the target reserves' % (where, role, pin))
    roles = [('FC UART RX', t.serial['serial_rx'][0]), ('FC UART TX', t.serial['serial_tx'][0])]
    if t.indicator:
        roles.append(('indicator', t.indicator['pin']))
    if t.local_input:
        roles.append(('local input', t.local_input['pin']))
    roles += [('quiesce %s' % q['field'], q['pin']) for q in t.quiesce]
    seen = {}
    for role, pin in roles:
        if pin in seen:
            raise TargetError('%s: GPIO%d is both %s and %s' % (where, pin, seen[pin], role))
        seen[pin] = role

    # The Setup AP's transmit power: derived, unless a ceiling lowers it.
    t.wifi_tx_power_qdbm, t.wifi_tx_power_note = WIFI_TX_POWER_QDBM, None
    cap = ext.get('wifi_tx_power_ceiling')
    if cap is not None:
        _reasoned(where + ' wifi_tx_power_ceiling', cap, 'dbm')
        dbm = cap['dbm']
        qdbm = int(dbm * 4) if isinstance(dbm, (int, float)) and not isinstance(dbm, bool) else None
        if qdbm is None or qdbm != dbm * 4 or qdbm not in WIFI_TX_POWER_STEPS_QDBM[1:]:
            raise TargetError('%s: wifi_tx_power_ceiling %r dBm is not a step below %.1f dBm (%s)'
                              % (where, dbm, WIFI_TX_POWER_QDBM / 4.0,
                                 ', '.join('%g' % (s / 4.0) for s in WIFI_TX_POWER_STEPS_QDBM[1:])))
        t.wifi_tx_power_qdbm, t.wifi_tx_power_note = qdbm, cap['reason']

    # BLE transmit power: RUN's level and SETUP's, the same two
    # for every target, each resolved against the part's own ladder. A processor that carries no BLE is already
    # ineligible and gets no level at all.
    t.ble_tx_power_dbm, t.ble_tx_power_level = None, None
    t.ble_tx_power_setup_dbm, t.ble_tx_power_setup_level = None, None
    t.ble_sleep_at_init = False
    if platform['ble']:
        levels = BLE_TX_LEVELS.get(t.mcu)
        if levels is None:
            raise TargetError("%s: the %s's BLE transmit levels are not established; read the "
                              "part's esp_bt.h into BLE_TX_LEVELS before building a target on it"
                              % (where, t.mcu))
        for dbm in (BLE_TX_POWER_DBM, BLE_TX_POWER_SETUP_DBM):
            if dbm not in levels:
                raise TargetError('%s: the %s provides no %d dBm BLE level (%s)'
                                  % (where, t.mcu, dbm, ', '.join('%d' % d for d in levels)))
        t.ble_tx_power_dbm = BLE_TX_POWER_DBM
        t.ble_tx_power_level = levels.index(BLE_TX_POWER_DBM)
        t.ble_tx_power_setup_dbm = BLE_TX_POWER_SETUP_DBM
        t.ble_tx_power_setup_level = levels.index(BLE_TX_POWER_SETUP_DBM)
        t.ble_sleep_at_init = BLE_SLEEP_AT_INIT[t.mcu]

    pulse = UART_PULSE.get(t.mcu)
    if pulse is None:
        raise TargetError("%s: the %s's UART auto-baud clock and RX write address are not "
                          "established; read them before building a target on it" % (where, t.mcu))
    t.uart_pulse_clock_hz = pulse['clock_hz']
    t.uart_rx_waddr_shift = pulse['rx_waddr_shift']

    # The RUN CPU clock: the floor, resolved against the part's ladder and never
    # above the build clock -- a RUN clock above the build's would be a raise, and
    # this rule only lowers.
    t.cpu_mhz = int(re.sub(r'\D', '', t.f_cpu)) // 1000000
    ladder = CPU_MHZ_LADDER.get(t.mcu)
    if ladder is None or RUN_CPU_MHZ not in ladder:
        raise TargetError('%s: the %s provides no %d MHz CPU clock (%s)'
                          % (where, t.mcu, RUN_CPU_MHZ,
                             ', '.join('%d' % m for m in ladder) if ladder else 'no ladder read'))
    if RUN_CPU_MHZ > t.cpu_mhz:
        raise TargetError('%s: the RUN clock %d MHz is above the build clock %d MHz'
                          % (where, RUN_CPU_MHZ, t.cpu_mhz))
    t.run_cpu_mhz = RUN_CPU_MHZ

    # Flash geometry: pinned values, never a framework table name.
    geo = spec.get('geometry') or {}
    t.geometry, t.geometry_note = None, None
    if 'absent' in geo:
        t.geometry_note = geo['absent']
    elif 'table' in geo:
        table = geo['table']
        path = os.path.join(TARGETS, table)
        if os.path.isabs(table) or '..' in table.split('/') or not os.path.isfile(path):
            raise TargetError('%s: geometry table %r is not a file in targets/' % (where, table))
        rows = parse_partition_csv(path)
        apps = [r[4] for r in rows if r[1] == 'app']
        if not apps:
            raise TargetError('%s: %s declares no application slot' % (where, table))
        t.geometry = {'table': table, 'rows': rows, 'app_slot': min(apps), 'source': None}
        if geo.get('elrs_compatible'):
            origin = ARTIFACT_PARTITIONS % build
            if not same_geometry(rows, parse_partition_bin(vend.read('artifact', origin))):
                raise TargetError('%s: %s is not ExpressLRS %s\'s geometry (%s)'
                                  % (where, table, t.release, origin))
            t.geometry['source'] = origin
        elif t.cls == 'elrs-derived':
            raise TargetError('%s: ELRS-derived hardware keeps ExpressLRS\'s geometry; set '
                              'geometry.elrs_compatible' % where)
    else:
        raise TargetError('%s: geometry names a table, or says why it is absent' % where)

    # The eligibility items visible at build time; support needs hardware qualification.
    if not platform['ble']:
        t.ineligible.insert(0, 'the %s carries no BLE' % t.mcu)
    if not platform['wifi_ap']:
        t.ineligible.insert(0, 'the %s carries no Wi-Fi SoftAP' % t.mcu)
    if t.geometry is None:
        t.ineligible.append('no production flash geometry')
    if t.local_input is None:
        t.ineligible.append('no local physical-presence Setup input')

    t.display_name = spec.get('display_name') or t.product_name
    if not t.display_name:
        raise TargetError('%s: dedicated hardware without a product mapping supplies '
                          'display_name' % where)
    if not re.match(r'^[ -~]+$', t.display_name) or re.search(r'["\\]', t.display_name):
        raise TargetError('%s: display_name must be printable ASCII without quotes or '
                          'backslashes' % where)
    t.marker = MARKER_MAGIC + name.encode()
    # The layout fields this target was derived from, as they stood; a later
    # read of t.hw is not one.
    t.inputs = hw.inputs()
    return t


def compile_named(name):
    specs = load_target_files()
    if name not in specs:
        raise TargetError('no targets/%s.json' % name)
    return compile_target(name, specs[name])


def compile_all():
    return {name: compile_target(name, spec) for name, spec in load_target_files().items()}


# ---- rendering -----------------------------------------------------------------

def c_bytes(data):
    return ''.join('\\x%02X' % b for b in data)


def render_header(t):
    L = ['// GENERATED by scripts/gen_target.py from %s and the pinned ExpressLRS %s' % (t.file, t.release),
         '// hardware model -- DO NOT EDIT. Re-run:  python scripts/gen_target.py',
         '// Provenance: targets/provenance/%s.json' % t.name,
         '//',
         '// %s -- %s: %s' % (t.display_name, t.cls, t.class_reason)]
    if t.ineligible:
        L.append('// UNSUPPORTED: fails the eligibility items a build can check, so it carries')
        L.append('// no product claim:')
        L += ['//   - %s' % r for r in t.ineligible]
    else:
        L.append('// Meets the eligibility items a build can check; support needs hardware qualification.')
    L += ['#pragma once', '',
          '// Identity. The marker is the magic, then the name; the display',
          '// name is presentation and is never parsed from the marker.',
          '#define CB_TARGET_NAME "%s"' % t.name,
          '#define CB_TARGET_DISPLAY_NAME "%s"' % t.display_name,
          '#define CB_TARGET_MARKER_MAGIC "%s"' % c_bytes(MARKER_MAGIC),
          '#define CB_TARGET_MARKER CB_TARGET_MARKER_MAGIC CB_TARGET_NAME',
          '']
    if t.elrs_name:
        si = t.slave['security_info']
        L += ['// Upstream hardware-target name, for the serial restore\'s ExpressLRS-compatible',
              '// serial update receiver to announce. It names the HARDWARE, not the firmware',
              '// resident on it, and nothing branches on it.',
              '#define CB_ELRS_RESTORE 1',
              '#define CB_ELRS_TARGET_NAME "%s"' % t.elrs_name,
              '',
              '// The MCU facts the serial restore\'s esptool slave reads instead of branching on the',
              '// chip (platform/SerialRestore, ExpressLRS %s source, vendored). A zero entry' % t.release,
              '// point means this ROM has none and the handler compiles out.',
              '#define CB_ELRS_FLASH_MAX_SIZE %d' % t.slave['flash_max'],
              '#define CB_ELRS_SECURITY_INFO_BYTES %d' % (si[0] if si else 0),
              '#define CB_ELRS_SECURITY_INFO_ROM 0x%08x' % (si[1] if si else 0),
              '#define CB_ELRS_SECURITY_INFO_ROM_ECO7 0x%08x' % (si[2] if si else 0),
              '']
    else:
        L += ['// Upstream hardware-target name: ABSENT. Dedicated hardware has no upstream',
              '// hardware-target to name, so the serial restore\'s receiver declines here and no',
              '// name is defined -- reading one fails to compile.',
              '#define CB_ELRS_RESTORE 0',
              '']
    rx, tx = t.serial['serial_rx'], t.serial['serial_tx']
    L += ['// FC UART: RX from %s, TX from %s.' % (rx[1], tx[1]),
          '#define CB_MSP_RX %d' % rx[0],
          '#define CB_MSP_TX %d' % tx[0],
          '']
    if t.local_input:
        li = t.local_input
        L += ['// Local physical-presence Setup input: %s.' % li['source'],
              '#define CB_LOCAL_INPUT 1',
              '#define CB_LOCAL_INPUT_PIN %d' % li['pin'],
              '#define CB_LOCAL_INPUT_PULLUP %d' % li['pull_up'],
              '#define CB_LOCAL_INPUT_ACTIVE_LOW %d' % li['active_low']]
    else:
        L += ['// Local physical-presence Setup input: ABSENT%s. The device declines in' %
              (' (%s)' % t.local_input_note if t.local_input_note else ' from the layout'),
              '// initialize(); no pin is defined, so reading one fails to compile.',
              '#define CB_LOCAL_INPUT 0']
    L.append('')
    ind = t.indicator
    if ind is None:
        L += ['// Indicator: none in the layout.', '#define CB_INDICATOR_KIND_NONE 1']
    elif ind['kind'] == 'gpio':
        L += ['// Indicator: layout led, inverted = led_red_invert.',
              '#define CB_INDICATOR_KIND_GPIO 1',
              '#define CB_INDICATOR_PIN %d' % ind['pin'],
              '#define CB_INDICATOR_ACTIVE_LOW %d' % ind['active_low']]
    else:
        L += ['// Indicator: layout led_rgb; drive level from the extension data.',
              '#define CB_INDICATOR_KIND_%s 1' % ind['kind'].upper(),
              '#define CB_INDICATOR_PIN %d' % ind['pin'],
              '#define CB_INDICATOR_ON_LEVEL %d' % ind['level']]
    L.append('')
    if t.wifi_tx_power_note:
        L.append("// Setup AP transmit power: the extension's ceiling, %g dBm -- %s."
                 % (t.wifi_tx_power_qdbm / 4.0, t.wifi_tx_power_note))
    else:
        L.append("// Setup AP transmit power: ExpressLRS's %g dBm, derived."
                 % (t.wifi_tx_power_qdbm / 4.0))
    L += ['#define CB_WIFI_TX_POWER_QDBM %d' % t.wifi_tx_power_qdbm, '']
    if t.ble_tx_power_level is None:
        L += ['// BLE transmit power: none -- the %s carries no BLE.' % t.mcu,
              '#define CB_BLE_TX_POWER 0', '']
    else:
        L += ["// BLE transmit power: %d dBm, the level ExpressLRS gives its own"
              % t.ble_tx_power_dbm,
              '// BLE, as this processor\'s esp_power_level_t ordinal.',
              "// In SETUP: %d dBm, the level ExpressLRS gives its own BLE." % t.ble_tx_power_setup_dbm,
              '#define CB_BLE_TX_POWER 1',
              '#define CB_BLE_TX_POWER_DBM %d' % t.ble_tx_power_dbm,
              '#define CB_BLE_TX_POWER_LEVEL %d' % t.ble_tx_power_level,
              '#define CB_BLE_TX_POWER_SETUP_DBM %d' % t.ble_tx_power_setup_dbm,
              '#define CB_BLE_TX_POWER_SETUP_LEVEL %d' % t.ble_tx_power_setup_level, '']
    if t.ble_sleep_at_init:
        L += ["// Bluetooth modem sleep: this processor's controller takes it in the configuration",
              '// it is started with, so the image sets it there (BleCentral.cpp).',
              '#define CB_BLE_SLEEP_AT_INIT 1', '']
    else:
        L += ["// Bluetooth modem sleep: nothing to set -- the core compiles it into this processor's",
              '// controller, or the processor carries no BLE.',
              '#define CB_BLE_SLEEP_AT_INIT 0', '']
    L += ["// CPU clock: the build runs at %d MHz, ExpressLRS's; RUN lowers it to %d MHz, the"
          % (t.cpu_mhz, t.run_cpu_mhz),
          '// lowest every supported processor runs its radio stacks at (the peripheral bus',
          '// stays at 80 MHz), and SETUP and the update run at it too. BOOT keeps the build clock.',
          '#define CB_CPU_MHZ %d' % t.cpu_mhz,
          '#define CB_RUN_CPU_MHZ %d' % t.run_cpu_mhz, '']
    L += ['// FC UART auto-baud: the counters count CB_UART_PULSE_CLOCK_HZ, and',
          '// the RX FIFO write address is mem_rx_status from bit CB_UART_RX_WADDR_SHIFT.',
          '#define CB_UART_PULSE_CLOCK_HZ %d' % t.uart_pulse_clock_hz,
          '#define CB_UART_RX_WADDR_SHIFT %d' % t.uart_rx_waddr_shift, '']
    L.append('// RF-hardware quiescence, in execution order as { pin, level }:')
    for q in t.quiesce:
        L.append('//   %d %-44s %-12s GPIO%-2d %s%s'
                 % (q['step'], QUIESCE_STEP_NAMES[q['step']], q['field'], q['pin'],
                    'high' if q['level'] else 'low', ' -- ' + q['note'] if q['note'] else ''))
    if not t.quiesce:
        L.append('//   (none: the layout declares no radio output)')
    L += ['#define CB_QUIESCE_COUNT %d' % len(t.quiesce),
          '#define CB_QUIESCE_STEPS %s' % ', '.join('{ %d, %d }' % (q['pin'], q['level'])
                                                     for q in t.quiesce),
          '']
    if t.geometry:
        g = t.geometry
        L += ['// Flash geometry: targets/%s%s.' % (
                  g['table'], ', ExpressLRS %s\'s own values' % t.release if g['source'] else ''),
              '#define CB_APP_SLOT_SIZE 0x%X' % g['app_slot']]
    else:
        L.append('// Flash geometry: ABSENT -- %s.' % t.geometry_note)
    if t.reserved:
        L += ['', '// Reserved for the bridge\'s own allocations only: %s -- %s.'
              % (' '.join(str(p) for p in t.reserved), t.reserved_reason)]
    L.append('')
    return '\n'.join(L)


def render_selection(names):
    L = ['// GENERATED by scripts/gen_target.py -- DO NOT EDIT.',
         '// Selects the target header for the build\'s CB_TARGET_<IDENTITY>, which',
         '// scripts/pio_gen_target.py defines from the env\'s custom_cb_target.',
         '#pragma once', '']
    for i, n in enumerate(sorted(names)):
        L.append('#%s defined(CB_TARGET_%s)' % ('if' if i == 0 else 'elif', n.upper()))
        L.append('#include "generated/target_%s.h"' % n)
    L += ['#else',
          '#error "No CB_TARGET_* defined: the env names no custom_cb_target with a targets/ file."',
          '#endif', '']
    return '\n'.join(L)


def render_provenance(t, header_text):
    vend = t.upstream
    art = lambda o: {'path': o, 'sha256': vend.digest('artifact', o)}
    with open(os.path.join(TARGETS, t.name + '.json'), 'rb') as fh:
        spec_bytes = fh.read()
    if t.geometry:
        with open(os.path.join(TARGETS, t.geometry['table']), 'rb') as fh:
            table_bytes = fh.read()
    doc = {
        '//': 'GENERATED by scripts/gen_target.py -- DO NOT EDIT.',
        'target': t.name,
        'display_name': t.display_name,
        'class': t.cls,
        'class_reason': t.class_reason,
        'build_time_eligibility': {'unsupported_because': t.ineligible} if t.ineligible
                                  else 'the eligibility items a build can check are met',
        'upstream': {
            'release': t.release,
            'commit': vend.manifest['commit'],
            'artifact': vend.manifest['artifact'],
            'product_mapping': t.product and dict(art(ARTIFACT_HARDWARE + 'targets.json'),
                                                  product=t.product, product_name=t.product_name),
            'layout': art(ARTIFACT_HARDWARE + t.layout),
            'overlay': t.overlay,
            'build_definition': {'env': t.build_def['env'], 'chain': t.build_def['chain'],
                                 'hardware_target_name': t.elrs_name,
                                 'files': [{'path': f, 'sha256': vend.digest('tag', f)}
                                           for f in t.build_def['files']]},
            'field_table': {'path': 'src/lib/OPTIONS/hardware.cpp',
                            'sha256': vend.digest('tag', 'src/lib/OPTIONS/hardware.cpp')},
        },
        'platform': {'mcu': t.mcu,
                     'board': t.board, 'upstream_board': t.build_def['board'],
                     'f_cpu': t.f_cpu, 'upstream_f_cpu': t.build_def['f_cpu'],
                     'run_cpu_mhz': t.run_cpu_mhz,
                     'serial_update_slave': t.slave and {
                         'source': 'ExpressLRS src/lib/SerialUpdate, vendored in platform/SerialRestore',
                         'flash_max': t.slave['flash_max'],
                         'security_info': list(t.slave['security_info'])
                                          if t.slave['security_info'] else None},
                     'divergences': t.divergences},
        'geometry': ({'table': 'targets/' + t.geometry['table'],
                      'sha256': sha256(table_bytes),
                      'app_slot': t.geometry['app_slot'],
                      'source': t.geometry['source'] and art(t.geometry['source'])}
                     if t.geometry else {'absent': t.geometry_note}),
        'extensions': {'file': t.file, 'sha256': sha256(spec_bytes),
                       'data': t.extensions},
        'output': {'path': 'include/generated/target_%s.h' % t.name,
                   'sha256': sha256(header_text.encode())},
    }
    return json.dumps(doc, indent=2) + '\n'
