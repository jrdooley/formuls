#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2014-2026 James Dooley (aka formuls)

# Linux build script for the formuls JUCE app.
#
# This is the script the appliance images are built with: formuls-embedded's
# scripts/build-formuls.sh runs it inside an x86-64 machine to produce every
# image, so it is exercised on Linux each time one is cut. It began as an
# adaptation of the macOS build, and said so with a "NOTE: untested" that
# outlived its truth by a long way.
#
# You need JUCE at ~/JUCE (its Projucer binary, or one built from
# extras/Projucer) plus the JUCE Linux dependencies (see JUCE/docs/Linux
# Dependencies.md), faust, wget, and python3.
# Run from the repository root:  ./build-linux.sh
#
# FORMULS_MARCH=v3 ./build-linux.sh compiles the Faust DSP externals for
# AVX2 + FMA instead of the portable SSE4.2 default. Faster on a modern CPU,
# but the result will not start on anything before Haswell/Excavator. See the
# note at the MARCH case below.

set -e

VERSION="0.3.5"
# FORMULS_UXLOG=1 ./build-linux.sh builds the user-study variant: it logs
# touch interaction to ~/Music/formuls/uxlog/ and has Replay mode (see
# src/tools/uxlog/README.md), and is named, and branded in the GUI header,
# so it cannot pass for a release.
if [ "$FORMULS_UXLOG" = 1 ]; then
    BRAND="$VERSION-uxlog"
else
    BRAND="$VERSION"
fi

# Target architecture, named the way Node's downloads name it. Everything
# else is compiled natively, so it matches too. Used for the Node download
# and the output folder name. To build x64 on Apple Silicon, run this inside
# an x64 OrbStack machine (orb create --arch amd64 ...).
case "$(uname -m)" in
    x86_64|amd64)  ARCH="x64" ;;
    aarch64|arm64) ARCH="arm64" ;;
    *) echo "Unsupported architecture: $(uname -m)"; exit 1 ;;
esac
OUT="formuls-$BRAND-linux-$ARCH"
ROOT="$(pwd)"
# The JUCE download ships a ready-made Projucer at ~/JUCE/Projucer; a Projucer
# built from source lands under extras/. Use the first that exists, unless
# PROJUCER is set.
if [[ -z "$PROJUCER" ]]; then
    for candidate in \
        "$HOME/JUCE/Projucer" \
        "$HOME/JUCE/extras/Projucer/Builds/LinuxMakefile/build/Projucer"; do
        if [[ -x "$candidate" ]]; then
            PROJUCER="$candidate"
            break
        fi
    done
fi

if [[ ! -x "$PROJUCER" ]]; then
    echo "Projucer not found at ~/JUCE/Projucer or"
    echo "~/JUCE/extras/Projucer/Builds/LinuxMakefile/build/Projucer."
    echo "Install JUCE at ~/JUCE, or set PROJUCER to your Projucer binary."
    exit 1
fi

# Make staging directories and copy assets across.
#
# build/ is removed first. A run that failed part-way leaves a populated
# build/gui behind, and "cp -r src/gui build/gui" would then copy INTO it
# rather than replacing it.
#
# Only the two files the app actually reads from src/gui are staged. Copying
# all of src/gui also picks up open-stage-control/ and node/ left behind by
# earlier runs -- both gitignored, so invisible in "git status". The fresh
# download below would then nest inside the stale tree, brand-osc.sh would
# find it already branded and exit 0, and the build would silently ship the
# old GUI plus tens of MB of dead weight.
rm -rf build
mkdir -p build/gui
cp src/gui/_formuls-default.state build/gui/   # _main.json is flattened in below
cp -r src/pd build/pd
mkdir -p build/pd/externals

# build faust pd externals
#
# Not with faust2puredata: on Linux it always compiles with -march=native, and
# its own setting overrides CXXFLAGS. Built on a CPU with AVX-512 (GitHub's
# machines), the externals then crash with "Illegal instruction" on any CPU
# without it. So do what it does, with portable flags: faust writes C++ from
# the puredata.cpp architecture, and the compiler targets x86-64-v2 (SSE4.2,
# every x86-64 CPU since about 2009). On arm64, the default target.
#
# FORMULS_MARCH overrides the x64 baseline. It is opt-in because raising it
# makes the externals refuse to start on older CPUs -- the same "Illegal
# instruction" that faust2puredata's -march=native caused, just chosen on
# purpose:
#   v2      (default) -march=x86-64-v2 -- SSE4.2, every x86-64 CPU since ~2009
#   v3                -march=x86-64-v3 -- AVX2 + FMA, 256-bit vectors. Needs
#                     Intel Haswell (2013) / AMD Excavator (2015) or later. On
#                     an Alder Lake-N box this is the largest single lever on
#                     DSP throughput; on anything older the app dies at startup
#                     and systemd restarts it until the unit gives up.
#   native            -march=native -- for a binary that never leaves the
#                     machine that built it. Do not ship it.
#   anything else is passed to the compiler verbatim.
case "$ARCH" in
    x64)
        case "${FORMULS_MARCH:-v2}" in
            v2)     MARCH="-march=x86-64-v2 -mtune=generic" ;;
            v3)     MARCH="-march=x86-64-v3 -mtune=generic" ;;
            native) MARCH="-march=native" ;;
            *)      MARCH="$FORMULS_MARCH" ;;
        esac
        ;;
    *)     MARCH="" ;;
esac
echo "==> faust externals: ${MARCH:-compiler default for $ARCH}"
if [ -n "$FORMULS_MARCH" ] && [ "$FORMULS_MARCH" != v2 ]; then
    echo "    NOT the portable default -- this build may not run on older CPUs."
fi
cd "$ROOT/src/faust"

# The synth can run on worker threads (FORMULS_SYNTH_THREADS=<n> when formuls
# is started; off by default). synth-workers.h goes into Faust's own
# puredata.cpp right after the generated class, and takes over its name.
FAUST_ARCH="$(faust --archdir)/puredata.cpp"
sed '/<<includeclass>>/a #include "synth-workers.h"' "$FAUST_ARCH" > "$ROOT/build/puredata-workers.cpp"
grep -q '"synth-workers.h"' "$ROOT/build/puredata-workers.cpp" \
    || { echo "no <<includeclass>> line in $FAUST_ARCH: cannot add the synth workers" >&2; exit 1; }

for dsp in f_repeater f_reverb formuls; do
    ARCH_FILE=puredata.cpp
    NAME_FLAGS="-Dmydsp=$dsp"
    if [ "$dsp" = formuls ]; then
        ARCH_FILE="$ROOT/build/puredata-workers.cpp"
        # C++17: older puredata.cpp files write "mydsp dsp = mydsp();", which in
        # C++14 needs a copy constructor, and a copied job would not be safe.
        NAME_FLAGS="-std=c++17 -Dmydsp=formuls_core -DSYNTH_WORKERS_CLASS=formuls -I. -pthread"
    fi
    faust -i -a "$ARCH_FILE" -vec -lv 0 -vs 4 "$dsp.dsp" -o "$ROOT/build/$dsp.cpp"
    ${CXX:-c++} -std=c++14 -Ofast $MARCH -fPIC -shared -DNEWIO=0 $NAME_FLAGS \
        -I"$ROOT/src/libs/libpd/pure-data/src" \
        -o "$ROOT/build/pd/externals/$dsp~.pd_linux" "$ROOT/build/$dsp.cpp"
done

# build ableton link (abl_link~) pd external
# pd-lib-builder only looks for Pd's headers (m_pd.h) in system locations
# such as /usr/include/pd, so point it at the Pd source bundled with libpd.
cd "$ROOT/src/libs/abl_link/external"
make pdincludepath="$ROOT/src/libs/libpd/pure-data/src"
mv abl_link~.pd_linux "$ROOT/build/pd/externals"

# Download open stage control and nodejs into build/, not into src/gui/:
# src/ is a source tree and downloads left there become the stale copies the
# staging step above has to work around.
cd "$ROOT/build"
wget https://openstagecontrol.ammd.net/packages/open-stage-control_1.31.0_node.zip
unzip open-stage-control_1.31.0_node.zip
mv open-stage-control_1.31.0_node "$ROOT/build/gui/open-stage-control"
rm -f open-stage-control_1.31.0_node.zip

# Rebrand the client's greeting header as formuls rather than Open Stage
# Control. Matched on the markup rather than a line number, so it stops the
# build if the header ever changes instead of silently shipping unbranded.
sh "$ROOT/src/tools/brand-osc.sh" "$ROOT/build/gui/open-stage-control" "$BRAND"

# Serialise each broadcast once instead of once per connected tablet.
# Add --batch-ms 20 to also coalesce value updates into one WebSocket
# frame; that is off by default because it costs the tablet more work
# than it saves. Both measured in docs/gui/README.md.
python3 "$ROOT/src/tools/patch-osc-perf.py" "$ROOT/build/gui/open-stage-control"

# Ship the session flattened: clones inlined, every @{parent.variables...} that
# cannot change after load resolved, template tabs emptied (kept in place: Pd
# reads the selected synth from the tab index). src/gui/_main.json stays the
# clone-based file you edit. Load drops from 10.9 s to 3.6 s on an M5; see
# docs/gui/session-size.md. Hard failure on anything it does not understand,
# including an o-s-c version the defaults table was not taken from.
python3 "$ROOT/src/tools/flatten-session.py" "$ROOT/src/gui/_main.json" "$ROOT/build/gui/_main.json" \
    --defaults "$ROOT/src/tools/osc-defaults-1.31.0.json" \
    --osc-package "$ROOT/build/gui/open-stage-control" \
    --template-tab formuls0 --template-tab Widgets

# Compile each slider compound (15 stacked widgets) and each 128-step sequencer
# panel (385 widgets) into one canvas, migrate the
# state file to the packed values, and write the map the server module uses to
# keep Pd's per-parameter addresses unchanged. Options B and C in
# docs/gui/session-size.md. Hard failure on anything it does not model.
python3 "$ROOT/src/tools/compile-compounds.py" \
    "$ROOT/build/gui/_main.json" "$ROOT/src/gui/_formuls-default.state" \
    "$ROOT/build/gui/_main.json" "$ROOT/build/gui/_formuls-default.state" "$ROOT/build/gui/compounds.json" \
    --lib "$ROOT/src/gui/compounds/slider-lib.js" --seq-lib "$ROOT/src/gui/compounds/sequencer-lib.js"
cp "$ROOT/src/gui/formuls-module.js" "$ROOT/build/gui/"

if [ "$FORMULS_UXLOG" = 1 ]; then
    python3 "$ROOT/src/tools/patch-osc-uxlog.py" "$ROOT/build/gui/open-stage-control" "$ROOT/build/gui"
fi

NODE_PKG="node-v22.17.0-linux-$ARCH"

cd "$ROOT/build"
wget "https://nodejs.org/dist/v22.17.0/$NODE_PKG.tar.xz"
tar -xf "$NODE_PKG.tar.xz"
cp "$NODE_PKG/bin/node" "$ROOT/build/gui/node"
chmod +x "$ROOT/build/gui/node"
rm -rf "$NODE_PKG"*

# build libpd (the shared library the JUCE app links against)
cd "$ROOT/src/libs/libpd"
make UTIL=true EXTRA=true

# generate the Makefile from formuls.jucer and build the JUCE app
cd "$ROOT"
# UNTESTED on Linux -- ported from build-macOS.sh, which is verified.
#
# Projucer resolves MODULEPATH relative to the .jucer file, and the committed
# value (../../../../JUCE/modules) only resolves when the repo sits exactly two
# levels below home. Rewrite it to an absolute path, resave, then put the file
# back: the generated Builds/ and JuceLibraryCode/ keep the absolute path,
# which is all the build needs, and the tracked .jucer is left alone. The trap
# restores it even if the resave or the build below fails under "set -e".
# (--set-global-search-path does not override per-project MODULEPATH entries.)
#
# Two deliberate differences from build-macOS.sh:
#   - the rewrite goes through a temp file rather than "sed -i". BSD and GNU
#     sed disagree about that flag, and src/tools/brand-osc.sh already avoids
#     it for the same reason. This form needs no in-place support at all, so
#     it is one less thing that can differ between the two platforms.
#   - macOS walks up a fixed 4 directories because Projucer.app/Contents/MacOS
#     is a fixed layout. On Linux the Projucer lives at a depth that depends on
#     how it was built (6 levels up from the default
#     extras/Projucer/Builds/LinuxMakefile/build/Projucer), so this searches
#     upward for the JUCE root instead of counting.
JUCE_DIR="$(dirname "$PROJUCER")"
while [[ "$JUCE_DIR" != "/" && ! -d "$JUCE_DIR/modules/juce_core" ]]; do
    JUCE_DIR="$(dirname "$JUCE_DIR")"
done

if [[ ! -d "$JUCE_DIR/modules/juce_core" ]]; then
    echo "Could not find the JUCE modules folder above: $PROJUCER"
    echo "Set PROJUCER to a Projucer binary inside your JUCE checkout."
    exit 1
fi

JUCE_MODULES="$JUCE_DIR/modules"
cp src/app/formuls.jucer "$ROOT/build/formuls.jucer.orig"
trap 'cp -f "$ROOT/build/formuls.jucer.orig" "$ROOT/src/app/formuls.jucer" 2>/dev/null || true' EXIT
sed "s|path=\"[^\"]*JUCE/modules\"|path=\"$JUCE_MODULES\"|g" \
    src/app/formuls.jucer > "$ROOT/build/formuls.jucer.tmp"
mv -f "$ROOT/build/formuls.jucer.tmp" src/app/formuls.jucer
"$PROJUCER" --resave src/app/formuls.jucer
cp -f "$ROOT/build/formuls.jucer.orig" src/app/formuls.jucer
rm -f "$ROOT/build/formuls.jucer.orig"
trap - EXIT

# make reads src/app/Builds/LinuxMakefile, not the .jucer, so restoring the
# .jucer above does not affect it.
cd "$ROOT/src/app/Builds/LinuxMakefile"
make CONFIG=Release

# assemble the distributable folder; libpd.so sits in libs/ next to the
# binary, matching the $ORIGIN/libs rpath set in formuls.jucer
cd "$ROOT"
rm -rf "$OUT"
mkdir -p "$OUT/libs"
cp src/app/Builds/LinuxMakefile/build/formuls "$OUT/"
cp -r build/pd "$OUT/pd"
cp -r build/gui "$OUT/gui"
cp src/libs/libpd/libs/libpd.so "$OUT/libs/"

# clean up build files
rm -rf build/

cd "$ROOT/src/libs/libpd"
make clean
rm -f libs/libpd.so

cd "$ROOT/src/libs/abl_link/external"
make clean

echo "Done: $ROOT/$OUT"
exit 0
