#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Explore the card and the filesystem without writing a data file.

WHAT THIS SHOWS
    * ``card_info()``: filesystem type, sector count, free clusters and the
      negotiated card clock, all in one snapshot.
    * ``mkdir()`` / ``exists()`` / ``is_directory()`` / ``rmdir()``.
    * ``list_dir()``: how to walk a directory safely, including entries that
      do not fit in one page.

WHY IT MATTERS
    "Is the card mounted, and what is on it?" is the first question to answer
    when a fresh module misbehaves. These calls are all cheap and read-only
    (apart from mkdir/rmdir), so they are safe to keep in a startup self-test.

WHAT YOU NEED
    Module + FAT16/FAT32/exFAT card and the usual four wires.

WHAT YOU SHOULD SEE
    A one-line card summary, confirmation that LOGS was created and removed,
    and the root directory listing.
"""
import sys

import qwiic_sd_expansion_py


def run_example():
    # The default address is 0x6E; pass address=0x6C (for example) if your
    # module was re-addressed.
    microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()
    if not microSDexp.begin():
        print("Module did not answer. Check the wiring and the I2C address.")
        return

    # A None result means the query itself failed (bus or card problem), which
    # is different from "card not mounted" - that shows up as info.mounted == 0.
    info = microSDexp.card_info()
    if info is None:
        print("Unable to read the card info (error %d)" % microSDexp.last_error)
        return
    print(
        "Card: mounted=%d fat=%d sectors=%d free_clusters=%d sck=%d Hz"
        % (
            info.mounted,
            info.fat_type,
            info.sector_count,
            info.free_clusters,
            info.sck_hz,
        )
    )

    # mkdir() is idempotent for our purposes: it returns True when the
    # directory exists afterwards. The explicit exists()/is_directory() pair
    # below shows how to confirm the result instead of assuming it.
    if microSDexp.mkdir("LOGS"):
        print("Created LOGS")
    if microSDexp.exists("LOGS"):
        print("LOGS exists, is a directory:", microSDexp.is_directory("LOGS"))

    # list_dir() returns a list, so there is no fixed-size array to size or
    # truncate; max_entries caps how many entries are fetched in one call.
    # Raise it for very full directories, or pass a larger value and check the
    # length against max_entries to detect a partial listing.
    print("Root directory contents:")
    for entry in microSDexp.list_dir("/"):
        kind = "DIR " if entry.is_dir else "FILE"
        print("  %s %-20s %d" % (kind, entry.name, entry.size))

    # Remove the directory only if this run created it and it is empty.
    print("LOGS removed:", microSDexp.rmdir("LOGS"))


if __name__ == "__main__":
    try:
        run_example()
    except (KeyboardInterrupt, SystemExit):
        print("\nEnding ex2_directory_and_card")
        sys.exit(0)
