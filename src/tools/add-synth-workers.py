#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2014-2026 James Dooley (aka formuls)
"""Writes a copy of Faust's puredata.cpp that includes synth-workers.h just
after the generated class. build-windows.bat uses it; the other build scripts
do the same with awk.

    add-synth-workers.py <faust's puredata.cpp> <output>
"""
import sys

source, output = sys.argv[1:3]
marker = "<<includeclass>>"

with open(source, encoding="utf-8") as f:
    lines = f.read().splitlines()

if sum(marker in line for line in lines) != 1:
    sys.exit(f"expected one {marker} line in {source}: cannot add the synth workers")

at = next(i for i, line in enumerate(lines) if marker in line)
lines.insert(at + 1, '#include "synth-workers.h"')

with open(output, "w", encoding="utf-8") as f:
    f.write("\n".join(lines) + "\n")
