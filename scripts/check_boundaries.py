#!/usr/bin/env python3
"""The bridge's module boundaries hold.

  1. The pure modules and the core modules under app/ include no platform or
     transport header. The native env compiles only the files some test pulls
     in, so this reads every #include line of those modules instead.
  2. No camera protocol's name appears on the FC side: it knows the camera only
     through the generic camera actions and state.
  3. The bridge writes to the FC only the OSD text. msp_ids.h names no other
     write, no arming command and no reboot, and marks exactly two writes; every
     request names its command, one call site sends a payload, the dialect's,
     and only msp_ids.h and the dialect name the two writes. host/ is outside
     this: the SITL stimulus drives a simulated FC's RC and is fenced by the
     next check.
  4. MSP_SET_RAW_RC lives in host/SitlStimulus.cpp and nowhere else. The
     patterns match code that frames or requests the command, not prose naming
     it. host_fcsitl also asserts at run time that the command never reaches
     the bridge's socket.
  5. The cross-task primitives -- critical sections, semaphores, queues, task
     creation and notification, volatile, atomics, std::mutex and std::thread --
     live in lib/Rtos and nowhere else in the bridge. Every other module shares
     state across tasks through lib/Rtos's types. Comments and literals are not
     code; a vendored file keeps its upstream register access.

    python scripts/check_boundaries.py

Exit 0 clean, 1 a finding.
"""
import os
import re
import sys

from check_identity import code_lines

ROOT =os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXTS = ('.h', '.cpp')

# Every module under lib/ is pure but Rtos, the one platform module there; the
# rest of the platform lives under platform/. The core modules under app/
# compile in the native env as the pure ones do.
PURE_ROOTS = ('lib', 'app')
PLATFORM_INCLUDE = re.compile(r'^\s*#\s*include\s*[<"](Arduino\.h|esp_|NimBLE|WiFi\.h|freertos/)', re.A)

FC_DIRS = ('lib/Msp', 'lib/Maintenance', 'lib/FcLink', 'lib/Osd', 'lib/Controls', 'lib/Led', 'lib/Diag',
           'lib/Setup')
CAMERA_NAME = re.compile(r'gopro|\bdji\b|duml|rsdk|r-sdk|osmo|nimble|0xfea6|camera_status', re.I | re.A)

MSP_IDS = 'lib/Msp/msp_ids.h'
BRIDGE_DIRS = ('lib', 'platform', 'app', 'src')
# Any MSP family: MSP_, MSP2_, and the firmware-specific MSP2_INAV_ and the rest.
FC_COMMAND = re.compile(r'\bMSP\w*?_(SET_|EEPROM_WRITE|REBOOT|ARMING|ACC_CALIBRATION|MAG_CALIBRATION|RESET_CONF)',
                        re.A)
OSD_WRITE = re.compile(r'\b(MSP2_SET_TEXT|MSP2_INAV_SET_CUSTOM_OSD_ELEMENTS)\b')
WRITE_MARK = '// FC write:'
NUMBERED_REQUEST = re.compile(r'\.request\(\s*[0-9]', re.A)
PAYLOAD_REQUEST = re.compile(r'\.request\([^,]+,[^,]+,[^,]+,')
DIALECT = 'lib/FcLink/FcDialect.cpp'

STIMULUS = 'host/SitlStimulus.cpp'
STIMULUS_HEADER = 'host/SitlStimulus.h'
STIMULUS_DIRS = ('lib', 'platform', 'app', 'src', 'host')
RAW_RC_SEND = re.compile(r'(mspEncodeFrame|[.]request)\s*[(]\s*(200|kMspSetRawRc|MSP_SET_RAW_RC)[,)]', re.A)
RC_COMMAND = re.compile(r'SET_RAW_RC|RC_OVERRIDE')
RAW_RC_DECL = re.compile(r'kMspSetRawRc *=')
BRIDGE_LINK = re.compile(r'#include "(FcLink|OsdWriter)[.]h"')

RTOS_DIR = 'lib/Rtos/'
PRIMITIVE = re.compile(
    r'\b(?:portENTER_CRITICAL\w*|taskENTER_CRITICAL\w*|portMUX_TYPE|'
    r'xSemaphore\w+|SemaphoreHandle_t|xQueue\w+|QueueHandle_t|'
    r'xTaskCreate\w*|xTaskNotify\w*|ulTaskNotify\w*|xEventGroup\w+|EventGroupHandle_t|'
    r'xStreamBuffer\w+|xMessageBuffer\w+|vTaskSuspendAll|volatile|'
    r'__atomic_\w+|__sync_\w+)\b'
    r'|\bstd\s*::\s*(?:atomic\w*|mutex|recursive_mutex|thread|condition_variable)\b', re.A)
# ExpressLRS's soc_support.h, kept verbatim: its volatile is register access.
VENDORED = {'platform/SerialRestore/soc_support.h': 'volatile'}


def read_lines(root, rel):
    """The file's lines as grep numbers them; none when it does not exist."""
    try:
        with open(os.path.join(root, rel), encoding='latin-1', newline='') as fh:
            lines = fh.read().split('\n')
    except FileNotFoundError:
        return []
    return lines[:-1] if lines[-1] == '' else lines


def sources(root, dirs):
    """The relative paths of every .h and .cpp under the directories."""
    for d in dirs:
        for base, subdirs, files in os.walk(os.path.join(root, d)):
            subdirs.sort()
            for name in sorted(files):
                if name.endswith(EXTS):
                    yield os.path.relpath(os.path.join(base, name), root).replace(os.sep, '/')


def matches(root, paths, pattern, strip_comment=False):
    """Each 'path:line:text' the pattern finds, as grep prints it; with
    strip_comment, of the line's code before any // comment."""
    for rel in paths:
        for n, line in enumerate(read_lines(root, rel), 1):
            if strip_comment:
                line = re.sub(r'//.*$', '', line)
            if pattern.search(line):
                yield '%s:%d:%s' % (rel, n, line)


def path_of(hit):
    return hit.split(':', 1)[0]


def error(title, message):
    return '::error title=%s::%s' % (title, message)


def flag(hits, title, message):
    """The hits, then the annotation naming them; nothing when there are none."""
    hits = list(hits)
    return hits + [error(title, message)] if hits else []


def pure_dirs(root):
    """The pure and core modules' directories: every module under PURE_ROOTS but Rtos."""
    names = [(r, n) for r in PURE_ROOTS if os.path.isdir(os.path.join(root, r))
             for n in sorted(os.listdir(os.path.join(root, r)))]
    return [d for d in ('%s/%s' % rn for rn in names)
            if os.path.isdir(os.path.join(root, d)) and d + '/' != RTOS_DIR]


def pure_includes(root):
    return flag(matches(root, sources(root, pure_dirs(root)), PLATFORM_INCLUDE),
                'Pure modules', 'a pure or core module includes a platform or transport header')


def camera_names(root):
    return flag(matches(root, sources(root, FC_DIRS), CAMERA_NAME),
                'FC boundary', 'a camera-protocol name on the FC side')


def fc_writes(root):
    named = (hit for hit in matches(root, [MSP_IDS], FC_COMMAND, strip_comment=True)
             if not OSD_WRITE.search(hit))
    out = flag(named, 'FC boundary', 'msp_ids.h names a write, an arming or a reboot command besides the '
                                     'two OSD writes')
    marked = sum(WRITE_MARK in line for line in read_lines(root, MSP_IDS))
    if marked != 2:
        out.append(error('FC boundary', 'msp_ids.h marks %d write(s); exactly two are allowed' % marked))
    bridge = list(sources(root, BRIDGE_DIRS))
    out += flag(matches(root, bridge, NUMBERED_REQUEST),
                'FC boundary', 'an MSP request spells its command as a number instead of a named ID')
    sites = list(matches(root, bridge, PAYLOAD_REQUEST))
    if len(sites) != 1:
        out += sites + [error('FC boundary', '%d call site(s) send a payload; exactly one is allowed'
                              % len(sites))]
    elif path_of(sites[0]) != DIALECT:
        out += sites + [error('FC boundary', 'the payload call site must be the one in %s' % DIALECT)]
    named = (hit for hit in matches(root, bridge, OSD_WRITE, strip_comment=True)
             if path_of(hit) not in (MSP_IDS, DIALECT))
    out += flag(named, 'FC boundary', 'an OSD write is named outside msp_ids.h and %s' % DIALECT)
    return out


def stimulus_fence(root):
    paths = list(sources(root, STIMULUS_DIRS))
    out = flag(matches(root, [p for p in paths if p != STIMULUS], RAW_RC_SEND),
               'Stimulus fence', 'MSP_SET_RAW_RC is framed or requested outside %s' % STIMULUS)
    out += flag(matches(root, [MSP_IDS], RC_COMMAND), 'Stimulus fence', 'msp_ids.h names an RC command')
    if [path_of(hit) for hit in matches(root, paths, RAW_RC_DECL)] != [STIMULUS]:
        out.append(error('Stimulus fence', 'MSP_SET_RAW_RC must be declared once, in %s' % STIMULUS))
    out += flag(matches(root, [STIMULUS_HEADER, STIMULUS], BRIDGE_LINK),
                'Stimulus fence', 'SitlStimulus includes the bridge\'s own FC link')
    return out


def primitives(root):
    hits = []
    for rel in sources(root, BRIDGE_DIRS):
        if rel.startswith(RTOS_DIR):
            continue
        code = code_lines('\n'.join(read_lines(root, rel)))
        for n, line in enumerate(code, 1):
            if any(m.group(0) != VENDORED.get(rel) for m in PRIMITIVE.finditer(line)):
                hits.append('%s:%d:%s' % (rel, n, line))
    return flag(hits, 'Cross-task primitives', 'a cross-task primitive outside %s' % RTOS_DIR)


CHECKS = (pure_includes, camera_names, fc_writes, stimulus_fence, primitives)


def main(root=ROOT):
    found = [line for check in CHECKS for line in check(root)]
    print('\n'.join(found) if found else 'check_boundaries: OK (%d checks)' % len(CHECKS))
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
