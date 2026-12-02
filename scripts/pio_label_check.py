"""PlatformIO post-script: fail the build when the image names another commit.

scripts/pio_version.py tells the image which commit it is built from, through a
header. Should a change to that header ever stop recompiling the file that
reads it, the image would keep an older commit's label and nothing else would
notice: the gate builds from clean directories. So every build reads the label
out of the finished program and compares it with the commit in that header.

It runs before the .bin is made, so an upload never writes a mislabelled image,
and on every build, since a stale label is one where nothing was recompiled.
"""
import os
import re

Import("env")  # noqa: F821  -- injected by PlatformIO

ROOT = env.subst("$PROJECT_DIR")  # noqa: F821
VERSION_RE = re.compile(r'^#define CB_VERSION "([^"]+)"', re.M)
COMMIT_RE = re.compile(r'^#define CB_BUILD_COMMIT "([^"]*)"', re.M)


def _define(path, pattern):
    with open(path, encoding="utf-8") as fh:
        return pattern.search(fh.read()).group(1)


def check_label(target, source, env):
    version = _define(os.path.join(ROOT, "include", "releaseVersion.h"), VERSION_RE)
    # The header, not the commit pio_version.py computed: a targetgen stage has
    # no git, and its own script writes the header again with the project's commit.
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


# An env with a custom sdkconfig builds twice: a first pass compiles the IDF
# libraries and links a bare IDF program with none of ours in it, then runs a
# nested `pio run` that builds the real image. The platform marks the first
# pass "Build"; the check belongs to the nested one, whose exit code the first
# pass returns.
if env.subst("$ARDUINO_LIB_COMPILE_FLAG") != "Build":  # noqa: F821
    program = env.File(env.subst("$PROGPATH"))  # noqa: F821
    label = env.AlwaysBuild(env.Alias(  # noqa: F821
        "cb_label_check", program, env.VerboseAction(check_label, "Checking the image's commit label")))  # noqa: F821
    # Order only: the check runs first, and the .bin is not remade because of it.
    env.Requires(env.File(env.subst("$BUILD_DIR/${PROGNAME}.bin")), label)  # noqa: F821
