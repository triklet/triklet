#!/usr/bin/env python3
"""Compile every targets/<name>.json against the pinned ExpressLRS model.

Writes, per target, include/generated/target_<name>.h and
targets/provenance/<name>.json, and once include/generated/target.h, the
selection header. The selection header and the provenance records are committed
and --check diffs them. A target header restates its upstream layout, so it is
build output and git-ignored: every device build's
pre-script writes it, and --check holds it to the sha256 its committed
provenance records. The compiler itself is scripts/target_model.py.

Exit codes: 0 ok, 1 an artifact is stale (--check), 2 a target does not compile.
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import target_model  # noqa: E402

ROOT = target_model.ROOT
GENERATED = os.path.join(ROOT, 'include', 'generated')
PROVENANCE = os.path.join(ROOT, 'targets', 'provenance')


def artifacts():
    """({path: text} committed, {path: text} build output) for every target artifact."""
    targets = target_model.compile_all()
    committed = {os.path.join(GENERATED, 'target.h'): target_model.render_selection(targets)}
    built = {}
    for name, t in targets.items():
        header = target_model.render_header(t)
        built[os.path.join(GENERATED, 'target_%s.h' % name)] = header
        committed[os.path.join(PROVENANCE, '%s.json' % name)] =             target_model.render_provenance(t, header)
    return committed, built


def orphans(d, prefix, suffix, expected):
    """Generated target files in d that no target produces any more."""
    if not os.path.isdir(d):
        return []
    return sorted(p for p in (os.path.join(d, f) for f in os.listdir(d)
                              if f.startswith(prefix) and f.endswith(suffix))
                  if p not in expected)


def main(argv=None):
    # Callers that import this pass argv explicitly; sys.argv there is PlatformIO's.
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true',
                    help='do not write; exit 1 if any committed artifact is stale')
    args = ap.parse_args(argv)

    try:
        committed, built = artifacts()
    except target_model.TargetError as exc:
        print('gen_target: %s' % exc, file=sys.stderr)
        return 2

    # Build output is checked through the digest its provenance records, so
    # --check reads only what is committed and never the ignored headers.
    out = committed if args.check else dict(committed, **built)
    stale = []
    for path, text in sorted(out.items()):
        current = None
        if os.path.exists(path):
            with open(path, encoding='utf-8', newline='') as fh:
                current = fh.read()
        if current == text:
            continue
        if args.check:
            stale.append(path)
            continue
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write(text)
        print('gen_target: wrote %s' % target_model.rel(path))
    gone = orphans(PROVENANCE, '', '.json', committed)
    if not args.check:
        gone += orphans(GENERATED, 'target_', '.h', built)
    for path in gone:
        if args.check:
            stale.append(path)
        else:
            os.remove(path)
            print('gen_target: removed %s' % target_model.rel(path))

    if stale:
        for path in stale:
            print('::error title=Stale generated target::%s does not match its inputs. '
                  'Run  python scripts/gen_target.py  and commit the result.'
                  % target_model.rel(path), file=sys.stderr)
        return 1
    if args.check:
        print('gen_target: %d target artifact(s) up to date' % len(out))
    return 0


if __name__ == '__main__':
    sys.exit(main())
