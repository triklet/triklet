import glob
import os
import re

Import("env")  # noqa: F821

POLICY = ["-Wall", "-Wextra", "-Werror"]

config = env.GetProjectConfig()  # noqa: F821
SRC_DIR, LIB_DIR, INCLUDE_DIR = (
    os.path.normcase(os.path.abspath(env.subst(config.get("platformio", d))))  # noqa: F821
    for d in ("src_dir", "lib_dir", "include_dir")
)
OURS = [SRC_DIR, LIB_DIR] + [
    os.path.normcase(os.path.join(env.subst("$PROJECT_DIR"), d)) for d in ("platform", "app")  # noqa: F821
]
OWN_INCLUDES = OURS + [INCLUDE_DIR]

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
