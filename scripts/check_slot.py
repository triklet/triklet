"""The production image fits ONE OTA application slot.

Evaluated against a slot in the target's own partition table, never against
total flash capacity, and computed here rather than read off a percentage
nobody has to read.

**The target is the authority.** targets/<target>.json names the table
(production flash geometry is a target property), the target compiler
holds it to ExpressLRS's own values where the hardware is ELRS-derived
(scripts/target_model.py), the pre-script applies it to the build, and this tool
follows the same chain end to end:

    targets/<t>.json  geometry.table
      -> targets/<the file it names>          the slot size comes from here
      -> .pio/build/<env>/partitions.bin      what the build ACTUALLY produced
      -> .pio/build/<env>/firmware.bin        what has to fit one slot of it

Checking the built binary is the point rather than a flourish. Reading the
descriptor and the CSV alone would prove the tool and the build agree about a
filename; comparing the table the build emitted proves the image was linked
against the geometry the target declares, which is the thing this check is about.

PlatformIO already refuses to link an app larger than the slot, so this is not
the only net -- but it is the one that is written down, and it differs in three
ways that matter:

  * the slot size comes from the file the descriptor names, not from a board
    manifest a framework package owns;
  * it checks the table's own structure -- two application slots, equal in
    size, contiguous, non-overlapping -- which nothing else does;
  * it states the figure and the spare, so a release record carries a number
    rather than a build that happened not to fail.

The second application slot is update capacity and is never counted as
spare application capacity: an image that fits only by borrowing from app1 has
nowhere to roll back to.

A target that declines partition_table is not a target that passed: it is
INCOMPLETE, reported under its own heading and never folded into the
checked ones. Ordinary CI continues anyway, because a second platform's absent
hardware should not fail the first platform's build; --strict is the gate for
when that hardware exists.

    python scripts/check_slot.py               every target env, as found
    python scripts/check_slot.py --env superd  just one
    python scripts/check_slot.py --strict      a target with no production
                                               geometry is an error

Exit 0 clean, 1 a failed check, 2 something could not be read.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import target_model  # noqa: E402

ROOT = target_model.ROOT


def is_bench(cfg, section):
    """A bench image keeps the table the receiver firmware was flashed with, so
    the target's production geometry is not what it carries."""
    for s in target_model.ini_chain(cfg, section):
        if "CB_MAINT_BENCH" in (cfg.get(s, "build_flags", fallback="") or ""):
            return True
    return False


def built_app_rows(path):
    """App rows of (label, offset, size) from a built partitions.bin."""
    with open(path, "rb") as fh:
        rows = target_model.parse_partition_bin(fh.read())
    return sorted((n, o, z) for n, kind, _, o, z in rows if kind == 0)


def check_table(rows):
    """Structural findings in the table itself."""
    findings = []
    apps = [r for r in rows if r[1] == "app"]   # the compiler refuses a table with none
    sizes = {r[4] for r in apps}
    if len(apps) == 1:
        findings.append("one application slot only: a field update has nowhere "
                        "to roll back to")
    elif len(apps) == 2:
        if len(sizes) != 1:
            findings.append("the two application slots differ in size (%s): an "
                            "update writing the smaller one may not fit"
                            % ", ".join(str(s) for s in sorted(sizes)))
        first, second = sorted(apps, key=lambda r: r[3])
        if first[3] + first[4] != second[3]:
            findings.append("the application slots are not contiguous: %s ends "
                            "at 0x%X and %s begins at 0x%X"
                            % (first[0], first[3] + first[4], second[0], second[3]))
    else:
        findings.append("%d application slots; the criterion assumes one "
                        "in use and one for rollback" % len(apps))

    ordered = sorted(rows, key=lambda r: r[3])
    for a, b in zip(ordered, ordered[1:]):
        if a[3] + a[4] > b[3]:
            findings.append("%s overruns %s (0x%X > 0x%X)"
                            % (a[0], b[0], a[3] + a[4], b[3]))
    return findings


def check_env(cfg, env):
    """Returns (status, line, detail).

    status is one of:
      'ok'    checked against the slot the descriptor names, and it fits
      'fail'  checked and something is wrong -- over the slot, a bad table, a
              build that used a different table, or no image to check at all
      'bench' a bench image, out of scope: it keeps the table the receiver
              firmware was flashed with
      'open'  a target that declares no production geometry, so there is no
              slot here to check against. INCOMPLETE, not a pass.

    Escalating 'open' to a failure is the caller's policy (--strict), not this
    function's, so it is not passed the flag.
    """
    section = "env:%s" % env
    target = target_model.ini_get(cfg, section, "custom_cb_target")
    if not target:
        return ("bench", "%-18s no custom_cb_target: not a target build" % env, None)

    try:
        t = target_model.compile_named(target)
    except target_model.TargetError as exc:
        return ("fail", "  %-16s %s" % (env, exc), None)

    if is_bench(cfg, section):
        return ("bench", "%-18s %s" % (
            env, t.geometry["table"] if t.geometry else "the board manifest's"), None)

    # The target is the authority, so an absent geometry is the target
    # saying it has none yet -- a statement, not a gap to be filled in from
    # whatever the board manifest inherits.
    if t.geometry is None:
        return ("open", "%-18s %s" % (env, t.geometry_note), None)
    table, rows = t.geometry["table"], t.geometry["rows"]

    # An env that also names a table is the ambiguity the target's geometry
    # exists to remove. The pre-script refuses to build it; say so here too,
    # because this tool is also run against trees that have not been built.
    ini_table = target_model.ini_get(cfg, section, "board_build.partitions")
    naming = None
    if ini_table:
        naming = ("platformio.ini also sets board_build.partitions=%s; the "
                  "target's geometry is the authority" % ini_table)

    findings = check_table(rows)
    # The criterion is the slot an update actually writes, so the smallest.
    slot = t.geometry["app_slot"]

    # A gate that could not run is not a gate that passed, so this is a failure
    # rather than a quiet skip: the image is what the check is about.
    build = os.path.join(ROOT, ".pio", "build", env)
    image = os.path.join(build, "firmware.bin")
    if not os.path.isfile(image):
        return ("fail", "  %-16s NOT BUILT -- nothing to check. Run: pio run -e %s"
                        % (env, env), None)

    # The end of the chain: the table the build EMITTED, against the one the
    # descriptor names. Without this the tool would only prove that it and the
    # build agree about a filename, and the image could still have been linked
    # against a geometry the target never declared.
    built = os.path.join(build, "partitions.bin")
    if not os.path.isfile(built):
        findings.append("no partitions.bin in %s: the build emitted no table to "
                        "check the descriptor against"
                        % target_model.rel(build))
    else:
        want = sorted((r[0], r[3], r[4]) for r in rows if r[1] == "app")
        got = built_app_rows(built)
        if want != got:
            findings.append("the built table does not match %s: the target says "
                            "%s, the build emitted %s"
                            % (table,
                               ", ".join("%s@0x%X+0x%X" % w for w in want),
                               ", ".join("%s@0x%X+0x%X" % g for g in got)))

    size = os.path.getsize(image)
    spare = slot - size
    line = ("  %-16s %-32s %9d %9d %10d   %s"
            % (env, table, slot, size, spare, "OK" if spare >= 0 else "OVER"))

    detail = list(findings)
    if naming:
        detail.append(naming)
    status = "ok" if spare >= 0 and not detail else "fail"
    return (status, line, detail)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--env", action="append", dest="envs",
                    help="an environment to check; repeatable. Default: every "
                         "env naming a partition table in this repository")
    ap.add_argument("--strict", action="store_true",
                    help="a target whose geometry is not under source control "
                         "is an error rather than a notice")
    a = ap.parse_args(argv)

    ini = os.path.join(ROOT, "platformio.ini")
    if not os.path.isfile(ini):
        sys.stderr.write("check_slot: no platformio.ini at %s\n" % ini)
        return 2
    cfg = target_model.read_ini(ini)

    envs = a.envs
    if not envs:
        envs = [s[4:] for s in cfg.sections()
                if s.startswith("env:") and target_model.ini_get(cfg, s, "custom_cb_target")]

    checked, bench, opened, failed, passed = [], [], [], [], []
    for env in envs:
        status, line, detail = check_env(cfg, env)
        if status == "bench":
            bench.append(line)
            continue
        if status == "open":
            opened.append(line)
            if a.strict:
                failed.append(env)
            continue
        checked.append(line)
        if detail:
            for d in detail:
                checked.append("    %s" % d)
        if status == "fail":
            failed.append(env)
        else:
            passed.append(env)

    print("The image against ONE production OTA application slot\n")
    if checked:
        print("  %-16s %-32s %9s %9s %10s   %s"
              % ("env", "table", "slot", "image", "spare", "fit"))
        for line in checked:
            print(line)
    else:
        print("  nothing checked")

    if opened:
        print("\n  INCOMPLETE -- these targets declare no production "
              "geometry, so nothing\n  above was checked for them. This is not a "
              "pass, and a run that continues\n  past it has not qualified them "
              "(--strict makes it a failure):")
        for line in opened:
            print("    %s" % line)

    if bench:
        print("\n  bench images, out of scope: each keeps the table the receiver "
              "firmware was\n  flashed with, so an image fits the slot the web "
              "updater writes it into.\n  PlatformIO's own link "
              "still refuses an oversized app.")
        for line in bench:
            print("    %s" % line)

    # Say what each count means, so "exit 0" is never read as "all qualified".
    print("\n%d checked and PASS, %d checked and FAILED, %d INCOMPLETE, "
          "%d bench and out of scope."
          % (len(passed), len(failed), len(opened), len(bench)))

    if failed:
        print("FAILED: %s" % ", ".join(sorted(set(failed))))
        return 1
    print("The second application slot is update capacity and is not "
          "spare\napplication capacity; the spare above is within one slot.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
