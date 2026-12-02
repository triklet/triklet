#!/usr/bin/env python3
"""Every product image carries its own target marker once, and no other target's.

The update's target check finds the marker in the upload stream, so an
image without one could never be told from a foreign image. Checked in the built
firmware.bin, not in the source: what matters is that the linker kept it.

    python scripts/check_marker.py --env superd

And it presents its hardware's ExpressLRS target identity, and only that: the
image of an ELRS-derived target holds
ExpressLRS's prefix followed by a name exactly once, the name is the target's
upstream hardware-target name, and the ExpressLRS updater's own scan, run over
the image as that updater runs it, finds it; so an ExpressLRS receiver of that
target installs the image with no prompt. A dedicated target's image holds no
such sequence.

A bench or spike image (an env with its own build_src_filter) is not a product
image and is reported out of scope. Exit 0 ok, 1 a product image lacks its marker
or names its ExpressLRS target other than as above.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import target_model  # noqa: E402

# ExpressLRS's prefix (4.1.0, src/lib/OPTIONS/options.cpp, target_name).
ELRS_PREFIX = bytes([0xBE, 0xEF, 0xCA, 0xFE])


def elrs_identities(data):
    """[(offset, name)] for each place the image names a target as ExpressLRS does."""
    return [(at - len(ELRS_PREFIX), name.decode('ascii'))
            for at, name in target_model.names_behind(ELRS_PREFIX, data)]


def elrs_updater_accepts(data, name):
    """True when ExpressLRS 4.1.0's Wi-Fi updater, offered `data`, finds the
    target `name` and installs with no prompt. Its scan, as written
    (src/lib/WIFI/devWIFI.cpp, WebUploadDataHandler): it matches the whole of
    target_name, the prefix, the name and the NUL (options.cpp, sizeof), one
    byte at a time, and a byte that breaks a partial match starts it over
    without being tried as the first byte again. A gzipped image (first byte
    0x1F) is taken unscanned; a bridge image is never one."""
    want = ELRS_PREFIX + name.encode('ascii') + b'\0'
    if data[:1] == b'\x1F':
        return True
    pos = 0
    for b in data:
        if b == want[pos]:
            pos += 1
            if pos >= len(want):
                return True
        else:
            pos = 0
    return False


def elrs_problem(data, elrs_name):
    """None when `data` presents the ExpressLRS identity its target should:
    exactly one, naming `elrs_name`, that the updater finds, or none when
    `elrs_name` is None (a dedicated target). Otherwise what is wrong."""
    named = elrs_identities(data)
    if elrs_name is None:
        if named:
            return 'names %s as ExpressLRS does, a dedicated target names none' % (
                ', '.join('%s at 0x%X' % (n, at) for at, n in named))
        return None
    names = [n for _, n in named]
    if names != [elrs_name]:
        return ('names %r as ExpressLRS does, expected exactly %r'
                % (names, elrs_name))
    if not elrs_updater_accepts(data, elrs_name):
        return ('names %s at 0x%X, but the ExpressLRS updater\'s scan does not find it'
                % (elrs_name, named[0][0]))
    return None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--env', action='append', dest='envs', required=True)
    a = ap.parse_args(argv)
    cfg = target_model.read_ini(os.path.join(target_model.ROOT, 'platformio.ini'))
    failed = False
    for env in a.envs:
        section = 'env:%s' % env
        target = target_model.ini_get(cfg, section, 'custom_cb_target')
        if not target or target_model.ini_get(cfg, section, 'build_src_filter'):
            print('check_marker: %s is not a product image; out of scope' % env)
            continue
        try:
            compiled = target_model.compile_all()
        except target_model.TargetError as exc:
            print('::error title=Target marker::%s: %s' % (env, exc))
            failed = True
            continue
        markers = {n: t.marker + b'\0' for n, t in compiled.items()}
        if target not in markers:
            print('::error title=Target marker::%s names no targets/%s.json' % (env, target))
            failed = True
            continue
        image = os.path.join(target_model.ROOT, '.pio', 'build', env, 'firmware.bin')
        if not os.path.isfile(image):
            print('check_marker: %s NOT BUILT -- nothing to check' % env)
            failed = True
            continue
        with open(image, 'rb') as fh:
            data = fh.read()
        own = data.count(markers[target])
        others = sorted(n for n, m in markers.items() if n != target and m in data)
        elrs_name = compiled[target].elrs_name
        problem = elrs_problem(data, elrs_name)
        if problem:
            print('::error title=Target marker::%s %s' % (env, problem))
            failed = True
        if own != 1 or others:
            print('::error title=Target marker::%s carries its %s marker %d time(s)%s'
                  % (env, target, own, '' if not others else ', and the marker of ' + ', '.join(others)))
            failed = True
        elif not problem:
            print('check_marker: %s carries the %s marker once, at 0x%X; %s'
                  % (env, target, data.find(markers[target]),
                     'no ExpressLRS identity' if elrs_name is None else
                     'ExpressLRS identity %s once, at 0x%X, found by its updater'
                     % (elrs_name, data.find(ELRS_PREFIX + elrs_name.encode('ascii')))))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
