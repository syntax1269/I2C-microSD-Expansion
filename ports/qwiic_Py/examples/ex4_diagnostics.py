#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 I2C microSD Expansion contributors
# SPDX-License-Identifier: MIT
"""Print a one-page health report for the module and its card.

WHAT THIS SHOWS
    ``diagnostics()`` collects everything worth knowing about the module into
    one string: identification banner, protocol revision, date/time, card and
    filesystem, capacity and free space, I2C address, module clock and every
    expansion pin's mode.

WHY IT MATTERS
    This is the report to paste into a support request, and the fastest way to
    tell "no module" from "module fine, card not mounted". It is deliberately
    safe to call even when begin() failed, so it also works on a broken setup.
"""
import qwiic_sd_expansion_py

microSDexp = qwiic_sd_expansion_py.QwiicSDExpansion()

# begin() is still worth calling: it probes the module once and caches the
# capability frame. The report below works either way, using "n/a" and "no"
# for anything it could not read, so a failure here is not fatal.
if not microSDexp.begin():
    print("Module not found - showing partial diagnostics anyway")

# diagnostics() returns a string rather than printing, so you can log it to a
# file, send it over the network, or print it to the console.
print(microSDexp.diagnostics())
