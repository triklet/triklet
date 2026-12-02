#!/usr/bin/env python3
"""Handwritten code never selects on board or target identity.

Target selection and identity are generated (include/generated/) and applied by
build tooling (scripts/). Everything else may branch on a declared capability or
implementation kind, and may READ an identity value -- for the image marker,
the Setup display and maintenance reporting -- but may not select with one:

  1. no preprocessor conditional names an identity macro: a target, an MCU, a board;
  2. no line compares an identity value;
  3. no pin call in lib/, platform/, app/ or src/ names a GPIO by number.

Exit 0 clean, 1 a finding.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIRS = ('lib', 'platform', 'app', 'src', 'test', 'host')
PIN_DIRS = ('lib', 'platform', 'app', 'src')
EXTS = ('.h', '.hpp', '.c', '.cpp')

CONDITIONAL = re.compile(r'^\s*#\s*(?:if|ifdef|ifndef|elif|elifdef|elifndef)\b(.*)')
IDENTITY_MACRO = re.compile(r'\b(CB_TARGET_\w+|CB_MCU_\w+|PLATFORM_ESP32\w*|'
                            r'CONFIG_IDF_TARGET\w*|ARDUINO_ESP32\w*|ARDUINO_\w+_DEV)\b')
IDENTITY_VALUE = re.compile(r'\b(CB_TARGET_NAME|CB_TARGET_DISPLAY_NAME|CB_TARGET_MARKER|'
                            r'kTargetMarker|targetName\s*\(\s*\))')
COMPARE = re.compile(r'==|!=|\b\w*str\w*cmp\b|\bmemcmp\b|\bswitch\b|\bcase\b|'
                     r'\.\s*(?:equals\w*|compareTo|startsWith|endsWith)\b')
PIN_CALL = re.compile(r'\b(pinMode|digitalWrite|digitalRead|analogRead|analogWrite|dacWrite|'
                      r'neopixelWrite|ledcAttachPin|touchRead|gpio_\w+)\s*\(\s*(?:GPIO_NUM_)?\d+\s*[,)]')


def strip_literals(line):
    """One line with each literal's contents blanked."""
    line = re.sub(r'"(?:\\.|[^"\\])*"', '""', line)
    return re.sub(r"'(?:\\.|[^'\\])'", "''", line)


def strip_comments(text):
    """The text's lines with comments blanked, line numbers kept; literals intact."""
    text = re.sub(r'/\*.*?\*/', lambda m: '\n' * m.group(0).count('\n'), text, flags=re.S)
    return [re.sub(r'//.*', '', line) for line in text.split('\n')]


def code_lines(text):
    """The text with comments blanked, line numbers kept."""
    text = re.sub(r'/\*.*?\*/', lambda m: '\n' * m.group(0).count('\n'), text, flags=re.S)
    # A literal's contents are data: "==" in a format string compares nothing.
    return [re.sub(r'//.*', '', strip_literals(line)) for line in text.split('\n')]


def scan_text(path, text):
    pins = path.split('/')[0] in PIN_DIRS
    findings = []
    for n, line in enumerate(code_lines(text), 1):
        cond = CONDITIONAL.match(line)
        if cond and IDENTITY_MACRO.search(cond.group(1)):
            findings.append((path, n, 'selects on identity %s' % IDENTITY_MACRO.search(cond.group(1)).group(1)))
        elif IDENTITY_VALUE.search(line) and COMPARE.search(line):
            findings.append((path, n, 'compares identity %s' % IDENTITY_VALUE.search(line).group(1)))
        if pins and PIN_CALL.search(line):
            findings.append((path, n, 'names a GPIO by number in %s()' % PIN_CALL.search(line).group(1)))
    return findings


def main():
    findings, files = [], 0
    for d in DIRS:
        for dirpath, dirnames, names in os.walk(os.path.join(ROOT, d)):
            dirnames[:] = [x for x in dirnames if x not in ('__pycache__', 'captures')]
            for name in names:
                if not name.endswith(EXTS):
                    continue
                path = os.path.join(dirpath, name)
                files += 1
                with open(path, encoding='utf-8', errors='replace') as fh:
                    findings += scan_text(os.path.relpath(path, ROOT).replace(os.sep, '/'), fh.read())
    for path, n, what in findings:
        print('::error file=%s,line=%d,title=Identity branch::%s:%d %s: branch on '
              'a declared capability from the generated target header instead' % (path, n, path, n, what))
    print('check_identity: %d files under %s, %d finding(s)' % (files, ', '.join(DIRS), len(findings)))
    return 1 if findings else 0


if __name__ == '__main__':
    sys.exit(main())
