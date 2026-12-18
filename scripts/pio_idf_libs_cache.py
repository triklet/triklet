import hashlib
import json
import os
import shutil
import sys

Import("env")  # noqa: F821

CACHE = os.environ.get("CB_IDF_LIBS_CACHE")
PACKAGES = ("framework-arduinoespressif32", "framework-arduinoespressif32-libs")
PREFIX = "# TASMOTA__"


def _checksum_line(path):
    try:
        with open(path, encoding="utf-8") as fh:
            line = fh.readline().strip()
    except OSError:
        return None
    return line[len(PREFIX):] if line.startswith(PREFIX) else None


def _expected(env, platform):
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
    held_path = os.path.join(CACHE, "held.json")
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
        try:
            with open(held_path, encoding="utf-8") as fh:
                h = json.load(fh)
        except (OSError, ValueError):
            return None
        now = stamp()
        return h.get("checksum") if now is not None and h.get("stamp") == now else None

    def slot(checksum, *rest):
        return os.path.join(CACHE, checksum, *rest)

    def record(target, source, env):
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
            shutil.copyfile(slot(want, "sdkconfig.defaults"), defaults)
    env.AddPostAction("$BUILD_DIR/${PROGNAME}.elf", record)  # noqa: F821
