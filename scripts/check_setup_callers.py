#!/usr/bin/env python3
import os
import re
import sys

from check_identity import DIRS, EXTS, ROOT, code_lines

CALLERS = {
    ('src/appMaintenance.cpp', 'HostCommand'),
    ('src/devButton.cpp', 'LocalButton'),
    ('src/setupEntryService.cpp', 'TransmitterGesture'),
}
SERVICE = ('src/setupEntryService.h', 'src/setupEntryService.cpp')
HOLDER_EXEMPT = ('src/setupEntryService.cpp', 'test/', 'host/host_fcsitl.cpp')

REF = re.compile(r'\brequestSetupEntry\b')
CALL = re.compile(r'requestSetupEntry\s*\(\s*SetupAuthority\s*::\s*(\w+)\s*,')
DECLARED = re.compile(r'\bbool\s+$')
HOLDS = re.compile(r'\bSetupEntry\s+[A-Za-z_]\w*\s*(?:[;={(\[]|$)|\bnew\s+SetupEntry\b')


def scan_text(path, text):
    findings, calls = [], []
    for n, line in enumerate(code_lines(text), 1):
        if HOLDS.search(line) and not path.startswith(HOLDER_EXEMPT):
            findings.append((path, n, 'holds a SetupEntry, which only setupEntryService may'))
        for m in REF.finditer(line):
            call = CALL.match(line, m.start())
            if call:
                calls.append((path, n, call.group(1)))
            elif not (path in SERVICE and DECLARED.search(line[:m.start()])):
                findings.append((path, n, 'refers to requestSetupEntry other than as a call naming '
                                          'its authority'))
    return findings, calls


def check(texts):
    findings, seen = [], {}
    for path, text in sorted(texts.items()):
        found, calls = scan_text(path, text)
        findings += found
        for p, n, who in calls:
            if (p, who) not in CALLERS:
                findings.append((p, n, 'requests Setup as %s, which the list does not name here' % who))
            seen[(p, who)] = seen.get((p, who), 0) + 1
    for path, who in sorted(CALLERS):
        if seen.get((path, who), 0) != 1:
            findings.append((path, 0, 'the list names one %s request here; found %d'
                                      % (who, seen.get((path, who), 0))))
    return findings


def main():
    texts = {}
    for d in DIRS:
        for dirpath, dirnames, names in os.walk(os.path.join(ROOT, d)):
            dirnames[:] = [x for x in dirnames if x not in ('__pycache__', 'captures')]
            for name in names:
                if name.endswith(EXTS):
                    path = os.path.join(dirpath, name)
                    with open(path, encoding='utf-8', errors='replace') as fh:
                        texts[os.path.relpath(path, ROOT).replace(os.sep, '/')] = fh.read()
    findings = check(texts)
    for path, n, what in findings:
        print('::error file=%s,line=%d,title=Setup entry::%s:%d %s' % (path, n, path, n, what))
    print('check_setup_callers: %d files under %s, %d listed site(s), %d finding(s)'
          % (len(texts), ', '.join(DIRS), len(CALLERS), len(findings)))
    return 1 if findings else 0


if __name__ == '__main__':
    sys.exit(main())
