import hashlib
import json
import struct

PRODUCT_LEN, DEVICE_LEN, OPTIONS_LEN, LAYOUT_LEN = 128, 16, 512, 2048
ELRS_PREFIX = b'\xBE\xEF\xCA\xFE'

FORMAT = 'elrs-unified-1'

OPTION_ORDER = ('uid', 'wifi-ssid', 'wifi-password', 'wifi-on-interval', 'tlm-interval', 'fan-runtime',
                'is-airport', 'rcvr-uart-baud', 'lock-on-first-connection', 'domain', 'flash-discriminator')


class AssemblyError(ValueError):
    pass


def encode(obj):
    return json.JSONEncoder().encode(obj)


def uid(phrase):
    parts = [int(p) if p.isdigit() else -1 for p in phrase.split(',')]
    if 4 <= len(parts) <= 6 and all(0 <= p < 256 for p in parts):
        return [0] * (6 - len(parts)) + parts
    return list(hashlib.md5(('-DMY_BINDING_PHRASE="' + phrase + '"').encode()).digest()[0:6])


def firmware_end(data):
    if len(data) < 24:
        raise AssemblyError('the firmware is %d bytes, shorter than an image header' % len(data))
    magic, segments = struct.unpack_from('<BB', data, 0)
    if magic != 0xE9:
        raise AssemblyError('the firmware does not start with the ESP image magic')
    if segments == 2:
        raise AssemblyError('the firmware has two segments, an ESP8285 image')
    pos = 24
    for _ in range(segments):
        if pos + 8 > len(data):
            raise AssemblyError('the firmware ends inside its segment table')
        _, size = struct.unpack_from('<II', data, pos)
        pos += 8 + size
    if pos > len(data):
        raise AssemblyError('the firmware ends inside its last segment')
    return ((pos + 16) & ~15) + 32


def options_json(options, discriminator):
    unknown = sorted(set(options) - set(OPTION_ORDER))
    if unknown:
        raise AssemblyError('option(s) %s are not ones ExpressLRS reads' % ', '.join(unknown))
    if not 1 <= discriminator < 2 ** 32:
        raise AssemblyError('the flash discriminator %r is not in 1..2^32-1' % discriminator)
    ordered = {k: options[k] for k in OPTION_ORDER if k in options}
    ordered['flash-discriminator'] = discriminator
    return encode(ordered)


def merged(layout, overlay):
    hardware = dict(layout)
    hardware.update(overlay or {})
    return hardware


def _field(text, width, what, truncate):
    raw = text.encode()
    if len(raw) > width and not truncate:
        raise AssemblyError('the %s is %d bytes, over its %d' % (what, len(raw), width))
    return (raw + b'\0' * width)[:width]


def assemble(firmware, product_name, device_name, options, layout, overlay=None, discriminator=1,
             prior_target_name=None):
    end = firmware_end(firmware)
    hardware = merged(layout, overlay)
    block = (_field(product_name, PRODUCT_LEN, 'product name', True)
             + _field(device_name, DEVICE_LEN, 'device name', True)
             + _field(options_json(options, discriminator), OPTIONS_LEN, 'options JSON', False)
             + _field(encode(hardware), LAYOUT_LEN, 'layout JSON', False))
    if prior_target_name:
        block += ELRS_PREFIX + prior_target_name.upper().encode() + b'\0'
    head = firmware[:end] + b'\0' * max(0, end - len(firmware))
    return head + block + firmware[end + len(block):]


def decode(image):
    fields = struct.unpack_from('%ds%ds%ds%ds' % (PRODUCT_LEN, DEVICE_LEN, OPTIONS_LEN, LAYOUT_LEN),
                                image, firmware_end(image))
    product, device, options, layout = (f.split(b'\0', 1)[0].decode() for f in fields)
    return {'product_name': product, 'device_name': device,
            'options': json.loads(options), 'layout': json.loads(layout) if layout else None}
