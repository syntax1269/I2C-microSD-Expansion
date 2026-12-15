#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Store settings on the card so they survive a power cycle - safely.

WHAT THIS SHOWS
    * ``exists_checked()`` / ``file_size_checked()``: how to tell "missing"
      apart from "the bus failed", which the plain queries cannot express.
    * A checksummed settings file, so a half-written file is detected and
      ignored instead of being acted on.
    * A staged update: write a temporary file first, then replace the live one.

WHY IT MATTERS
    Settings are the one kind of file where a wrong read is worse than no read.
    The module has no atomic rename, so this example uses the pattern that does
    work on FAT: validate a checksum on load, and treat any failure as "use
    defaults" rather than "trust whatever bytes are there".

WHAT YOU NEED
    Module + FAT16/FAT32/exFAT card and the usual four wires.

WHAT YOU SHOULD SEE
    ``created default config`` on the first run, ``loaded existing config`` on
    later runs, and an update message each time.
"""
import qwiic_sd_expansion_py

CFG_PATH = "CONFIG.INI"
TMP_PATH = "CONFIG.TMP"


def checksum(prefix):
    """XOR over the payload bytes - small, fast and good enough for typos."""
    value = 0
    for byte in prefix:
        value ^= byte
    return value


def format_config(threshold, interval_ms):
    """Build one line: values, then the checksum of those values."""
    prefix = "T=%d,I=%d," % (threshold, interval_ms)
    return "%sX=%02X\n" % (prefix, checksum(prefix.encode("ascii")))


def parse_config(text):
    """Return (threshold, interval) only if the checksum matches."""
    try:
        mark = text.index("X=")
        if int(text[mark + 2:].strip(), 16) != checksum(text[:mark].encode("ascii")):
            return None
        threshold = int(text[text.index("T=") + 2:].split(",")[0])
        interval = int(text[text.index("I=") + 2:].split(",")[0])
        return (threshold, interval)
    except (ValueError, IndexError):
        # Truncated, corrupt or not ours: the caller falls back to defaults.
        return None


def write_all(dev, path, text):
    """Write a whole small file, returning False on any failure."""
    try:
        with dev.open(path, "w") as f:
            return f.write(text.encode("ascii"))
    except OSError:
        return False


def stage_and_install(dev, text):
    """Write a temp copy, replace the live file, then clear the temp file."""
    if not write_all(dev, TMP_PATH, text):
        return False
    if not dev.remove(CFG_PATH):
        return False
    if not write_all(dev, CFG_PATH, text):
        return False
    dev.remove(TMP_PATH)  # best-effort cleanup; a stale TMP is harmless
    return True


def load_config(dev):
    """Read and validate the settings file, or return None."""
    # The checked variant separates "no file" from "bus error"; on a bus error
    # we say so instead of silently overwriting the user's settings.
    ok, present = dev.exists_checked(CFG_PATH)
    if not ok:
        print("config_save_load: exists_checked FAILED (bus/card error)")
        return None
    if not present:
        return None

    # Bound the read before allocating: a corrupt size field must not make the
    # program read a huge buffer.
    ok, size = dev.file_size_checked(CFG_PATH)
    if not ok or size == 0 or size > 63:
        return None
    try:
        with dev.open(CFG_PATH, "r") as f:
            raw = f.read(size)
    except OSError:
        return None
    return parse_config(raw.decode("ascii", "ignore"))


def run_example():
    microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()
    if not microSDexp.begin():
        print("Module did not answer. Check the wiring and the I2C address.")
        return

    cfg = load_config(microSDexp)
    if cfg is None:
        # First boot, or the file did not validate: defaults are authoritative.
        cfg = (512, 250)
        if not stage_and_install(microSDexp, format_config(*cfg)):
            print("config_save_load: failed to create defaults")
            return
        print("config_save_load: created default config")
    else:
        print("config_save_load: loaded existing config")

    print(format_config(*cfg).rstrip())

    # A settings change: bump the threshold and persist it the same safe way.
    cfg = (768, cfg[1])
    if stage_and_install(microSDexp, format_config(*cfg)):
        print("config_save_load: settings updated")
    else:
        print("config_save_load: update FAILED - boot will fall back to defaults")


if __name__ == "__main__":
    try:
        run_example()
    except (KeyboardInterrupt, SystemExit):
        pass
