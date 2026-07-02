Import("env")
import os
import re
import sys
import time
import struct
import subprocess

# Convenient one-click upload for the SuperMini nRF52840 clone.
#
# The 1200bps-touch reboot-to-bootloader does NOT work on this board's
# firmware/core build, so PlatformIO's serial-DFU autodetect hangs forever
# waiting for a DFU port that never appears. Instead we use the proven UF2
# mass-storage path: convert firmware.hex -> firmware.uf2, wait for a supported
# bootloader drive (user double-taps RESET), then copy the file.
# The bootloader flashes and reboots automatically.

UF2_CONV_REL = os.path.join("tools", "uf2conv", "uf2conv.py")
UF2_FAMILY = "0xADA52840"


def resolve_uf2conv():
    """Locate uf2conv.py inside the installed Adafruit nRF52 BSP.

    Resolved dynamically (no hardcoded, machine-specific path) so a
    `pio run -t upload` works on any machine and regardless of the BSP
    version. Prefers PlatformIO's own package dir, then falls back to the
    default ~/.platformio location."""
    try:
        pkg_dir = env.PioPlatform().get_package_dir("framework-arduinoadafruitnrf52")
        if pkg_dir:
            candidate = os.path.join(pkg_dir, UF2_CONV_REL)
            if os.path.isfile(candidate):
                return candidate
    except Exception:
        pass
    return os.path.join(
        os.path.expanduser("~"), ".platformio", "packages",
        "framework-arduinoadafruitnrf52", UF2_CONV_REL,
    )


DRIVES = ["/Volumes/SUPERMINI", "/Volumes/NICENANO"]
WAIT_TIMEOUT_S = 60


def find_bootloader_drive():
    for drive in DRIVES:
        if os.path.isdir(drive):
            return drive
    return None


# A SuperMini nRF52840 clone may ship EITHER a nice!nano bootloader (SoftDevice
# S140 6.1.1, application @ 0x26000) OR a SuperMini bootloader (S140 7.3.0,
# application @ 0x27000). The UF2 we flash is app-only and is linked for ONE of
# those bases. Flashing the wrong base silently lands the board back in the
# bootloader (no boot) -- the exact failure that is painful to diagnose. The
# guard below reads the board's advertised SoftDevice version and the image's
# link address and refuses a mismatch loudly.
EXPECTED_ADDR = {6: 0x26000, 7: 0x27000}


def read_bootloader_sd_major(drive):
    """Parse 'SoftDevice: S140 X.Y.Z' from INFO_UF2.TXT; return X (int) or None."""
    try:
        with open(os.path.join(drive, "INFO_UF2.TXT"), "r", errors="ignore") as fp:
            text = fp.read()
    except OSError:
        return None
    m = re.search(r"SoftDevice:\s*S140\s+(\d+)\.", text)
    return int(m.group(1)) if m else None


def read_uf2_target_addr(uf2_path):
    """Flash target address of the first UF2 block (LE uint32 @ offset 12)."""
    try:
        with open(uf2_path, "rb") as fp:
            block = fp.read(512)
    except OSError:
        return None
    if len(block) < 16:
        return None
    magic0, magic1, _flags, target_addr = struct.unpack("<IIII", block[0:16])
    if magic0 != 0x0A324655 or magic1 != 0x9E5D5157:  # UF2 first/second magic
        return None
    return target_addr


def on_upload(source, target, env):
    build_dir = env.subst("$BUILD_DIR")
    prog = env.subst("${PROGNAME}")
    hex_path = os.path.join(build_dir, prog + ".hex")
    uf2_path = os.path.join(build_dir, prog + ".uf2")

    # 1. Convert .hex -> .uf2
    if not os.path.isfile(hex_path):
        sys.stderr.write(
            "ERROR: %s not found.\n"
            "       Build first with: pio run -e supermini_nrf52840\n"
            % hex_path
        )
        return 1
    uf2conv = resolve_uf2conv()
    if not os.path.isfile(uf2conv):
        sys.stderr.write(
            "ERROR: uf2conv.py not found at %s\n"
            "       Is the framework-arduinoadafruitnrf52 BSP installed?\n"
            % uf2conv
        )
        return 1
    print("Converting %s -> firmware.uf2" % os.path.basename(hex_path))
    rc = subprocess.call(
        [sys.executable, uf2conv, "-c", "-f", UF2_FAMILY,
         "-o", uf2_path, hex_path]
    )
    if rc != 0:
        sys.stderr.write("ERROR: UF2 conversion failed\n")
        return rc
    if not os.path.isfile(uf2_path):
        sys.stderr.write("ERROR: %s was not produced.\n" % uf2_path)
        return 1

    # 2. Wait for the bootloader drive (user double-taps RESET)
    drive = find_bootloader_drive()
    if drive is None:
        print("=" * 64)
        print("  Double-tap the RESET button now to mount one of these")
        print("  bootloader drives: %s" % ", ".join(DRIVES))
        print("  Waiting up to %ds..." % WAIT_TIMEOUT_S)
        print("=" * 64)

    waited = 0.0
    while drive is None:
        time.sleep(0.5)
        waited += 0.5
        drive = find_bootloader_drive()
        if waited >= WAIT_TIMEOUT_S:
            sys.stderr.write(
                "ERROR: none of these drives appeared within %ds: %s\n"
                % (WAIT_TIMEOUT_S, ", ".join(DRIVES))
            )
            return 1

    # 2b. Guard against a SoftDevice / link-address mismatch before flashing.
    sd_major = read_bootloader_sd_major(drive)
    fw_addr = read_uf2_target_addr(uf2_path)
    if sd_major is None:
        print("WARNING: could not read SoftDevice version from INFO_UF2.TXT; "
              "skipping version-match guard.")
    elif fw_addr is None:
        print("WARNING: could not decode UF2 target address; "
              "skipping version-match guard.")
    elif sd_major not in EXPECTED_ADDR:
        print("WARNING: unrecognised bootloader SoftDevice 'S140 %d.x'; "
              "skipping version-match guard." % sd_major)
    elif fw_addr != EXPECTED_ADDR[sd_major]:
        built = {0x26000: "v6 (0x26000)", 0x27000: "v7 (0x27000)"}.get(
            fw_addr, "0x%05X" % fw_addr)
        hint = ("a *_v7 env (e.g. electricity_dev_v7)" if sd_major == 7
                else "the default v6 env (e.g. electricity_dev)")
        sys.stderr.write(
            "\n" + "=" * 68 + "\n"
            "ABORT: SoftDevice / link-address mismatch -- NOT flashing.\n"
            "  Board bootloader : S140 %d.x  (boots an app linked @ 0x%05X)\n"
            "  Built firmware   : %s\n"
            "  This image would land the board back in the bootloader.\n"
            "  Rebuild for this board with %s, then upload again.\n"
            % (sd_major, EXPECTED_ADDR[sd_major], built, hint)
            + "=" * 68 + "\n"
        )
        return 1
    else:
        print("Guard OK: board S140 %d.x matches firmware @ 0x%05X."
              % (sd_major, fw_addr))

    # 3. Copy the UF2 (this flashes + reboots the device)
    print("Copying firmware.uf2 to %s ..." % drive)
    try:
        # `cp` proved reliable here where shutil.copy did not. The bootloader
        # ejects the drive the instant the full UF2 lands, which can surface
        # as an I/O error on the final flush. That is the success signal, not
        # a failure -- so a non-zero rc is tolerated and verified by the
        # drive-gone check below.
        subprocess.call(["cp", uf2_path, drive])
    except Exception as e:
        print("  copy raised %s (drive likely ejected after flashing)" % e)

    time.sleep(2)
    if not os.path.isdir(drive):
        print("Drive ejected -> firmware flashed, device rebooting. Done.")
        return 0

    sys.stderr.write("WARNING: drive still mounted; copy may be incomplete.\n")
    return 0


env.Replace(UPLOADCMD=on_upload)
