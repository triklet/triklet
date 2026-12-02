"""PlatformIO pre-script: compile the targets, select one, and hold the env to it.

Defines CB_TARGET_<IDENTITY> from custom_cb_target, which the generated
include/generated/target.h selects on, so the name is written once.

Applies the target's partition table to the build, and refuses an env
whose board or CPU clock is not the target's: platformio.ini names the board only
because PlatformIO resolves it, and the clock with it, before this runs, and the
target file is the authority.

Wraps the Bluetooth controller's start-up call for a target whose controller
takes its modem sleep there (CB_BLE_SLEEP_AT_INIT), in an env that builds the
BLE central (CB_CAMERA): the wrapper is in platform/Ble/BleCentral.cpp under the
same two conditions, and either one without the other fails the link.

Keeps an env's build_src_filter out of pioarduino's IDF library pass, which
compiles its own sketch from .dummy/ under the same filter (see the end).
"""
import os
import sys

Import("env")  # noqa: F821  -- injected by PlatformIO

ROOT = env.subst("$PROJECT_DIR")  # noqa: F821
ENV = env["PIOENV"]  # noqa: F821


def fail(msg):
    sys.stderr.write("pio_gen_target: %s\n" % msg)
    env.Exit(1)  # noqa: F821


target = env.GetProjectOption("custom_cb_target", None)  # noqa: F821
if not target:
    fail("env %s has no custom_cb_target" % ENV)

# Import rather than spawn: sys.executable is the interpreter already running this.
sys.path.insert(0, os.path.join(ROOT, "scripts"))
import gen_target  # noqa: E402
import target_model  # noqa: E402

if gen_target.main([]) != 0:
    fail("gen_target.py failed")

try:
    t = target_model.compile_named(target)
except target_model.TargetError as exc:
    fail("env %s: %s" % (ENV, exc))

env.Append(CPPDEFINES=[("CB_TARGET_%s" % target.upper(), 1)])  # noqa: F821

board = env.subst("$BOARD")  # noqa: F821
f_cpu = env.BoardConfig().get("build.f_cpu", None)  # noqa: F821
if board != t.board or f_cpu != t.f_cpu:
    fail("env %s builds %s at %s; targets/%s.json resolves %s at %s"
         % (ENV, board, f_cpu, target, t.board, t.f_cpu))

if t.geometry:
    if env.GetProjectOption("board_build.partitions", None):  # noqa: F821
        fail("env %s sets board_build.partitions; targets/%s.json's geometry is the "
             "authority" % (ENV, target))
    env.BoardConfig().update("build.partitions", "targets/%s" % t.geometry["table"])  # noqa: F821

flags = env.GetProjectOption("build_flags", "")  # noqa: F821
if not isinstance(flags, str):
    flags = " ".join(flags)
if t.ble_sleep_at_init and "CB_CAMERA" in flags:
    env.Append(LINKFLAGS=["-Wl,--wrap=esp_bt_controller_init"])  # noqa: F821

# The custom_sdkconfig build rebuilds the IDF libraries on a fresh framework
# (always, on a CI runner) by compiling pioarduino's own sketch from .dummy/,
# and it matches that directory with the env's build_src_filter: a spike env's
# "+<../spike/x.cpp>" resolves from .dummy/ too, so the spike's setup() and
# loop() link against the sketch's. That pass gets the default filter, as an
# env with no filter does; the image's own pass is untouched.
_match_source_files = env.MatchSourceFiles  # noqa: F821


def _match_without_env_filter(e, src_dir, src_filter=None, src_exts=None):
    if os.path.basename(os.path.normpath(e.subst(src_dir))) == ".dummy":
        src_filter = None
    return _match_source_files(src_dir, src_filter, src_exts)


env.AddMethod(_match_without_env_filter, "MatchSourceFiles")  # noqa: F821
