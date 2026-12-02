"""Name the commit a firmware image is built from.

The version is kept by hand in include/releaseVersion.h. This supplies the other half
of what the Setup page shows: the short commit hash, with a '+'
when the tracked tree differs from that commit. It is written to a header in
the build directory, never into the source tree, because it changes with every
commit and a committed copy would always be one commit behind.
"""
import os
import subprocess

# Shown where git cannot answer: a source archive, or no git on the path.
UNKNOWN = 'unknown'


def _git(root, *args):
    try:
        out = subprocess.run(('git',) + args, cwd=root, capture_output=True, text=True, check=False)
    except OSError:
        return None
    return out.stdout if out.returncode == 0 else None


def commit_string(root, git=_git):
    """The short hash of HEAD, and '+' if a tracked file differs from it."""
    # One call. Every tag is excluded, so --always answers with the hash alone.
    # --dirty looks at tracked files only: the tree holds bench images and
    # logs, and none of them reaches the image.
    out = git(root, 'describe', '--always', '--abbrev=7', '--dirty=+', '--exclude', '*')
    return out.strip() if out and out.strip() else UNKNOWN


def header_text(commit):
    return ('// Written by scripts/pio_version.py for this build. Not committed.\n'
            '#pragma once\n'
            '\n'
            '#define CB_BUILD_COMMIT "%s"\n' % commit)


def write_if_changed(path, text):
    """Write the header only when it differs, so an unchanged commit rebuilds nothing."""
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
