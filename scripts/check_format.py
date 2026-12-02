#!/usr/bin/env python3
"""Every first-party C and C++ file is formatted by the repository's .clang-format.

The generated headers and the source vendored from ExpressLRS keep their own form.
clang-format's output differs between releases, so the check runs one release
and refuses any other.

    python scripts/check_format.py         # exit 0 clean, 1 a finding
    python scripts/check_format.py --fix   # format the files in place
"""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VERSION = '19.1.7'
EXTS = ('.c', '.cpp', '.h', '.hpp')
SKIPPED = ('include/generated/', 'platform/SerialRestore/')


def checked(path):
    return path.endswith(EXTS) and not path.startswith(SKIPPED)


def tracked_sources():
    out = subprocess.run(['git', 'ls-files', '-z'], cwd=ROOT, capture_output=True, text=True, check=True).stdout
    return sorted(p for p in out.split('\0') if p and checked(p))


def installed_version():
    try:
        out = subprocess.run(['clang-format', '--version'], capture_output=True, text=True).stdout
    except FileNotFoundError:
        return None
    m = re.search(r'version (\d+\.\d+\.\d+)', out)
    return m.group(1) if m else None


def main(argv):
    found = installed_version()
    if found != VERSION:
        print(f'check_format: needs clang-format {VERSION}, found {found or "none"} '
              f'(pip install clang-format=={VERSION})')
        return 1
    files = tracked_sources()
    mode = ['-i'] if '--fix' in argv else ['--dry-run', '--Werror']
    failed = set()
    for i in range(0, len(files), 100):
        r = subprocess.run(['clang-format', *mode, *files[i:i + 100]], cwd=ROOT, capture_output=True, text=True)
        for line in r.stderr.splitlines():
            m = re.match(r'(.+?):\d+:\d+: (?:error|warning):', line)
            if m:
                failed.add(os.path.relpath(os.path.join(ROOT, m.group(1)), ROOT).replace(os.sep, '/'))
    for path in sorted(failed):
        print(f'::error file={path},title=Format::{path} is not formatted by .clang-format')
    print(f'check_format: {len(files)} files, {len(failed)} not formatted')
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
