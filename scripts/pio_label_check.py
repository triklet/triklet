import os
import re

Import("env")  # noqa: F821

ROOT = env.subst("$PROJECT_DIR")  # noqa: F821
VERSION_RE = re.compile(r'^#define CB_VERSION "([^"]+)"', re.M)
COMMIT_RE = re.compile(r'^#define CB_BUILD_COMMIT "([^"]*)"', re.M)


def _define(path, pattern):
    with open(path, encoding="utf-8") as fh:
        return pattern.search(fh.read()).group(1)


def check_label(target, source, env):
    version = _define(os.path.join(ROOT, "include", "releaseVersion.h"), VERSION_RE)
    commit = _define(os.path.join(env.subst("$BUILD_DIR"), "cb_build", "build_commit.h"), COMMIT_RE)
    expected = "%s (%s)" % (version, commit)
    with open(source[0].get_abspath(), "rb") as fh:
        program = fh.read()
    if expected.encode("ascii") in program:
        return 0
    found = re.findall(re.escape(version).encode("ascii") + rb" \([^)]{1,16}\)", program)
    print("Error: the image is labelled %s, not %s; delete .pio/build/%s and build again" % (
        ", ".join(sorted({f.decode("ascii", "replace") for f in found})) or "nothing", expected,
        env.subst("$PIOENV")))
    return 1


if env.subst("$ARDUINO_LIB_COMPILE_FLAG") != "Build":  # noqa: F821
    program = env.File(env.subst("$PROGPATH"))  # noqa: F821
    label = env.AlwaysBuild(env.Alias(  # noqa: F821
        "cb_label_check", program, env.VerboseAction(check_label, "Checking the image's commit label")))  # noqa: F821
    env.Requires(env.File(env.subst("$BUILD_DIR/${PROGNAME}.bin")), label)  # noqa: F821
