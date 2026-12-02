#!/usr/bin/env python3
"""Fetch the pinned ExpressLRS files into .cache/ and verify them.

Any target build does this itself on first use (scripts/target_model.py); this is
the same step on its own, for CI and for a checkout about to go offline. Each
file named in targets/upstream/elrs-<release>/MANIFEST.json is taken from its
origin -- the release tag's commit, or the release's firmware.zip -- and must
match its recorded SHA-256 or nothing is written.

    python scripts/fetch_elrs.py [--release 4.1.0]

Exit codes: 0 every file present and verified, 2 a fetch or a digest failed.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import target_model  # noqa: E402


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--release', default=target_model.RELEASE)
    a = ap.parse_args(argv)
    try:
        up = target_model.Upstream(a.release)
    except target_model.TargetError as exc:
        print('fetch_elrs: %s' % exc, file=sys.stderr)
        return 2
    print('fetch_elrs: %d ExpressLRS %s files verified in %s (%d fetched)'
          % (len(up.files), a.release, target_model.rel(up.dir), up.fetched))
    return 0


if __name__ == '__main__':
    sys.exit(main())
