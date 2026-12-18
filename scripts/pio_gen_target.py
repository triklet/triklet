import os
import sys

Import("env")  # noqa: F821

ROOT = env.subst("$PROJECT_DIR")  # noqa: F821
ENV = env["PIOENV"]  # noqa: F821


def fail(msg):
    sys.stderr.write("pio_gen_target: %s\n" % msg)
    env.Exit(1)  # noqa: F821


target = env.GetProjectOption("custom_cb_target", None)  # noqa: F821
if not target:
    fail("env %s has no custom_cb_target" % ENV)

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

_match_source_files = env.MatchSourceFiles  # noqa: F821


def _match_without_env_filter(e, src_dir, src_filter=None, src_exts=None):
    if os.path.basename(os.path.normpath(e.subst(src_dir))) == ".dummy":
        src_filter = None
    return _match_source_files(src_dir, src_filter, src_exts)


env.AddMethod(_match_without_env_filter, "MatchSourceFiles")  # noqa: F821
