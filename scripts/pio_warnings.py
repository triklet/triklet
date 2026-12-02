"""PlatformIO pre-script: this project's warning policy, on this project's code.

build_flags reach every file an image compiles: the Arduino core, the IDF
headers, the pinned libraries. Their authors build them under their own policy,
so ours raised warnings in code we do not maintain (the C3 flash HAL headers
through the core's Esp.cpp, a hidden virtual between the core's Print and
NimBLE's stream) and could fix none of them. The framework's flags in turn
reached ours: its -Wno-sign-compare and -Wno-unused-parameter came after our
-Wextra, so neither check ever ran on a device build.

So the policy is applied here instead, to the files under src/, lib/, platform/
and app/ alone: every warning, and a warning fails the build. Such a file also
includes every directory outside those and include/ as a system directory, the
way a compiler treats the C library's headers, so a third-party header it
includes is not reported against it. Those directories stay on CPPPATH as well,
since SCons looks for a file's headers only there: a header it misses, such as
the generated build_commit.h, recompiles nothing when it changes. GCC ignores
the -I for a directory also given as -isystem. A diagnostic added without
deciding its pattern (-Wswitch) and a function that can fall off its end
(-Wreturn-type) fail the build by the same rule. The framework's own -W flags
are dropped from these files, -Wno-error=* among them, so nothing it relaxes
for its code relaxes ours.

Source copied verbatim from upstream is not ours to change, so it compiles as
the framework compiles it: a file is upstream's when the UPSTREAM.md of its
module lists its digest (platform/SerialRestore, ExpressLRS 4.1.0's esptool
stub, warns on two signed compares and two unused parameters).
"""
import glob
import os
import re

Import("env")  # noqa: F821  -- injected by PlatformIO

POLICY = ["-Wall", "-Wextra", "-Werror"]

config = env.GetProjectConfig()  # noqa: F821
SRC_DIR, LIB_DIR, INCLUDE_DIR = (
    os.path.normcase(os.path.abspath(env.subst(config.get("platformio", d))))  # noqa: F821
    for d in ("src_dir", "lib_dir", "include_dir")
)
# The platform and core modules, outside lib_dir
OURS = [SRC_DIR, LIB_DIR] + [
    os.path.normcase(os.path.join(env.subst("$PROJECT_DIR"), d)) for d in ("platform", "app")  # noqa: F821
]
OWN_INCLUDES = OURS + [INCLUDE_DIR]

# A digest row of UPSTREAM.md: | `file` | `sha256` |
DIGEST_ROW = re.compile(r"^\|\s*`([^`]+)`\s*\|\s*`[0-9a-f]{64}`\s*\|", re.M)


def _upstream():
    files = set()
    for record in (r for d in OURS for r in glob.glob(os.path.join(d, "*", "UPSTREAM.md"))):
        with open(record, encoding="utf-8") as fh:
            for name in DIGEST_ROW.findall(fh.read()):
                files.add(os.path.normcase(os.path.join(os.path.dirname(record), name)))
    return files


UPSTREAM = _upstream()


def _under(path, roots):
    path = os.path.normcase(path)
    return any(path == r or path.startswith(r + os.sep) for r in roots)


def _abspath(env, entry):
    return entry.get_abspath() if hasattr(entry, "get_abspath") else env.Dir(env.subst(entry)).get_abspath()


def ours(env, node):
    path = node.srcnode().get_abspath()
    if not _under(path, OURS) or os.path.normcase(path) in UPSTREAM:
        return node
    flags = [f for f in env.get("CCFLAGS", []) if not str(f).startswith("-W")]
    for entry in env.get("CPPPATH", []):
        path = _abspath(env, entry)
        if not _under(path, OWN_INCLUDES):
            flags += ["-isystem", path]
    return env.Object(node, CCFLAGS=flags + POLICY)


env.AddBuildMiddleware(ours)  # noqa: F821
