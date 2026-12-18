import os
import subprocess

UNKNOWN = 'unknown'


def _git(root, *args):
    try:
        out = subprocess.run(('git',) + args, cwd=root, capture_output=True, text=True, check=False)
    except OSError:
        return None
    return out.stdout if out.returncode == 0 else None


def commit_string(root, git=_git):
    out = git(root, 'describe', '--always', '--abbrev=7', '--dirty=+', '--exclude', '*')
    return out.strip() if out and out.strip() else UNKNOWN


def header_text(commit):
    return ('// Written by scripts/pio_version.py for this build. Not committed.\n'
            '#pragma once\n'
            '\n'
            '#define CB_BUILD_COMMIT "%s"\n' % commit)


def write_if_changed(path, text):
    try:
        with open(path, encoding='utf-8', newline='') as fh:
            if fh.read() == text:
                return False
    except OSError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8', newline='\n') as fh:
        fh.write(text)
    return True
