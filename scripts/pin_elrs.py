#!/usr/bin/env python3
"""Pin the ExpressLRS hardware model the targets are compiled from.

Run by a maintainer when the pinned release moves, never by a build. It writes
targets/upstream/elrs-<release>/MANIFEST.json and no upstream file: the build
fetches each file the manifest names from its origin and verifies its SHA-256
(scripts/target_model.py), because ExpressLRS/targets carries no licence to
redistribute the layouts. Two origins, because upstream keeps them apart:

  * the release TAG of ExpressLRS/ExpressLRS -- the loader's field table and the
    build definitions -- read with `git show <tag>:<path>`, never the working tree,
    and fetched from the tag's commit on raw.githubusercontent.com;
  * the release ARTIFACT, firmware.zip built from the tag's commit -- the hardware
    layouts, targets.json and partition tables. src/hardware is not in the tag:
    it is ExpressLRS/targets, an untagged repository the release build copies
    into the artifact, so the artifact is the only copy that is the release's.
    It is fetched from ExpressLRS's artifactory, where the Configurator gets it.

    python scripts/pin_elrs.py --checkout ../elrs --artifact <dir>/firmware.zip [--check]

--check writes nothing: it re-derives the manifest from both origins and reports
the committed one against it, naming the authority that fails --
source-tag or release-artifact.
"""
import argparse
import json
import os
import subprocess
import sys
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import target_model  # noqa: E402

ROOT = target_model.ROOT

TAG_REPOSITORY = 'https://github.com/ExpressLRS/ExpressLRS'
TAG_RAW = 'https://raw.githubusercontent.com/ExpressLRS/ExpressLRS/%s/'
ARTIFACT_URL = 'https://artifactory.expresslrs.org/ExpressLRS/%s/firmware.zip'
TAG_FILES = (
    'src/lib/OPTIONS/hardware.cpp',
    'src/targets/common.ini',
    'src/targets/esp32-rx.ini',
    'src/targets/esp32c3-rx.ini',
)


def git(checkout, *args):
    return subprocess.run(('git', '-C', checkout) + args, check=True,
                          capture_output=True).stdout


def artifact_members(zf, targets_json):
    """The artifact files the targets in targets/ need, as zip member names."""
    names = {target_model.ARTIFACT_HARDWARE + 'targets.json'}
    for name, spec in target_model.load_target_files().items():
        _, _, layout, _, _, firmware = target_model.resolve_upstream(
            'targets/%s.json' % name, spec.get('upstream') or {}, targets_json)
        names.add(target_model.ARTIFACT_HARDWARE + layout)
        names.add(target_model.ARTIFACT_PARTITIONS % firmware)
    missing = sorted(n for n in names if n not in zf.namelist())
    if missing:
        sys.exit('pin_elrs: not in the artifact: %s' % ', '.join(missing))
    return sorted(names)


def check(path, manifest):
    """The committed manifest against the one both origins give; 0 when they agree."""
    with open(path, encoding='utf-8') as fh:
        pinned = json.load(fh)
    findings = []
    if pinned.get('commit') != manifest['commit']:
        findings.append('source-tag mismatch: tag %s is commit %s, the manifest records %s'
                        % (manifest['tag']['ref'], manifest['commit'], pinned.get('commit')))
    if pinned.get('artifact', {}).get('sha256') != manifest['artifact']['sha256']:
        findings.append('release-artifact mismatch: %s is sha256 %s, the manifest records %s'
                        % (manifest['artifact']['name'], manifest['artifact']['sha256'],
                           pinned.get('artifact', {}).get('sha256')))
    recorded = {f['path']: f for f in pinned.get('files', [])}
    for f in manifest['files']:
        authority, where = target_model.origin_of(manifest, f)
        if f['path'] not in recorded:
            findings.append('%s mismatch: %s is not pinned' % (authority, where))
        elif recorded[f['path']].get('sha256') != f['sha256']:
            findings.append('%s mismatch: the pinned %s is not the digest of %s'
                            % (authority, f['path'], where))
    expected = {f['path'] for f in manifest['files']}
    findings += ['%s is pinned but no target needs it' % p for p in recorded if p not in expected]
    if not findings and pinned != manifest:
        findings.append('MANIFEST.json differs from what pin_elrs would write')
    for line in findings:
        print('pin_elrs: ' + line)
    if not findings:
        print('pin_elrs: %d files match ExpressLRS %s at tag %s and in %s'
              % (len(manifest['files']), manifest['release'], manifest['tag']['ref'],
                 manifest['artifact']['name']))
    return 1 if findings else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--checkout', required=True, help='an ExpressLRS clone holding the tag')
    ap.add_argument('--artifact', required=True, help="the release's firmware.zip")
    ap.add_argument('--release', default=target_model.RELEASE)
    ap.add_argument('--check', action='store_true',
                    help='compare the committed manifest with both origins; write nothing')
    a = ap.parse_args(argv)

    commit = git(a.checkout, 'rev-parse', a.release + '^{commit}').decode().strip()
    with open(a.artifact, 'rb') as fh:
        blob = fh.read()
    zf = zipfile.ZipFile(a.artifact)

    # The zip names no commit, but the image it was built into does: options.cpp
    # links the version and the short commit into every firmware.bin.
    image = zf.read(target_model.ARTIFACT_PARTITIONS.replace('partitions.bin', 'firmware.bin')
                    % 'Unified_ESP32_2400_RX')
    for needle in (a.release.encode(), commit[:6].encode()):
        if needle not in image:
            sys.exit('pin_elrs: %s does not carry %r: not the %s artifact'
                     % (a.artifact, needle.decode(), a.release))
    # The bridge's marker magic must never occur in a receiver image, or the
    # update could not tell an ExpressLRS image from a bridge image.
    for name in zf.namelist():
        if name.endswith('firmware.bin') and target_model.MARKER_MAGIC in zf.read(name):
            sys.exit('pin_elrs: %s carries the triklet marker magic' % name)

    out = os.path.join(ROOT, target_model.UPSTREAM_DIR % a.release, 'MANIFEST.json')
    files = []

    def put(rel, data, **origin):
        files.append(dict(path=rel, sha256=target_model.sha256(data), **origin))

    for path in TAG_FILES:
        blob_id = git(a.checkout, 'rev-parse', '%s:%s' % (a.release, path)).decode().strip()
        put('tag/' + path, git(a.checkout, 'show', '%s:%s' % (a.release, path)),
            source='tag', origin=path, git_blob=blob_id)

    targets_json = json.loads(zf.read(target_model.ARTIFACT_HARDWARE + 'targets.json'))
    for name in artifact_members(zf, targets_json):
        put('artifact/' + name, zf.read(name), source='artifact', origin=name)

    manifest = {
        '//': 'Written by scripts/pin_elrs.py -- DO NOT EDIT. The pin of the ExpressLRS release '
              'the targets compile against: each file is fetched from its origin into .cache/ '
              'and must match its sha256.',
        'release': a.release,
        'commit': commit,
        'tag': {'repository': TAG_REPOSITORY, 'ref': a.release, 'raw': TAG_RAW % commit},
        'artifact': {
            'name': os.path.basename(ARTIFACT_URL),
            'sha256': target_model.sha256(blob),
            'built_from': commit,
            'url': ARTIFACT_URL % commit,
        },
        'files': sorted(files, key=lambda f: f['path']),
    }
    if a.check:
        return check(out, manifest)
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, 'w', encoding='utf-8', newline='\n') as fh:
        json.dump(manifest, fh, indent=2)
        fh.write('\n')
    print('pin_elrs: %d files from ExpressLRS %s (%s) pinned in %s'
          % (len(files), a.release, commit[:8], target_model.rel(out)))
    return 0


if __name__ == '__main__':
    sys.exit(main())
