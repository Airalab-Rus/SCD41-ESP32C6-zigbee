# Full chip erase before every upload (default).
# Skip only to keep Zigbee join:  $env:AIRA_SKIP_ERASE="1"
# Erase without upload:          pio run -t fullerase --upload-port COMx -e nano_esp32c6_zigbee
Import("env")
import os
import sys
import time

os.environ.setdefault("PYTHONUTF8", "1")

CHIP = "esp32c6"


def _log(msg):
    print(msg, flush=True)


def _esptool(env):
    return env.subst("$PROJECT_PACKAGES_DIR/tool-esptoolpy/esptool.py")


def _run_esptool(env, port, baud, *args):
    cmd = (
        f'$PYTHONEXE "{_esptool(env)}" --chip {CHIP} --port "{port}" --baud {baud} '
        + " ".join(args)
    )
    return env.Execute(cmd)


def erase_flash_action(env, port=None, baud=None):
    if os.environ.get("AIRA_SKIP_ERASE") == "1":
        _log("AIRA: flash erase SKIPPED (AIRA_SKIP_ERASE=1)")
        return 0

    port = port or env.subst("$UPLOAD_PORT")
    if not port:
        env.AutodetectUploadPort()
        port = env.subst("$UPLOAD_PORT")
    if not port:
        _log("AIRA: no upload port — set --upload-port COMx")
        return 1

    baud = baud or env.subst("$UPLOAD_SPEED") or "460800"
    probe_baud = "115200"

    _log("=" * 60)
    _log(f"AIRA: FULL FLASH ERASE ({CHIP}, {port})")
    _log("AIRA: Zigbee/NVS/настройки птички будут сброшены")
    _log("=" * 60)

    if _run_esptool(env, port, probe_baud, "read-mac") != 0:
        _log("AIRA: read-mac FAILED — проверьте COM-порт и закройте Serial Monitor")
        return 1

    status = _run_esptool(env, port, baud, "erase-flash")
    if status != 0:
        _log("AIRA: erase-flash FAILED — upload aborted")
        return status

    _run_esptool(env, port, probe_baud, "--after", "hard_reset", "run")
    time.sleep(0.5)
    _log("AIRA: erase OK — writing firmware...")
    _log("=" * 60)
    return 0


def erase_before_upload(source, target, env):
    status = erase_flash_action(env)
    if status != 0:
        env.Exit(status)


def erase_only(source, target, env):
    status = erase_flash_action(env)
    if status != 0:
        env.Exit(status)


# Всегда перед upload (не только при platformio -v)
env.AddPreAction("upload", erase_before_upload)
env.AddCustomTarget(
    name="fullerase",
    dependencies=None,
    actions=[erase_only],
    title="Full Erase",
    description="esptool erase-flash + hard reset (no firmware write)",
)
