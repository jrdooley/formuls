#!/bin/zsh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2014-2026 James Dooley (aka formuls)

# macOS build script for the formuls JUCE app.
# Builds for the native architecture (Apple Silicon or Intel).
#
# Requirements: Xcode (command line tools), JUCE (with Projucer.app) at
# ~/JUCE (or set the PROJUCER env var), faust, wget, python3.
# Run from the repository root:  ./build-macOS.sh

set -e

VERSION="0.3.5"
# FORMULS_UXLOG=1 ./build-macOS.sh builds the user-study variant: it logs
# touch interaction to ~/Music/formuls/uxlog/, records the session audio and
# has Replay mode (see src/tools/uxlog/README.md). It is named, and branded in
# the GUI header, so it cannot pass for a release.
if [[ "$FORMULS_UXLOG" == 1 ]]; then
    BRAND="$VERSION-uxlog"
else
    BRAND="$VERSION"
fi
APPNAME="formuls-$BRAND"
ROOT="$(pwd)"
PROJUCER="${PROJUCER:-$HOME/JUCE/Projucer.app/Contents/MacOS/Projucer}"

if [[ ! -x "$PROJUCER" ]]; then
    echo "Projucer not found at: $PROJUCER"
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
cd "$ROOT/src/faust"
faust2puredata -vec -lv 0 -vs 4 -clang f_repeater.dsp f_reverb.dsp
mv *.pd_darwin ../../build/pd/externals

# The synth can run on worker threads (the app starts them; see
# FormulsEngine::start). synth-workers.h goes into Faust's own puredata.cpp
# right after the generated class, and takes over its name. faust2puredata
# cannot use another puredata.cpp, so this does what it does, with the same
# flags: both architectures on Apple Silicon, the native one on Intel.
# C++17: see build-linux.sh.
FAUST_ARCH="$(faust --archdir)/puredata.cpp"
awk '{ print } /<<includeclass>>/ { print "#include \"synth-workers.h\"" }' "$FAUST_ARCH" > "$ROOT/build/puredata-workers.cpp"
grep -q '"synth-workers.h"' "$ROOT/build/puredata-workers.cpp" \
    || { echo "no <<includeclass>> line in $FAUST_ARCH: cannot add the synth workers" >&2; exit 1; }
faust -i -a "$ROOT/build/puredata-workers.cpp" -vec -lv 0 -vs 4 -clang formuls.dsp -o "$ROOT/build/formuls.cpp"
if [[ "$(uname -m)" == arm64 ]]; then
    SYNTH_ARCHS=(-arch arm64 -arch x86_64)
else
    SYNTH_ARCHS=(-march=native)
fi
c++ $SYNTH_ARCHS -std=c++17 -Ofast -DNEWIO=0 -Dmydsp=formuls_core -DSYNTH_WORKERS_CLASS=formuls \
    -I. -I"$ROOT/src/libs/libpd/pure-data/src" -bundle -undefined suppress -flat_namespace \
    -o "$ROOT/build/pd/externals/formuls~.pd_darwin" "$ROOT/build/formuls.cpp"
codesign --force -s - "$ROOT/build/pd/externals/formuls~.pd_darwin"

# ableton link (abl_link~) pd external
# Do NOT build this from source on macOS with a current Xcode: the resulting
# binary applies exactly 16 tempo changes and then silently ignores every
# later one, because Link's worker threads never run. See
# src/prebuilt/README.md for the full diagnosis. Ship the known-good build.
if [ -f "$ROOT/src/prebuilt/abl_link~.pd_darwin" ]; then
    cp "$ROOT/src/prebuilt/abl_link~.pd_darwin" "$ROOT/build/pd/externals/"
    echo "using pre-built abl_link~ (see src/prebuilt/README.md)"
else
    echo "WARNING: src/prebuilt/abl_link~.pd_darwin missing; building from"
    echo "         source, which on current Xcode freezes the tempo after 16"
    echo "         changes. Verify with src/tools/abl-link-repro."
    cd "$ROOT/src/libs/abl_link/external"
    make
    mv abl_link~.pd_darwin "$ROOT/build/pd/externals"
fi

# Download open stage control and nodejs (native arch) into build/, not into
# src/gui/: src/ is a source tree and downloads left there become the stale
# copies the staging step above has to work around.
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

# The logger and Replay mode are Open Stage Control custom modules; the uxlog
# build therefore runs the node GUI server (OpenStageControlProcess turns it
# on when it finds formuls-uxlog-module.js), with formuls-module.js wrapped.
if [[ "$FORMULS_UXLOG" == 1 ]]; then
    python3 "$ROOT/src/tools/patch-osc-uxlog.py" "$ROOT/build/gui/open-stage-control" "$ROOT/build/gui"
fi

cd "$ROOT/build"
NODE_ARCH=$(uname -m | sed 's/x86_64/x64/')
wget "https://nodejs.org/dist/v22.17.0/node-v22.17.0-darwin-$NODE_ARCH.tar.gz"
tar -xf "node-v22.17.0-darwin-$NODE_ARCH.tar.gz"
cp "node-v22.17.0-darwin-$NODE_ARCH/bin/node" "$ROOT/build/gui/node"
rm -rf node-v22.17.0-darwin-$NODE_ARCH*

# build libpd (the dylib the JUCE app links against) and give it an
# @rpath install name so the app finds it inside Contents/Frameworks
cd "$ROOT/src/libs/libpd"
make UTIL=true EXTRA=true
install_name_tool -id @rpath/libpd.dylib libs/libpd.dylib
codesign --force -s - libs/libpd.dylib

# generate the Xcode project from formuls.jucer and build the JUCE app
cd "$ROOT"
# Projucer resolves MODULEPATH relative to the .jucer file, and the committed
# value only resolves when the repo sits exactly two levels below home. Rewrite
# it to an absolute path derived from the Projucer binary, resave, then put the
# file back: the generated Builds/ and JuceLibraryCode/ keep the absolute path,
# which is all the build needs. The restore matters -- without it every build
# leaves the tracked .jucer dirty with a machine-specific path, one
# "git commit -a" away from being baked into the repository. The trap restores
# it even if the resave or the build below fails under "set -e".
# (--set-global-search-path does not override per-project MODULEPATH entries.)
JUCE_DIR="$PROJUCER"; for _ in 1 2 3 4; do JUCE_DIR="$(dirname "$JUCE_DIR")"; done
JUCE_MODULES="$JUCE_DIR/modules"
cp src/app/formuls.jucer "$ROOT/build/formuls.jucer.orig"
trap 'cp -f "$ROOT/build/formuls.jucer.orig" "$ROOT/src/app/formuls.jucer" 2>/dev/null || true' EXIT
sed -i '' "s|path=\"[^\"]*JUCE/modules\"|path=\"$JUCE_MODULES\"|g" src/app/formuls.jucer
"$PROJUCER" --resave src/app/formuls.jucer
cp -f "$ROOT/build/formuls.jucer.orig" src/app/formuls.jucer
rm -f "$ROOT/build/formuls.jucer.orig"
trap - EXIT

# xcodebuild reads src/app/Builds/MacOSX, not the .jucer, so restoring the
# .jucer above does not affect it.
xcodebuild -project src/app/Builds/MacOSX/formuls.xcodeproj -configuration Release ARCHS=$(uname -m) ONLY_ACTIVE_ARCH=YES

# assemble the final self-contained app bundle
rm -rf "$APPNAME.app"
cp -R src/app/Builds/MacOSX/build/Release/formuls.app "$APPNAME.app"
cp -r build/pd "$APPNAME.app/Contents/Resources/pd"
cp -r build/gui "$APPNAME.app/Contents/Resources/gui"
mkdir -p "$APPNAME.app/Contents/Frameworks"
cp src/libs/libpd/libs/libpd.dylib "$APPNAME.app/Contents/Frameworks/"

# With SIGN_IDENTITY set (and optionally NOTARY_PROFILE), sign for
# distribution and write the release zip; see src/tools/sign-macos.sh and
# docs/release.md. Otherwise an ad-hoc signature, which runs on this Mac only.
if [[ -n "$SIGN_IDENTITY" ]]; then
    "$ROOT/src/tools/sign-macos.sh" "$APPNAME.app"
else
    codesign --force --deep -s - "$APPNAME.app"
fi

# clean up build files
cd "$ROOT"
rm -rf build/

cd "$ROOT/src/libs/libpd"
make clean
rm -f libs/libpd.dylib

cd "$ROOT/src/libs/abl_link/external"
make clean

echo "Done: $ROOT/$APPNAME.app"
exit 0
