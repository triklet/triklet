"""PlatformIO pre-script: keep one rebuilt copy of the IDF libraries per chip.

`custom_sdkconfig` makes the platform rebuild the Arduino IDF libraries into its
one shared pair of packages, stamped with a checksum of the settings, the chip
and the board's memory. An env whose checksum differs wipes the pair, downloads
it again and rebuilds it: 13 minutes and more, every time a run of builds
changes chip.

With CB_IDF_LIBS_CACHE naming a directory on the PlatformIO core's drive (so
that a move is a rename), this keeps each rebuilt pair there by its checksum and
moves in the one an env needs before the platform looks. Unset, it does nothing.

The checksum is the platform's own (arduino.py, matching_custom_sdkconfig), from
its own fingerprint function. The platform still checks what it finds, so a
checksum computed wrong costs the rebuild it would have cost anyway; the build
that follows reports the disagreement.
"""
import hashlib
import json
import os
import shutil
import sys

Import("env")  # noqa: F821  -- injected by PlatformIO

CACHE = os.environ.get("CB_IDF_LIBS_CACHE")
PACKAGES = ("framework-arduinoespressif32", "framework-arduinoespressif32-libs")
PREFIX = "# TASMOTA__"  # the platform's checksum line, sdkconfig.defaults' first


def _checksum_line(path):
    try:
        with open(path, encoding="utf-8") as fh:
            line = fh.readline().strip()
    except OSError:
        return None
    return line[len(PREFIX):] if line.startswith(PREFIX) else None


def _expected(env, platform):
    """The checksum the platform will look for, or None when this cannot say."""
    entry = env.GetProjectOption("custom_sdkconfig", "")
    if not entry.strip() or "file://" in entry:
        return None
    sys.path.insert(0, os.path.join(platform.get_dir(), "builder", "frameworks"))
    try:
        from component_manager import board_memory_fingerprint
    except ImportError:
        return None
    board = env.BoardConfig()
    phrase = entry.strip() + board.get("build.mcu", "esp32") + board_memory_fingerprint(env, board)
    return hashlib.md5(phrase.encode("utf-8")).hexdigest()[:16]


if CACHE:
    platform = env.PioPlatform()  # noqa: F821
    defaults = os.path.join(env.subst("$PROJECT_DIR"), "sdkconfig.defaults")  # noqa: F821
    dirs = {name: platform.get_package_dir(name) for name in PACKAGES}
    held_path = os.path.join(CACHE, "held.json")  # which checksum the packages hold now
    want = _expected(env, platform)  # noqa: F821

    def stamp():
        try:
            return os.stat(os.path.join(dirs[PACKAGES[1]], "sdkconfig")).st_mtime_ns
        except (OSError, TypeError):
            return None

    def mark(checksum):
        with open(held_path + ".tmp", "w", encoding="utf-8") as fh:
            json.dump({"checksum": checksum, "stamp": stamp()}, fh)
        os.replace(held_path + ".tmp", held_path)

    def held():
        """The checksum the packages hold; None when a build outside the cache changed them."""
        try:
            with open(held_path, encoding="utf-8") as fh:
                h = json.load(fh)
        except (OSError, ValueError):
            return None
        now = stamp()
        return h.get("checksum") if now is not None and h.get("stamp") == now else None

    def slot(checksum, *rest):
        return os.path.join(CACHE, checksum, *rest)

    def record(target, source, env):  # an SCons action: called with keywords
        checksum = _checksum_line(defaults)
        if checksum is None or stamp() is None:
            return
        if checksum != want:
            print("*** IDF libs cache: the platform built %s, the cache expected %s ***" % (checksum, want))
        os.makedirs(slot(checksum), exist_ok=True)
        shutil.copyfile(defaults, slot(checksum, "sdkconfig.defaults"))
        mark(checksum)

    have = held()
    if want and all(dirs.values()):
        os.makedirs(CACHE, exist_ok=True)
        cached = all(os.path.isdir(slot(want, name)) for name in PACKAGES) and \
            os.path.isfile(slot(want, "sdkconfig.defaults"))
        if want != have and have:
            # Keep what the packages hold: by a move when the wanted pair is
            # there to move in, by a copy when the platform is about to rebuild.
            for name in PACKAGES:
                shutil.rmtree(slot(have, name), ignore_errors=True)
                (shutil.move if cached else shutil.copytree)(dirs[name], slot(have, name))
            print("*** IDF libs cache: kept %s ***" % have)
        if want != have and cached:
            for name in PACKAGES:
                shutil.rmtree(dirs[name], ignore_errors=True)
                shutil.move(slot(want, name), dirs[name])
            mark(want)
            print("*** IDF libs cache: %s moved in ***" % want)
        if want == held() and _checksum_line(defaults) != want and \
                os.path.isfile(slot(want, "sdkconfig.defaults")):
            # The platform reads the checksum from this project's copy; another
            # project may have been the last to build.
            shutil.copyfile(slot(want, "sdkconfig.defaults"), defaults)
    env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", record)  # noqa: F821
