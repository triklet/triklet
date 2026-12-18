import os
import sys

Import("env")  # noqa: F821

ROOT = env.subst("$PROJECT_DIR")  # noqa: F821
OUT_DIR = os.path.join(env.subst("$BUILD_DIR"), "cb_build")  # noqa: F821

sys.path.insert(0, os.path.join(ROOT, "scripts"))
import build_commit  # noqa: E402

commit = build_commit.commit_string(ROOT)
build_commit.write_if_changed(os.path.join(OUT_DIR, "build_commit.h"), build_commit.header_text(commit))
env.Append(CPPPATH=[OUT_DIR])  # noqa: F821
