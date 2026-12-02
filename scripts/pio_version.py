"""PlatformIO pre-script: tell the image which commit it is built from.

Writes build_commit.h into the build directory and puts that directory on the
include path. A header rather than a -D, so that a new commit recompiles the one
file that includes it instead of every object in the image. scripts/pio_label_check.py
then checks that the finished image carries the commit in that header.
"""
import os
import sys

Import("env")  # noqa: F821  -- injected by PlatformIO

ROOT = env.subst("$PROJECT_DIR")  # noqa: F821
OUT_DIR = os.path.join(env.subst("$BUILD_DIR"), "cb_build")  # noqa: F821

sys.path.insert(0, os.path.join(ROOT, "scripts"))
import build_commit  # noqa: E402

commit = build_commit.commit_string(ROOT)
build_commit.write_if_changed(os.path.join(OUT_DIR, "build_commit.h"), build_commit.header_text(commit))
env.Append(CPPPATH=[OUT_DIR])  # noqa: F821
